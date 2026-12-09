// Public API: feed, videos, uploads, likes, comments, follows, profiles, search.
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>

#include "app.hpp"
#include "crypto.hpp"
#include "media.hpp"

namespace axiom {
namespace fs = std::filesystem;

namespace {

constexpr const char* kVideoSelect =
    "SELECT v.id, v.file, v.caption, v.created_at, v.views, u.username, u.display_name, "
    "(SELECT COUNT(*) FROM likes l WHERE l.video_id = v.id), "
    "(SELECT COUNT(*) FROM comments c WHERE c.video_id = v.id), "
    "EXISTS(SELECT 1 FROM likes l WHERE l.video_id = v.id AND l.user_id = ?1), "
    "EXISTS(SELECT 1 FROM follows f WHERE f.follower_id = ?1 AND f.followee_id = u.id), "
    "u.id, v.poster, u.avatar, u.verified "
    "FROM videos v JOIN users u ON u.id = v.user_id WHERE u.banned = 0 ";

json video_json(const Stmt& q, int64_t me) {
  return json{{"id", q.i(0)},
              {"url", "/media/" + q.t(1)},
              {"caption", q.t(2)},
              {"created_at", q.i(3)},
              {"views", q.i(4)},
              {"poster", media_url(q.t(12))},
              {"author", {{"username", q.t(5)}, {"display_name", q.t(6)}, {"avatar", media_url(q.t(13))},
                          {"verified", q.t(14)}}},
              {"likes", q.i(7)},
              {"comments", q.i(8)},
              {"liked", q.i(9) != 0},
              {"following", q.i(10) != 0},
              {"mine", q.i(11) == me}};
}

json video_list(Stmt& q, int64_t me) {
  json arr = json::array();
  while (q.step()) arr.push_back(video_json(q, me));
  return arr;
}

int64_t to_id(const std::string& s) {
  try {
    return s.empty() ? 0 : std::stoll(s);
  } catch (...) {
    return 0;
  }
}

int64_t me_id(App& app, const Request& req) {
  auto u = current_user(app, req);
  return u ? u->id : 0;
}

// Escape % and _ so user text is matched literally inside LIKE.
std::string like_pattern(const std::string& s) {
  std::string out = "%";
  for (char c : s) {
    if (c == '%' || c == '_' || c == '\\') out += '\\';
    out += c;
  }
  return out + "%";
}

bool video_exists(App& app, int64_t id) {
  Lock lk(app.db.mu);
  Stmt q(app.db, "SELECT 1 FROM videos WHERE id = ?1");
  q.bi(1, id);
  return q.step();
}

}  // namespace

void remove_media(App& app, const std::string& file) {
  if (file.empty() || file.find('/') != std::string::npos || file.find("..") != std::string::npos) return;
  std::error_code ec;
  fs::remove(fs::path(app.cfg.media_dir()) / file, ec);
}

void audit(App& app, int64_t admin_id, const std::string& action, const std::string& target) {
  Lock lk(app.db.mu);
  Stmt(app.db, "INSERT INTO audit_log (admin_id, action, target, created_at) VALUES (?1, ?2, ?3, ?4)")
      .bi(1, admin_id).bt(2, action).bt(3, target).bi(4, now_s()).run();
}

void register_api_routes(httplib::Server& svr, App& app) {
  // ---------- feed ----------
  svr.Get("/api/feed", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    bool following = req.get_param_value("mode") == "following";
    if (following && !me) return send_error(res, 401, "Sign in to see who you follow");
    int64_t before = to_id(req.get_param_value("before"));
    std::string sql = kVideoSelect;
    sql += "AND (?2 = 0 OR v.id < ?2) ";
    if (following) sql += "AND v.user_id IN (SELECT followee_id FROM follows WHERE follower_id = ?1) ";
    sql += "ORDER BY v.id DESC LIMIT 8";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, me).bi(2, before);
    auto vids = video_list(q, me);
    json out{{"videos", vids}, {"next", nullptr}};
    if (vids.size() == 8) out["next"] = vids.back()["id"];
    send_json(res, out);
  });

  svr.Get(R"(/api/videos/(\d+))", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    std::string sql = std::string(kVideoSelect) + "AND v.id = ?2";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, me).bi(2, to_id(req.matches[1]));
    if (!q.step()) return send_error(res, 404, "Video not found");
    send_json(res, video_json(q, me));
  });

  // Counted at most once per network per video every 10 minutes.
  svr.Post(R"(/api/videos/(\d+)/view)", [&](const Request& req, Response& res) {
    auto id = to_id(req.matches[1]);
    if (app.limiter.hit("view:" + client_ip(app, req) + ":" + std::to_string(id), 1, 600)) {
      Lock lk(app.db.mu);
      Stmt(app.db, "UPDATE videos SET views = views + 1 WHERE id = ?1").bi(1, id).run();
    }
    send_json(res, json{{"ok", true}});
  });

  // ---------- upload ----------
  svr.Post("/api/videos", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!req.is_multipart_form_data() || !req.has_file("file"))
      return send_error(res, 400, "Attach a video file");
    auto file = req.get_file_value("file");
    if (file.content.empty()) return send_error(res, 400, "The file is empty");
    if (file.content.size() > app.cfg.max_upload_mb * 1024 * 1024)
      return send_error(res, 413, "Video is too large (max " + std::to_string(app.cfg.max_upload_mb) + " MB)");
    auto kind = media::sniff_video(file.content);
    if (kind.empty())
      return send_error(res, 415, "That file isn't a supported video. Use MP4, MOV, M4V, WebM or MKV.");
    if (!app.limiter.hit("upload:" + std::to_string(u->id), 20, 3600))
      return send_error(res, 429, "Upload limit reached (20 per hour)");
    std::string caption;
    if (req.has_file("caption")) caption = clean_text(req.get_file_value("caption").content, 300, true);

    auto id = crypto::random_token(18);
    std::string name, poster, mime;
    std::error_code ec;
    if (app.has_ffmpeg) {
      // Re-encode: plays everywhere, strips location/camera metadata, makes a poster frame.
      if (app.transcoding.fetch_add(1) >= 2) {
        app.transcoding--;
        return send_error(res, 503, "The server is busy processing other videos. Try again in a minute.");
      }
      auto tmp = fs::path(app.cfg.tmp_dir()) / (id + ".upload");
      {
        std::ofstream out(tmp, std::ios::binary);
        out.write(file.content.data(), static_cast<std::streamsize>(file.content.size()));
      }
      auto mp4 = fs::path(app.cfg.media_dir()) / (id + ".mp4");
      auto jpg = fs::path(app.cfg.media_dir()) / (id + ".jpg");
      bool ok = media::transcode(tmp.string(), mp4.string(), jpg.string());
      fs::remove(tmp, ec);
      app.transcoding--;
      if (!ok) return send_error(res, 422, "We couldn't process that video. Try exporting it as MP4 and upload again.");
      name = id + ".mp4";
      mime = "video/mp4";
      if (fs::exists(jpg, ec)) poster = id + ".jpg";
    } else {
      name = id + (kind == "mp4" ? ".mp4" : ".webm");
      mime = kind == "mp4" ? "video/mp4" : "video/webm";
      std::ofstream out(fs::path(app.cfg.media_dir()) / name, std::ios::binary);
      out.write(file.content.data(), static_cast<std::streamsize>(file.content.size()));
      if (!out) return send_error(res, 500, "Could not save the file");
    }
    try {
      Lock lk(app.db.mu);
      Stmt ins(app.db,
               "INSERT INTO videos (user_id, file, mime, caption, poster, created_at) VALUES (?1, ?2, ?3, ?4, ?5, ?6)");
      ins.bi(1, u->id).bt(2, name).bt(3, mime).bt(4, caption).bt(5, poster).bi(6, now_s());
      ins.run();
      send_json(res, json{{"id", app.db.last_id()}}, 201);
    } catch (...) {
      remove_media(app, name);
      remove_media(app, poster);
      throw;
    }
  });

  svr.Delete(R"(/api/videos/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    std::string file, poster;
    int64_t owner = 0;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT user_id, file, poster FROM videos WHERE id = ?1");
      q.bi(1, id);
      if (!q.step()) return send_error(res, 404, "Video not found");
      owner = q.i(0);
      file = q.t(1);
      poster = q.t(2);
      if (owner != u->id && !u->admin()) return send_error(res, 403, "You can only delete your own videos");
      Stmt(app.db, "DELETE FROM videos WHERE id = ?1").bi(1, id).run();
    }
    remove_media(app, file);
    remove_media(app, poster);
    if (owner != u->id) audit(app, u->id, "delete_video", "video " + std::to_string(id));
    send_json(res, json{{"ok", true}});
  });

  // ---------- likes ----------
  svr.Post(R"(/api/videos/(\d+)/like)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    if (!video_exists(app, id)) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM likes WHERE user_id = ?1 AND video_id = ?2").bi(1, u->id).bi(2, id).run();
    bool liked = app.db.changes() == 0;
    if (liked)
      Stmt(app.db, "INSERT INTO likes (user_id, video_id, created_at) VALUES (?1, ?2, ?3)")
          .bi(1, u->id).bi(2, id).bi(3, now_s()).run();
    Stmt own(app.db, "SELECT user_id FROM videos WHERE id = ?1");
    own.bi(1, id);
    if (own.step()) {
      if (liked) notify(app, own.i(0), u->id, "like", id);
      else unnotify(app, own.i(0), u->id, "like", id);
    }
    Stmt c(app.db, "SELECT COUNT(*) FROM likes WHERE video_id = ?1");
    c.bi(1, id);
    c.step();
    send_json(res, json{{"liked", liked}, {"likes", c.i(0)}});
  });

  // ---------- comments ----------
  svr.Get(R"(/api/videos/(\d+)/comments)", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    int64_t me = u ? u->id : 0;
    bool admin = u && u->admin();
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT c.id, c.body, c.created_at, u.username, u.display_name, c.user_id, v.user_id, u.avatar, u.verified "
           "FROM comments c JOIN users u ON u.id = c.user_id JOIN videos v ON v.id = c.video_id "
           "WHERE c.video_id = ?1 AND u.banned = 0 ORDER BY c.id DESC LIMIT 200");
    q.bi(1, to_id(req.matches[1]));
    json arr = json::array();
    while (q.step())
      arr.push_back({{"id", q.i(0)},
                     {"body", q.t(1)},
                     {"created_at", q.i(2)},
                     {"author", {{"username", q.t(3)}, {"display_name", q.t(4)}, {"avatar", media_url(q.t(7))},
                                 {"verified", q.t(8)}}},
                     {"can_delete", me && (q.i(5) == me || q.i(6) == me || admin)}});
    send_json(res, json{{"comments", arr}});
  });

  svr.Post(R"(/api/videos/(\d+)/comments)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.limiter.hit("comment:" + std::to_string(u->id), 20, 60))
      return send_error(res, 429, "You're commenting too fast. Slow down a little.");
    json b;
    if (!parse_body(req, res, b)) return;
    auto body = clean_text(str_field(b, "body"), 500, true);
    if (body.empty()) return send_error(res, 400, "Write something first");
    auto id = to_id(req.matches[1]);
    if (!video_exists(app, id)) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "INSERT INTO comments (video_id, user_id, body, created_at) VALUES (?1, ?2, ?3, ?4)")
        .bi(1, id).bi(2, u->id).bt(3, body).bi(4, now_s()).run();
    auto comment_id = app.db.last_id();
    Stmt own(app.db, "SELECT user_id FROM videos WHERE id = ?1");
    own.bi(1, id);
    if (own.step()) notify(app, own.i(0), u->id, "comment", id, body);
    send_json(res, json{{"id", comment_id}}, 201);
  });

  svr.Delete(R"(/api/comments/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT c.user_id, v.user_id FROM comments c JOIN videos v ON v.id = c.video_id WHERE c.id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "Comment not found");
    if (q.i(0) != u->id && q.i(1) != u->id && !u->admin())
      return send_error(res, 403, "You can't delete this comment");
    bool by_admin = q.i(0) != u->id && q.i(1) != u->id;
    Stmt(app.db, "DELETE FROM comments WHERE id = ?1").bi(1, id).run();
    if (by_admin) audit(app, u->id, "delete_comment", "comment " + std::to_string(id));
    send_json(res, json{{"ok", true}});
  });

  // ---------- reports ----------
  svr.Post(R"(/api/videos/(\d+)/report)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto reason = clean_text(str_field(b, "reason"), 300, false);
    if (reason.empty()) return send_error(res, 400, "Choose a reason");
    auto id = to_id(req.matches[1]);
    if (!video_exists(app, id)) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt(app.db,
         "INSERT INTO reports (video_id, reporter_id, reason, created_at) VALUES (?1, ?2, ?3, ?4) "
         "ON CONFLICT (video_id, reporter_id) DO UPDATE SET reason = excluded.reason, status = 'open'")
        .bi(1, id).bi(2, u->id).bt(3, reason).bi(4, now_s()).run();
    send_json(res, json{{"ok", true}});
  });

  // ---------- profiles & follows ----------
  svr.Get(R"(/api/users/([A-Za-z0-9_.]{1,24}))", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT u.id, u.username, u.display_name, u.bio, u.created_at, u.role, "
           "(SELECT COUNT(*) FROM follows WHERE followee_id = u.id), "
           "(SELECT COUNT(*) FROM follows WHERE follower_id = u.id), "
           "(SELECT COUNT(*) FROM likes l JOIN videos v ON v.id = l.video_id WHERE v.user_id = u.id), "
           "EXISTS(SELECT 1 FROM follows WHERE follower_id = ?2 AND followee_id = u.id), "
           "u.avatar, u.banner, u.website, u.location, u.accent, u.verified "
           "FROM users u WHERE u.username = ?1 AND u.banned = 0");
    q.bt(1, std::string(req.matches[1])).bi(2, me);
    if (!q.step()) return send_error(res, 404, "User not found");
    int64_t uid = q.i(0);
    json user{{"username", q.t(1)},  {"display_name", q.t(2)}, {"bio", q.t(3)},
              {"joined", q.i(4)},    {"admin", q.t(5) == "admin"}, {"owner", q.t(1) == app.cfg.owner},
              {"followers", q.i(6)}, {"following_count", q.i(7)}, {"likes", q.i(8)},
              {"following", q.i(9) != 0}, {"is_me", uid == me},
              {"avatar", media_url(q.t(10))}, {"banner", media_url(q.t(11))}, {"website", q.t(12)},
              {"location", q.t(13)}, {"accent", q.t(14)}, {"verified", q.t(15)}};
    std::string sql = std::string(kVideoSelect) + "AND v.user_id = ?2 ORDER BY v.id DESC LIMIT 120";
    Stmt v(app.db, sql.c_str());
    v.bi(1, me).bi(2, uid);
    user["videos"] = video_list(v, me);
    send_json(res, user);
  });

  svr.Post(R"(/api/users/([A-Za-z0-9_.]{1,24})/follow)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT id FROM users WHERE username = ?1 AND banned = 0");
    q.bt(1, std::string(req.matches[1]));
    if (!q.step()) return send_error(res, 404, "User not found");
    int64_t target = q.i(0);
    if (target == u->id) return send_error(res, 400, "You can't follow yourself");
    Stmt(app.db, "DELETE FROM follows WHERE follower_id = ?1 AND followee_id = ?2").bi(1, u->id).bi(2, target).run();
    bool following = app.db.changes() == 0;
    if (following)
      Stmt(app.db, "INSERT INTO follows (follower_id, followee_id, created_at) VALUES (?1, ?2, ?3)")
          .bi(1, u->id).bi(2, target).bi(3, now_s()).run();
    if (following) notify(app, target, u->id, "follow", 0);
    else unnotify(app, target, u->id, "follow", 0);
    send_json(res, json{{"following", following}});
  });

  svr.Get("/api/me/liked", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    if (!me) return send_error(res, 401, "Please sign in first");
    std::string sql = std::string(kVideoSelect) +
                      "AND v.id IN (SELECT video_id FROM likes WHERE user_id = ?1) ORDER BY v.id DESC LIMIT 120";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, me);
    send_json(res, json{{"videos", video_list(q, me)}});
  });

  // ---------- discovery ----------
  svr.Get("/api/search", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    auto term = clean_text(req.get_param_value("q"), 60, false);
    if (term.empty()) return send_json(res, json{{"users", json::array()}, {"videos", json::array()}});
    auto pat = like_pattern(term);
    Lock lk(app.db.mu);
    Stmt users(app.db,
               "SELECT username, display_name, avatar, verified FROM users WHERE banned = 0 AND "
               "(username LIKE ?1 ESCAPE '\\' OR display_name LIKE ?1 ESCAPE '\\') LIMIT 12");
    users.bt(1, pat);
    json ua = json::array();
    while (users.step())
      ua.push_back({{"username", users.t(0)}, {"display_name", users.t(1)}, {"avatar", media_url(users.t(2))},
                    {"verified", users.t(3)}});
    std::string sql = std::string(kVideoSelect) +
                      "AND (v.caption LIKE ?2 ESCAPE '\\' OR u.username LIKE ?2 ESCAPE '\\') "
                      "ORDER BY v.id DESC LIMIT 48";
    Stmt v(app.db, sql.c_str());
    v.bi(1, me).bt(2, pat);
    send_json(res, json{{"users", ua}, {"videos", video_list(v, me)}});
  });

  svr.Get("/api/trending", [&](const Request&, Response& res) {
    std::map<std::string, int> counts;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT caption FROM videos ORDER BY id DESC LIMIT 500");
      while (q.step()) {
        auto c = q.t(0);
        for (std::size_t i = 0; i < c.size(); i++) {
          if (c[i] != '#') continue;
          std::size_t j = i + 1;
          while (j < c.size() && (std::isalnum(static_cast<unsigned char>(c[j])) || c[j] == '_')) j++;
          if (j - i > 1 && j - i <= 40) {
            std::string tag = c.substr(i + 1, j - i - 1);
            for (auto& ch : tag) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            counts[tag]++;
          }
          i = j - 1;
        }
      }
    }
    std::vector<std::pair<std::string, int>> v(counts.begin(), counts.end());
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
    json tags = json::array();
    for (std::size_t i = 0; i < v.size() && i < 12; i++) tags.push_back({{"tag", v[i].first}, {"count", v[i].second}});
    send_json(res, json{{"tags", tags}});
  });
}

}  // namespace axiom
