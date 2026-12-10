// Watch history & "up next", reposts, stories, comments and polls on posts, custom thumbnails,
// and the Following posts feed.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

#include "app.hpp"
#include "crypto.hpp"
#include "media.hpp"
#include "video_sql.hpp"

namespace axiom {
namespace fs = std::filesystem;

namespace {

bool can_see_user(App& app, int64_t me, int64_t owner) {
  Lock lk(app.db.mu);
  std::string sql = std::string("SELECT 1 FROM users u WHERE u.id = ?2 AND u.banned = 0 AND ") + kCanSeeAuthor;
  Stmt q(app.db, sql.c_str());
  q.bi(1, me).bi(2, owner);
  return q.step();
}

// Owner of a post the viewer may see, or 0.
int64_t visible_post_owner(App& app, int64_t me, int64_t post_id) {
  int64_t owner = 0;
  {
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT user_id FROM posts WHERE id = ?1");
    q.bi(1, post_id);
    if (q.step()) owner = q.i(0);
  }
  return owner && can_see_user(app, me, owner) ? owner : 0;
}

void delete_expired_stories(App& app) {
  std::vector<std::string> files;
  {
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT file FROM stories WHERE expires_at <= ?1");
    q.bi(1, now_s());
    while (q.step()) files.push_back(q.t(0));
    Stmt(app.db, "DELETE FROM stories WHERE expires_at <= ?1").bi(1, now_s()).run();
  }
  for (auto& f : files) remove_media(app, f);
}

constexpr int64_t kPresenceTimeout = 120;  // no heartbeat for 2 minutes = offline

}  // namespace

std::string presence_of(App& app, int64_t user_id) {
  Lock lk(app.db.mu);
  Stmt q(app.db, "SELECT presence_at, presence_idle, presence_mode FROM users WHERE id = ?1");
  q.bi(1, user_id);
  if (!q.step()) return "offline";
  auto mode = q.t(2);
  if (mode == "invisible" || now_s() - q.i(0) > kPresenceTimeout) return "offline";
  return mode == "idle" || q.i(1) ? "idle" : "online";
}

void register_extra_routes(httplib::Server& svr, App& app) {
  // ---------- presence (online / idle / offline) ----------
  svr.Post("/api/me/heartbeat", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    if (!app.limiter.hit("heartbeat:" + std::to_string(u->id), 30, 60)) return send_json(res, json{{"ok", true}});
    bool off = b.value("offline", false);
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET presence_at = ?1, presence_idle = ?2 WHERE id = ?3")
        .bi(1, off ? 0 : now_s()).bi(2, b.value("idle", false) ? 1 : 0).bi(3, u->id).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Put("/api/me/presence", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto mode = str_field(b, "mode");
    if (mode != "auto" && mode != "idle" && mode != "invisible") return send_error(res, 400, "Pick Online, Idle or Appear offline");
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET presence_mode = ?1 WHERE id = ?2").bt(1, mode).bi(2, u->id).run();
    send_json(res, json{{"mode", mode}});
  });

  // Expired stories are cleaned up every 10 minutes.
  std::thread([&app]() {
    for (;;) {
      try { delete_expired_stories(app); } catch (...) {}
      std::this_thread::sleep_for(std::chrono::minutes(10));
    }
  }).detach();

  // ---------- watch history & resume ----------
  svr.Post(R"(/api/videos/(\d+)/progress)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    double pos = b.value("position", 0.0);
    if (!std::isfinite(pos) || pos < 0) pos = 0;
    auto id = to_id(req.matches[1]);
    if (!app.limiter.hit("progress:" + std::to_string(u->id), 120, 60)) return send_json(res, json{{"ok", true}});
    if (!visible_video_owner(app, u->id, id)) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt p(app.db, "SELECT history_paused FROM users WHERE id = ?1");
    p.bi(1, u->id);
    p.step();
    if (p.i(0)) return send_json(res, json{{"ok", true}, {"paused", true}});
    Stmt(app.db,
         "INSERT INTO watch_history (user_id, video_id, position, watched_at) VALUES (?1, ?2, ?3, ?4) "
         "ON CONFLICT (user_id, video_id) DO UPDATE SET position = excluded.position, watched_at = excluded.watched_at")
        .bi(1, u->id).bi(2, id).bt(3, std::to_string(std::min(pos, 86400.0))).bi(4, now_s()).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Get("/api/me/history", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    std::string sql = kVideoSelect + "AND " + kPublished +
                      " AND v.id IN (SELECT video_id FROM watch_history WHERE user_id = ?1) "
                      "ORDER BY (SELECT watched_at FROM watch_history WHERE user_id = ?1 AND video_id = v.id) DESC LIMIT 200";
    Lock lk(app.db.mu);
    Stmt p(app.db, "SELECT history_paused FROM users WHERE id = ?1");
    p.bi(1, u->id);
    p.step();
    bool paused = p.i(0) != 0;
    Stmt q(app.db, sql.c_str());
    q.bi(1, u->id);
    send_json(res, json{{"paused", paused}, {"videos", video_list(q, u->id)}});
  });

  svr.Delete("/api/me/history", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM watch_history WHERE user_id = ?1").bi(1, u->id).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Delete(R"(/api/me/history/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM watch_history WHERE user_id = ?1 AND video_id = ?2").bi(1, u->id).bi(2, to_id(req.matches[1])).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Put("/api/me/history/pause", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET history_paused = ?1 WHERE id = ?2").bi(1, b.value("paused", false) ? 1 : 0).bi(2, u->id).run();
    send_json(res, json{{"ok", true}});
  });

