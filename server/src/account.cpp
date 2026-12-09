// Account self-service: notifications, signed-in devices, deleting your account.
#include <filesystem>
#include <vector>

#include "app.hpp"
#include "crypto.hpp"

namespace axiom {
namespace fs = std::filesystem;

void notify(App& app, int64_t user_id, int64_t actor_id, const std::string& type, int64_t video_id,
            const std::string& text) {
  if (!user_id || user_id == actor_id) return;
  Lock lk(app.db.mu);
  if (type != "comment") unnotify(app, user_id, actor_id, type, video_id);  // no duplicates on re-like/re-follow
  Stmt ins(app.db,
           "INSERT INTO notifications (user_id, actor_id, type, video_id, text, created_at) "
           "VALUES (?1, ?2, ?3, ?4, ?5, ?6)");
  ins.bi(1, user_id).bi(2, actor_id).bt(3, type).bt(5, clean_text(text, 120, false)).bi(6, now_s());
  if (video_id) ins.bi(4, video_id);
  else ins.bnull(4);
  ins.run();
}

void unnotify(App& app, int64_t user_id, int64_t actor_id, const std::string& type, int64_t video_id) {
  Lock lk(app.db.mu);
  Stmt(app.db,
       "DELETE FROM notifications WHERE user_id = ?1 AND actor_id = ?2 AND type = ?3 "
       "AND COALESCE(video_id, 0) = ?4")
      .bi(1, user_id).bi(2, actor_id).bt(3, type).bi(4, video_id).run();
}

void register_account_routes(httplib::Server& svr, App& app) {
  // ---------- notifications ----------
  svr.Get("/api/notifications", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT n.id, n.type, n.text, n.seen, n.created_at, a.username, a.display_name, v.id, v.file, "
           "EXISTS(SELECT 1 FROM follows f WHERE f.follower_id = ?1 AND f.followee_id = a.id) "
           "FROM notifications n JOIN users a ON a.id = n.actor_id LEFT JOIN videos v ON v.id = n.video_id "
           "WHERE n.user_id = ?1 AND a.banned = 0 ORDER BY n.id DESC LIMIT 100");
    q.bi(1, u->id);
    json arr = json::array();
    while (q.step()) {
      json n{{"id", q.i(0)}, {"type", q.t(1)}, {"text", q.t(2)}, {"seen", q.i(3) != 0}, {"created_at", q.i(4)},
             {"actor", {{"username", q.t(5)}, {"display_name", q.t(6)}}}, {"following", q.i(9) != 0}};
      if (!q.is_null(7)) n["video"] = {{"id", q.i(7)}, {"url", "/media/" + q.t(8)}};
      arr.push_back(n);
    }
    send_json(res, json{{"notifications", arr}});
  });

  svr.Post("/api/notifications/seen", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE notifications SET seen = 1 WHERE user_id = ?1 AND seen = 0").bi(1, u->id).run();
    send_json(res, json{{"ok", true}});
  });

  // ---------- signed-in devices ----------
  svr.Get("/api/me/sessions", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT token_hash, ip, user_agent, created_at FROM sessions "
           "WHERE user_id = ?1 AND expires_at > ?2 ORDER BY created_at DESC");
    q.bi(1, u->id).bi(2, now_s());
    json arr = json::array();
    while (q.step()) {
      auto h = q.t(0);
      // Only a prefix of the *hash* is exposed, never the session token itself.
      arr.push_back({{"id", h.substr(0, 16)}, {"ip", q.t(1)}, {"user_agent", q.t(2)},
                     {"created_at", q.i(3)}, {"current", h == u->token_hash}});
    }
    send_json(res, json{{"sessions", arr}});
  });

  svr.Post("/api/me/sessions/revoke", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto id = str_field(b, "id");
    Lock lk(app.db.mu);
    if (id == "others") {
      Stmt(app.db, "DELETE FROM sessions WHERE user_id = ?1 AND token_hash <> ?2")
          .bi(1, u->id).bt(2, u->token_hash).run();
    } else {
      if (id.size() != 16) return send_error(res, 400, "Unknown device");
      if (u->token_hash.compare(0, 16, id) == 0) return send_error(res, 400, "Use Sign out to end this session");
      Stmt(app.db, "DELETE FROM sessions WHERE user_id = ?1 AND substr(token_hash, 1, 16) = ?2")
          .bi(1, u->id).bt(2, id).run();
    }
    send_json(res, json{{"ok", true}, {"signed_out", app.db.changes()}});
  });

  // ---------- delete account ----------
  svr.Post("/api/me/delete", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (u->username == app.cfg.owner) return send_error(res, 403, "The site owner's account can't be deleted");
    if (!app.limiter.hit("delete:" + std::to_string(u->id), 5, 900))
      return send_error(res, 429, "Too many attempts. Try again later.");
    json b;
    if (!parse_body(req, res, b)) return;
    std::string stored;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT pass_hash FROM users WHERE id = ?1");
      q.bi(1, u->id);
      if (q.step()) stored = q.t(0);
    }
    if (!crypto::verify_password(str_field(b, "password"), stored))
      return send_error(res, 401, "Password is incorrect");
    std::vector<std::string> files;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT file FROM videos WHERE user_id = ?1");
      q.bi(1, u->id);
      while (q.step()) files.push_back(q.t(0));
      Stmt(app.db, "DELETE FROM users WHERE id = ?1").bi(1, u->id).run();  // cascades to everything they own
    }
    std::error_code ec;
    for (auto& f : files) fs::remove(fs::path(app.cfg.media_dir()) / f, ec);
    clear_session_cookie(app, res);
    send_json(res, json{{"ok", true}});
  });
}

}  // namespace axiom
