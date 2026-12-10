// Account self-service: notifications, signed-in devices, deleting your account.
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <vector>

#include "app.hpp"
#include "crypto.hpp"
#include "media.hpp"

namespace axiom {
namespace fs = std::filesystem;

void notify(App& app, int64_t user_id, int64_t actor_id, const std::string& type, int64_t video_id,
            const std::string& text) {
  if (!user_id || user_id == actor_id) return;
  Lock lk(app.db.mu);
  Stmt blk(app.db,
           "SELECT 1 FROM blocks WHERE (blocker_id = ?1 AND blocked_id = ?2) OR (blocker_id = ?2 AND blocked_id = ?1)");
  blk.bi(1, user_id).bi(2, actor_id);
  if (blk.step()) return;  // blocked people never reach each other's inbox
  if (type == "like" || type == "follow" || type == "follow_request" || type == "follow_accept" || type == "repost")
    unnotify(app, user_id, actor_id, type, video_id);  // no duplicates on re-like/re-follow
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


namespace {

std::string clean_website(std::string w) {
  w = clean_text(w, 120, false);
  if (w.empty()) return "";
  if (w.rfind("http://", 0) != 0 && w.rfind("https://", 0) != 0) w = "https://" + w;
  auto start = w.find("://") + 3;
  auto end = w.find_first_of("/?#", start);
  std::string host = w.substr(start, end == std::string::npos ? std::string::npos : end - start);
  if (host.empty() || host.find('.') == std::string::npos || host.front() == '.' || host.back() == '.') return "!";
  for (char c : host)
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':')) return "!";
  for (unsigned char c : w)
    if (c <= 0x20 || c == '"' || c == '\'' || c == '<' || c == '>' || c == '\\' || c == '`') return "!";
  return w;
}

const std::set<std::string> kAccents = {"blue", "sky", "indigo", "teal", "silver", "midnight"};

// Avatar / banner upload. `column` is a fixed name from this file, never user input.
httplib::Server::Handler image_upload(App& app, const std::string column, std::size_t max_mb, unsigned max_px) {
  return [&app, column, max_mb, max_px](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.limiter.hit("img:" + std::to_string(u->id), 30, 3600))
      return send_error(res, 429, "Too many photo changes. Try again later.");
    if (!req.is_multipart_form_data() || !req.has_file("file")) return send_error(res, 400, "Attach an image");
    auto file = req.get_file_value("file");
    if (file.content.size() > max_mb * 1024 * 1024)
      return send_error(res, 413, "Image is too large (max " + std::to_string(max_mb) + " MB)");
    auto kind = media::sniff_image(file.content);
    if (kind.empty()) return send_error(res, 415, "Use a JPEG or PNG image");
    unsigned w = 0, h = 0;
    if (kind == "png" && (!media::png_size(file.content, w, h) || w > max_px || h > max_px))
      return send_error(res, 400, "Image dimensions are too large");
    std::string clean;
    if (!media::strip_image_metadata(file.content, kind, clean)) return send_error(res, 400, "That image looks damaged");
    auto name = crypto::random_token(18) + "." + kind;
    {
      std::ofstream out(fs::path(app.cfg.media_dir()) / name, std::ios::binary);
      out.write(clean.data(), static_cast<std::streamsize>(clean.size()));
      if (!out) return send_error(res, 500, "Could not save the image");
    }
    std::string old;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, ("SELECT " + column + " FROM users WHERE id = ?1").c_str());
      q.bi(1, u->id);
      if (q.step()) old = q.t(0);
      Stmt(app.db, ("UPDATE users SET " + column + " = ?1 WHERE id = ?2").c_str()).bt(1, name).bi(2, u->id).run();
    }
    remove_media(app, old);
    send_json(res, json{{"url", media_url(name)}});
  };
}

httplib::Server::Handler image_remove(App& app, const std::string column) {
  return [&app, column](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    std::string old;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, ("SELECT " + column + " FROM users WHERE id = ?1").c_str());
      q.bi(1, u->id);
      if (q.step()) old = q.t(0);
      Stmt(app.db, ("UPDATE users SET " + column + " = '' WHERE id = ?1").c_str()).bi(1, u->id).run();
    }
    remove_media(app, old);
    send_json(res, json{{"ok", true}});
  };
}

}  // namespace