  // ---------- up next (long videos) ----------
  svr.Get(R"(/api/videos/(\d+)/next)", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    auto id = to_id(req.matches[1]);
    int64_t owner = visible_video_owner(app, me, id);
    if (!owner) return send_error(res, 404, "Video not found");
    // Same creator first, then popular videos, skipping what you've finished.
    std::string sql = kVideoSelect + "AND " + kPublished + " AND " + kNotMuted +
                      "AND v.kind = 'video' AND v.id <> ?2 "
                      "ORDER BY (v.user_id = ?3) DESC, "
                      "(SELECT COUNT(*) FROM likes l WHERE l.video_id = v.id) * 3 + v.views DESC, v.id DESC LIMIT 15";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, me).bi(2, id).bi(3, owner);
    send_json(res, json{{"videos", video_list(q, me)}});
  });

  // ---------- custom thumbnail image (any video, mainly long ones) ----------
  svr.Post(R"(/api/videos/(\d+)/thumbnail-image)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    std::string old;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT user_id, poster FROM videos WHERE id = ?1");
      q.bi(1, id);
      if (!q.step() || q.i(0) != u->id) return send_error(res, 404, "Video not found");
      old = q.t(1);
    }
    if (!req.is_multipart_form_data() || !req.has_file("file")) return send_error(res, 400, "Attach an image");
    auto f = req.get_file_value("file");
    auto kind = media::sniff_image(f.content);
    if (kind.empty()) return send_error(res, 415, "Use a JPEG or PNG image");
    std::string clean;
    if (!media::strip_image_metadata(f.content, kind, clean)) return send_error(res, 400, "That image looks damaged");
    auto name = crypto::random_token(18) + "." + kind;
    {
      std::ofstream out(fs::path(app.cfg.media_dir()) / name, std::ios::binary);
      out.write(clean.data(), static_cast<std::streamsize>(clean.size()));
    }
    {
      Lock lk(app.db.mu);
      Stmt(app.db, "UPDATE videos SET poster = ?1 WHERE id = ?2").bt(1, name).bi(2, id).run();
    }
    remove_media(app, old);
    send_json(res, json{{"poster", media_url(name)}});
  });

  // ---------- reposts ----------
  auto repost = [&app](const Request& req, Response& res, bool video) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    int64_t owner = video ? visible_video_owner(app, u->id, id) : visible_post_owner(app, u->id, id);
    if (!owner) return send_error(res, 404, video ? "Video not found" : "Post not found");
    if (owner == u->id) return send_error(res, 400, "You can't repost your own " + std::string(video ? "video" : "post"));
    const char* col = video ? "video_id" : "post_id";
    Lock lk(app.db.mu);
    Stmt(app.db, (std::string("DELETE FROM reposts WHERE user_id = ?1 AND ") + col + " = ?2").c_str()).bi(1, u->id).bi(2, id).run();
    if (app.db.changes()) return send_json(res, json{{"reposted", false}});
    Stmt(app.db, (std::string("INSERT INTO reposts (user_id, ") + col + ", created_at) VALUES (?1, ?2, ?3)").c_str())
        .bi(1, u->id).bi(2, id).bi(3, now_s()).run();
    notify(app, owner, u->id, "repost", video ? id : 0);
    send_json(res, json{{"reposted", true}});
  };
  svr.Post(R"(/api/videos/(\d+)/repost)", [repost](const Request& req, Response& res) { repost(req, res, true); });
  svr.Post(R"(/api/posts/(\d+)/repost)", [repost](const Request& req, Response& res) { repost(req, res, false); });

  svr.Get(R"(/api/users/([A-Za-z0-9_.]{1,24})/reposts)", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    int64_t me = u ? u->id : 0, owner = 0;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT id FROM users WHERE username = ?1 AND banned = 0");
      q.bt(1, std::string(req.matches[1]));
      if (!q.step()) return send_error(res, 404, "User not found");
      owner = q.i(0);
    }
    if (!can_see_user(app, me, owner)) return send_json(res, json{{"items", json::array()}, {"locked", true}});
    // Each original is checked against the viewer's own access, so a repost never reveals a private video.
    std::string sql = kVideoSelect + "AND " + kPublished +
                      " AND v.id IN (SELECT video_id FROM reposts WHERE user_id = ?2) "
                      "ORDER BY (SELECT id FROM reposts WHERE user_id = ?2 AND video_id = v.id) DESC LIMIT 100";
    json items = json::array();
    std::map<int64_t, int64_t> when;
    {
      Lock lk(app.db.mu);
      Stmt w(app.db, "SELECT COALESCE(video_id, -post_id), created_at FROM reposts WHERE user_id = ?1");
      w.bi(1, owner);
      while (w.step()) when[w.i(0)] = w.i(1);
      Stmt q(app.db, sql.c_str());
      q.bi(1, me).bi(2, owner);
      while (q.step()) {
        auto v = video_json(q, me);
        items.push_back({{"type", "video"}, {"at", when[v["id"].get<int64_t>()]}, {"video", v}});
      }
    }
    for (auto& p : post_list(app, "p.id IN (SELECT post_id FROM reposts WHERE user_id = ?2)", me, owner, u && u->admin(), 100))
      items.push_back({{"type", "post"}, {"at", when[-p["id"].get<int64_t>()]}, {"post", p}});
    std::sort(items.begin(), items.end(), [](const json& a, const json& b) { return a["at"].get<int64_t>() > b["at"].get<int64_t>(); });
    send_json(res, json{{"items", items}});
  });

  // ---------- posts from people you follow ----------
  svr.Get("/api/feed/posts", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Sign in to see posts from people you follow");
    auto before = to_id(req.get_param_value("before"));
    auto list = post_list(app,
                          "(p.user_id = ?1 OR p.user_id IN (SELECT followee_id FROM follows WHERE follower_id = ?1 "
                          "AND status = 'accepted')) AND NOT EXISTS(SELECT 1 FROM mutes m WHERE m.muter_id = ?1 AND m.muted_id = u.id) "
                          "AND (?2 = 0 OR p.id < ?2)",
                          u->id, before, u->admin(), 20);
    json out{{"posts", list}, {"next", nullptr}};
    if (list.size() == 20) out["next"] = list.back()["id"];
    send_json(res, out);
  });

  // ---------- polls ----------
  svr.Post(R"(/api/posts/(\d+)/vote)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto id = to_id(req.matches[1]);
    if (!visible_post_owner(app, u->id, id)) return send_error(res, 404, "Post not found");
    int64_t opt = b.value("option", int64_t(-1));
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT options FROM post_polls WHERE post_id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "This post has no poll");
    auto opts = json::parse(q.t(0), nullptr, false);
    if (!opts.is_array() || opt < 0 || opt >= static_cast<int64_t>(opts.size())) return send_error(res, 400, "Pick one of the options");
    Stmt(app.db, "INSERT INTO poll_votes (post_id, user_id, option) VALUES (?1, ?2, ?3) "
                 "ON CONFLICT (post_id, user_id) DO UPDATE SET option = excluded.option")
        .bi(1, id).bi(2, u->id).bi(3, opt).run();
    auto list = post_list(app, "p.id = ?2", u->id, id, u->admin(), 1);
    send_json(res, list.empty() ? json{{"ok", true}} : list[0]);
  });

  // ---------- comments on posts ----------
  svr.Get(R"(/api/posts/(\d+)/comments)", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    int64_t me = u ? u->id : 0;
    auto pid = to_id(req.matches[1]);
    auto owner = visible_post_owner(app, me, pid);
    if (!owner) return send_error(res, 404, "Post not found");
    Lock lk(app.db.mu);
    Stmt f(app.db, "SELECT filter_words FROM users WHERE id = ?1");
    f.bi(1, owner);
    f.step();
    std::vector<std::string> filters;
    for (auto& w : split_words(f.t(0))) filters.push_back(lower(w));
    Stmt q(app.db,
           "SELECT c.id, c.body, c.created_at, u.username, u.display_name, c.user_id, u.avatar, u.verified, c.parent_id, "
           "(SELECT COUNT(*) FROM post_comment_likes l WHERE l.comment_id = c.id), "
           "EXISTS(SELECT 1 FROM post_comment_likes l WHERE l.comment_id = c.id AND l.user_id = ?2) "
           "FROM post_comments c JOIN users u ON u.id = c.user_id WHERE c.post_id = ?1 AND u.banned = 0 "
           "AND NOT EXISTS(SELECT 1 FROM blocks b WHERE (b.blocker_id = ?2 AND b.blocked_id = c.user_id) "
           "OR (b.blocker_id = c.user_id AND b.blocked_id = ?2)) "
           "AND NOT EXISTS(SELECT 1 FROM mutes m WHERE m.muter_id = ?2 AND m.muted_id = c.user_id) "
           "ORDER BY c.id ASC LIMIT 1000");
    q.bi(1, pid).bi(2, me);
    std::vector<json> top;
    std::map<int64_t, json> replies;
    int hidden = 0;
    while (q.step()) {
      auto body = q.t(1);
      if (q.i(5) != me && !filters.empty()) {
        auto lb = lower(body);
        if (std::any_of(filters.begin(), filters.end(), [&](auto& w) { return lb.find(w) != std::string::npos; })) { hidden++; continue; }
      }
      json c{{"id", q.i(0)}, {"body", body}, {"created_at", q.i(2)},
             {"author", {{"username", q.t(3)}, {"display_name", q.t(4)}, {"avatar", media_url(q.t(6))}, {"verified", q.t(7)},
                         {"is_creator", q.i(5) == owner}}},
             {"likes", q.i(9)}, {"liked", q.i(10) != 0}, {"can_delete", me && (q.i(5) == me || owner == me || (u && u->admin()))}};
      if (q.is_null(8)) { c["replies"] = json::array(); top.push_back(c); }
      else replies[q.i(8)].push_back(c);
    }
    for (auto& c : top) {
      auto it = replies.find(c["id"].get<int64_t>());
      if (it != replies.end()) c["replies"] = it->second;
    }
    std::stable_sort(top.begin(), top.end(), [](const json& a, const json& b) {
      if (a["likes"] != b["likes"]) return a["likes"].get<int64_t>() > b["likes"].get<int64_t>();
      return a["id"].get<int64_t>() > b["id"].get<int64_t>();
    });
    send_json(res, json{{"comments", top}, {"mode", "everyone"}, {"can_comment", me != 0}, {"hidden", me == owner ? hidden : 0}});
  });

  svr.Post(R"(/api/posts/(\d+)/comments)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.limiter.hit("comment:" + std::to_string(u->id), 20, 60))
      return send_error(res, 429, "You're commenting too fast. Slow down a little.");
    json b;
    if (!parse_body(req, res, b)) return;
    auto body = clean_text(str_field(b, "body"), 500, true);
    if (body.empty()) return send_error(res, 400, "Write something first");
    auto pid = to_id(req.matches[1]);
    auto owner = visible_post_owner(app, u->id, pid);
    if (!owner) return send_error(res, 404, "Post not found");
    int64_t parent = b.value("parent_id", int64_t(0)), parent_author = 0;
    {
      Lock lk(app.db.mu);
      if (parent) {
        Stmt p(app.db, "SELECT COALESCE(parent_id, id), user_id FROM post_comments WHERE id = ?1 AND post_id = ?2");
        p.bi(1, parent).bi(2, pid);
        if (!p.step()) return send_error(res, 404, "The comment you're replying to is gone");
        parent = p.i(0);
        parent_author = p.i(1);
      }
      Stmt ins(app.db, "INSERT INTO post_comments (post_id, user_id, body, parent_id, created_at) VALUES (?1, ?2, ?3, ?4, ?5)");
      ins.bi(1, pid).bi(2, u->id).bt(3, body).bi(5, now_s());
      if (parent) ins.bi(4, parent); else ins.bnull(4);
      ins.run();
    }
    auto cid = app.db.last_id();
    notify(app, owner, u->id, "post_comment", 0, body);
    if (parent_author && parent_author != owner) notify(app, parent_author, u->id, "reply", 0, body);
    notify_mentions(app, u->id, body, 0, {owner, parent_author});
    send_json(res, json{{"id", cid}}, 201);
  });

  svr.Post(R"(/api/post-comments/(\d+)/like)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    int64_t pid = 0, author = 0;
    std::string body;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT post_id, user_id, body FROM post_comments WHERE id = ?1");
      q.bi(1, id);
      if (!q.step()) return send_error(res, 404, "Comment not found");
      pid = q.i(0); author = q.i(1); body = q.t(2);
    }
    if (!visible_post_owner(app, u->id, pid) || blocked_between(app, u->id, author)) return send_error(res, 404, "Comment not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM post_comment_likes WHERE user_id = ?1 AND comment_id = ?2").bi(1, u->id).bi(2, id).run();
    bool liked = app.db.changes() == 0;
    if (liked) {
      Stmt(app.db, "INSERT INTO post_comment_likes (user_id, comment_id, created_at) VALUES (?1, ?2, ?3)").bi(1, u->id).bi(2, id).bi(3, now_s()).run();
      notify(app, author, u->id, "comment_like", 0, body);
    }
    Stmt c(app.db, "SELECT COUNT(*) FROM post_comment_likes WHERE comment_id = ?1");
    c.bi(1, id);
    c.step();
    send_json(res, json{{"liked", liked}, {"likes", c.i(0)}});
  });

  svr.Delete(R"(/api/post-comments/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT c.user_id, p.user_id FROM post_comments c JOIN posts p ON p.id = c.post_id WHERE c.id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "Comment not found");
    if (q.i(0) != u->id && q.i(1) != u->id && !u->admin()) return send_error(res, 403, "You can't delete this comment");
    Stmt(app.db, "DELETE FROM post_comments WHERE id = ?1").bi(1, id).run();
    send_json(res, json{{"ok", true}});
  });

  // ---------- stories (24 hours) ----------
  svr.Get("/api/stories", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_json(res, json{{"users", json::array()}});
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT s.id, s.file, s.media, s.created_at, u.id, u.username, u.display_name, u.avatar, u.verified, "
           "EXISTS(SELECT 1 FROM story_views v WHERE v.story_id = s.id AND v.user_id = ?1), "
           "(SELECT COUNT(*) FROM story_views v WHERE v.story_id = s.id) "
           "FROM stories s JOIN users u ON u.id = s.user_id "
           "WHERE s.expires_at > ?2 AND u.banned = 0 AND (u.id = ?1 OR u.id IN "
           "(SELECT followee_id FROM follows WHERE follower_id = ?1 AND status = 'accepted')) "
           "AND NOT EXISTS(SELECT 1 FROM blocks b WHERE (b.blocker_id = ?1 AND b.blocked_id = u.id) OR (b.blocker_id = u.id AND b.blocked_id = ?1)) "
           "ORDER BY s.id ASC");
    q.bi(1, u->id).bi(2, now_s());
    std::vector<json> users;
    std::map<int64_t, std::size_t> idx;
    while (q.step()) {
      int64_t uid = q.i(4);
      if (!idx.count(uid)) {
        idx[uid] = users.size();
        users.push_back({{"username", q.t(5)}, {"display_name", q.t(6)}, {"avatar", media_url(q.t(7))}, {"verified", q.t(8)},
                         {"mine", uid == u->id}, {"items", json::array()}, {"unseen", false}});
      }
      auto& usr = users[idx[uid]];
      json it{{"id", q.i(0)}, {"url", media_url(q.t(1))}, {"media", q.t(2)}, {"created_at", q.i(3)}, {"seen", q.i(9) != 0}};
      if (uid == u->id) it["views"] = q.i(10);
      if (!q.i(9) && uid != u->id) usr["unseen"] = true;
      usr["items"].push_back(it);
    }
    // You first, then people with new stories, then the rest.
    std::stable_sort(users.begin(), users.end(), [](const json& a, const json& b) {
      if (a["mine"] != b["mine"]) return a["mine"].get<bool>();
      return a["unseen"].get<bool>() && !b["unseen"].get<bool>();
    });
    send_json(res, json{{"users", users}});
  });

  svr.Post("/api/stories", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!req.is_multipart_form_data() || !req.has_file("file")) return send_error(res, 400, "Attach a photo or a short video");
    if (!app.limiter.hit("story:" + std::to_string(u->id), 30, 86400)) return send_error(res, 429, "That's a lot of stories for one day");
    auto f = req.get_file_value("file");
    auto token = crypto::random_token(18);
    std::string name, media_kind;
    auto img = media::sniff_image(f.content);
    if (!img.empty()) {
      std::string clean;
      if (!media::strip_image_metadata(f.content, img, clean)) return send_error(res, 400, "That image looks damaged");
      name = token + "." + img;
      media_kind = "image";
      std::ofstream out(fs::path(app.cfg.media_dir()) / name, std::ios::binary);
      out.write(clean.data(), static_cast<std::streamsize>(clean.size()));
    } else if (!media::sniff_video(f.content).empty()) {
      if (!app.has_ffmpeg) return send_error(res, 400, "Video stories need ffmpeg on the server (run: make deps)");
      auto tmp = fs::path(app.cfg.tmp_dir()) / (token + ".story");
      {
        std::ofstream out(tmp, std::ios::binary);
        out.write(f.content.data(), static_cast<std::streamsize>(f.content.size()));
      }
      name = token + ".mp4";
      media_kind = "video";
      auto jpg = fs::path(app.cfg.tmp_dir()) / (token + ".jpg");
      bool ok = media::transcode(tmp.string(), (fs::path(app.cfg.media_dir()) / name).string(), jpg.string(), 0.2);
      std::error_code ec;
      fs::remove(tmp, ec);
      fs::remove(jpg, ec);
      if (!ok) return send_error(res, 422, "We couldn't process that video");
      if (media::duration((fs::path(app.cfg.media_dir()) / name).string()) > 61) {
        remove_media(app, name);
        return send_error(res, 400, "Story videos can be up to 60 seconds");
      }
    } else {
      return send_error(res, 415, "Stories can be a JPEG/PNG photo or a video");
    }
    Lock lk(app.db.mu);
    Stmt(app.db, "INSERT INTO stories (user_id, file, media, created_at, expires_at) VALUES (?1, ?2, ?3, ?4, ?5)")
        .bi(1, u->id).bt(2, name).bt(3, media_kind).bi(4, now_s()).bi(5, now_s() + 86400).run();
    send_json(res, json{{"id", app.db.last_id()}}, 201);
  });

  svr.Post(R"(/api/stories/(\d+)/view)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    Lock lk(app.db.mu);
    Stmt(app.db, "INSERT OR IGNORE INTO story_views (story_id, user_id, viewed_at) "
                 "SELECT id, ?2, ?3 FROM stories WHERE id = ?1 AND user_id <> ?2 AND expires_at > ?3")
        .bi(1, to_id(req.matches[1])).bi(2, u->id).bi(3, now_s()).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Get(R"(/api/stories/(\d+)/viewers)", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT u.username, u.display_name, u.avatar, u.verified, v.viewed_at FROM story_views v "
           "JOIN stories s ON s.id = v.story_id JOIN users u ON u.id = v.user_id "
           "WHERE v.story_id = ?1 AND s.user_id = ?2 ORDER BY v.viewed_at DESC");
    q.bi(1, to_id(req.matches[1])).bi(2, u->id);
    json arr = json::array();
    while (q.step())
      arr.push_back({{"username", q.t(0)}, {"display_name", q.t(1)}, {"avatar", media_url(q.t(2))}, {"verified", q.t(3)}, {"at", q.i(4)}});
    send_json(res, json{{"viewers", arr}});
  });

  svr.Delete(R"(/api/stories/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    std::string file;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT file, user_id FROM stories WHERE id = ?1");
      q.bi(1, to_id(req.matches[1]));
      if (!q.step()) return send_error(res, 404, "Story not found");
      if (q.i(1) != u->id && !u->admin()) return send_error(res, 403, "You can only delete your own stories");
      file = q.t(0);
      Stmt(app.db, "DELETE FROM stories WHERE id = ?1").bi(1, to_id(req.matches[1])).run();
    }
    remove_media(app, file);
    send_json(res, json{{"ok", true}});
  });
}

}  // namespace axiom