void register_account_routes(httplib::Server& svr, App& app) {
  // ---------- channel customization ----------
  svr.Get("/api/me/profile", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT display_name, bio, website, location, accent, avatar, banner, verified, private, filter_words, "
           "email, email_verified, totp_enabled FROM users WHERE id = ?1");
    q.bi(1, u->id);
    q.step();
    json j{{"display_name", q.t(0)}, {"bio", q.t(1)}, {"website", q.t(2)}, {"location", q.t(3)}, {"accent", q.t(4)},
           {"avatar", media_url(q.t(5))}, {"banner", media_url(q.t(6))}, {"verified", q.t(7)}, {"request", nullptr},
           {"private", q.i(8) != 0}, {"filter_words", q.t(9)}, {"email", q.t(10)}, {"email_verified", q.i(11) != 0},
           {"totp_enabled", q.i(12) != 0}};
    Stmt r(app.db, "SELECT kind, note, status, created_at FROM verification_requests WHERE user_id = ?1");
    r.bi(1, u->id);
    if (r.step()) j["request"] = {{"kind", r.t(0)}, {"note", r.t(1)}, {"status", r.t(2)}, {"created_at", r.i(3)}};
    send_json(res, j);
  });

  svr.Put("/api/me", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto name = clean_text(str_field(b, "display_name"), 40, false);
    auto bio = clean_text(str_field(b, "bio"), 160, true);
    auto website = clean_website(str_field(b, "website"));
    auto location = clean_text(str_field(b, "location"), 40, false);
    auto accent = str_field(b, "accent");
    if (name.empty()) return send_error(res, 400, "Display name can't be empty");
    if (website == "!") return send_error(res, 400, "That website address doesn't look right");
    if (!kAccents.count(accent)) accent = "blue";
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET display_name = ?1, bio = ?2, website = ?3, location = ?4, accent = ?5 WHERE id = ?6")
        .bt(1, name).bt(2, bio).bt(3, website).bt(4, location).bt(5, accent).bi(6, u->id).run();
    send_json(res, json{{"ok", true}, {"website", website}});
  });

  svr.Post("/api/me/avatar", image_upload(app, "avatar", 5, 4096));
  svr.Delete("/api/me/avatar", image_remove(app, "avatar"));
  svr.Post("/api/me/banner", image_upload(app, "banner", 8, 6000));
  svr.Delete("/api/me/banner", image_remove(app, "banner"));

  // ---------- verification requests ----------
  svr.Post("/api/me/verification", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto kind = str_field(b, "kind");
    if (kind != "personal" && kind != "business") return send_error(res, 400, "Choose personal or business");
    auto note = clean_text(str_field(b, "note"), 500, true);
    if (utf8_length(note) < 10) return send_error(res, 400, "Tell us a little about who you are (at least 10 characters)");
    if (!app.limiter.hit("verify:" + std::to_string(u->id), 5, 86400))
      return send_error(res, 429, "You've sent several requests today. Try again tomorrow.");
    Lock lk(app.db.mu);
    Stmt cur(app.db, "SELECT verified FROM users WHERE id = ?1");
    cur.bi(1, u->id);
    cur.step();
    if (cur.t(0) == kind) return send_error(res, 400, "You already have this checkmark");
    Stmt(app.db,
         "INSERT INTO verification_requests (user_id, kind, note, created_at) VALUES (?1, ?2, ?3, ?4) "
         "ON CONFLICT (user_id) DO UPDATE SET kind = excluded.kind, note = excluded.note, status = 'open', "
         "created_at = excluded.created_at")
        .bi(1, u->id).bt(2, kind).bt(3, note).bi(4, now_s()).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Delete("/api/me/verification", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM verification_requests WHERE user_id = ?1 AND status = 'open'").bi(1, u->id).run();
    send_json(res, json{{"ok", true}});
  });

  // ---------- notifications ----------
  svr.Get("/api/notifications", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT n.id, n.type, n.text, n.seen, n.created_at, a.username, a.display_name, v.id, v.file, "
           "EXISTS(SELECT 1 FROM follows f WHERE f.follower_id = ?1 AND f.followee_id = a.id), "
           "a.avatar, a.verified, v.poster "
           "FROM notifications n JOIN users a ON a.id = n.actor_id LEFT JOIN videos v ON v.id = n.video_id "
           "WHERE n.user_id = ?1 AND a.banned = 0 ORDER BY n.id DESC LIMIT 100");
    q.bi(1, u->id);
    json arr = json::array();
    while (q.step()) {
      json n{{"id", q.i(0)}, {"type", q.t(1)}, {"text", q.t(2)}, {"seen", q.i(3) != 0}, {"created_at", q.i(4)},
             {"actor", {{"username", q.t(5)}, {"display_name", q.t(6)}, {"avatar", media_url(q.t(10))},
                        {"verified", q.t(11)}}},
             {"following", q.i(9) != 0}};
      if (!q.is_null(7)) n["video"] = {{"id", q.i(7)}, {"url", "/media/" + q.t(8)}, {"poster", media_url(q.t(12))}};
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
      Stmt q(app.db, "SELECT file, poster FROM videos WHERE user_id = ?1");
      q.bi(1, u->id);
      while (q.step()) { files.push_back(q.t(0)); files.push_back(q.t(1)); }
      Stmt p(app.db, "SELECT avatar, banner FROM users WHERE id = ?1");
      p.bi(1, u->id);
      if (p.step()) { files.push_back(p.t(0)); files.push_back(p.t(1)); }
      Stmt pi(app.db, "SELECT i.file FROM post_images i JOIN posts x ON x.id = i.post_id WHERE x.user_id = ?1");
      pi.bi(1, u->id);
      while (pi.step()) files.push_back(pi.t(0));
      Stmt st(app.db, "SELECT file FROM stories WHERE user_id = ?1");
      st.bi(1, u->id);
      while (st.step()) files.push_back(st.t(0));
      Stmt(app.db, "DELETE FROM users WHERE id = ?1").bi(1, u->id).run();  // cascades to everything they own
    }
    for (auto& f : files) remove_media(app, f);
    clear_session_cookie(app, res);
    send_json(res, json{{"ok", true}});
  });
}

}  // namespace axiom
