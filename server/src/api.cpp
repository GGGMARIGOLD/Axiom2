// Public API: feed, videos, likes, saves, comments, follows, profiles, search.
// Privacy rules (private accounts, blocks, mutes, drafts) are enforced in SQL here, so a video
// someone may not see never leaves the server.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <vector>

#include "app.hpp"
#include "crypto.hpp"
#include "media.hpp"
#include "video_sql.hpp"

namespace axiom {
namespace fs = std::filesystem;

json video_json(const Stmt& q, int64_t me) {
  json overlays = json::parse(q.t(20), nullptr, false);
  if (!overlays.is_array()) overlays = json::array();
  int64_t sound_id = q.is_null(21) ? q.i(0) : q.i(21);
  std::string sound_name = q.t(22);
  if (sound_name.empty()) sound_name = "Original sound · @" + q.t(5);
  return json{{"id", q.i(0)},
              {"url", "/media/" + q.t(1)},
              {"caption", q.t(2)},
              {"created_at", q.i(3)},
              {"views", q.i(4)},
              {"poster", media_url(q.t(12))},
              {"author", {{"username", q.t(5)}, {"display_name", q.t(6)}, {"avatar", media_url(q.t(13))},
                          {"verified", q.t(14)}, {"private", q.i(28) != 0}}},
              {"likes", q.i(7)},
              {"comments", q.i(8)},
              {"liked", q.i(9) != 0},
              {"following", q.i(10) != 0},
              {"requested", q.i(26) != 0},
              {"mine", q.i(11) == me},
              {"saved", q.i(15) != 0},
              {"pinned", q.i(16) != 0},
              {"comments_mode", q.t(17)},
              {"status", q.t(18)},
              {"publish_at", q.i(19)},
              {"overlays", overlays},
              {"sound", {{"id", sound_id}, {"name", sound_name}}},
              {"duet_of", q.is_null(23) ? json(nullptr) : json(q.i(23))},
              {"duration", q.t(27).empty() ? 0.0 : std::stod(q.t(27))},
              {"position", q.is_null(29) ? 0.0 : std::stod(q.t(29))},
              {"title", q.t(30)},
              {"kind", q.t(31)},
              {"processing", q.i(32)},
              {"reposts", q.i(33)},
              {"reposted", q.i(34) != 0}};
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

std::string like_pattern(const std::string& s) {
  std::string out = "%";
  for (char c : s) {
    if (c == '%' || c == '_' || c == '\\') out += '\\';
    out += c;
  }
  return out + "%";
}

// Returns the owner's id if `me` may see this published video (or it's theirs), else 0.
int64_t visible_video_owner(App& app, int64_t me, int64_t video_id) {
  std::string sql = std::string("SELECT u.id FROM videos v JOIN users u ON u.id = v.user_id WHERE u.banned = 0 AND ") +
                    kCanSeeAuthor + "AND (" + kPublished + " OR v.user_id = ?1) AND v.id = ?2";
  Lock lk(app.db.mu);
  Stmt q(app.db, sql.c_str());
  q.bi(1, me).bi(2, video_id);
  return q.step() ? q.i(0) : 0;
}

bool blocked_between(App& app, int64_t a, int64_t b) {
  Lock lk(app.db.mu);
  Stmt q(app.db,
         "SELECT 1 FROM blocks WHERE (blocker_id = ?1 AND blocked_id = ?2) OR (blocker_id = ?2 AND blocked_id = ?1)");
  q.bi(1, a).bi(2, b);
  return q.step();
}

void notify_mentions(App& app, int64_t actor, const std::string& text, int64_t video_id,
                     const std::vector<int64_t>& skip) {
  static const std::regex re(R"((^|[^A-Za-z0-9_.])@([a-z0-9_.]{3,24}))");
  std::set<std::string> names;
  for (std::sregex_iterator it(text.begin(), text.end(), re), end; it != end && names.size() < 5; ++it)
    names.insert((*it)[2]);
  for (auto& n : names) {
    int64_t uid = 0;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT id FROM users WHERE username = ?1 AND banned = 0");
      q.bt(1, n);
      if (q.step()) uid = q.i(0);
    }
    if (uid && uid != actor && std::find(skip.begin(), skip.end(), uid) == skip.end() && !blocked_between(app, uid, actor))
      notify(app, uid, actor, "mention", video_id, text);
  }
}

std::vector<std::string> split_words(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == '\n') {
      if (!cur.empty()) out.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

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

namespace {

// Ranks recent videos by engagement, freshness and who you follow.
double rank_score(const json& v, double watch_seconds, int64_t completions, int64_t me, int64_t now) {
  double age_h = std::max(0.0, double(now - v["created_at"].get<int64_t>()) / 3600.0);
  double views = v["views"].get<int64_t>();
  double avg_watch = views > 0 ? watch_seconds / views : 0;
  double eng = v["likes"].get<int64_t>() * 3.0 + v["comments"].get<int64_t>() * 4.0 + views * 0.25 +
               completions * 2.0 + std::min(avg_watch, 60.0) * 0.3;
  double score = (eng + 2.0) / std::pow(age_h + 2.0, 1.25);
  if (v["following"].get<bool>()) score *= 1.6;
  if (v["mine"].get<bool>()) score *= 0.4;
  // A little per-person, per-day variety so everyone's feed isn't identical.
  uint64_t h = uint64_t(v["id"].get<int64_t>()) * 2654435761ull ^ uint64_t(me) * 40503ull ^ uint64_t(now / 86400);
  h ^= h >> 13;
  score *= 0.85 + double(h % 1000) / 1000.0 * 0.3;
  return score;
}

}  // namespace

void register_api_routes(httplib::Server& svr, App& app) {
  // ---------- feed ----------
  svr.Get("/api/feed", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    bool following = req.get_param_value("mode") == "following";
    if (following && !me) return send_error(res, 401, "Sign in to see who you follow");
    int64_t cursor = to_id(req.get_param_value("cursor"));
    if (!cursor) cursor = to_id(req.get_param_value("before"));
    // kind=short (vertical, under 3 minutes) or kind=video (3 minutes and longer).
    std::string kind = req.get_param_value("kind") == "video" ? "video" : "short";
    int64_t page = std::clamp<int64_t>(to_id(req.get_param_value("limit")), 0, 24);
    if (!page) page = kind == "video" ? 12 : 8;
    std::string sql = std::string(kVideoSelect) + "AND " + kPublished + " AND " + kNotMuted + "AND v.kind = '" + kind + "' ";
    if (following) {
      sql += "AND v.user_id IN (SELECT followee_id FROM follows WHERE follower_id = ?1 AND status = 'accepted') "
             "AND (?2 = 0 OR v.id < ?2) ORDER BY v.id DESC LIMIT ?3";
      Lock lk(app.db.mu);
      Stmt q(app.db, sql.c_str());
      q.bi(1, me).bi(2, cursor).bi(3, page);
      auto vids = video_list(q, me);
      json out{{"videos", vids}, {"next", nullptr}};
      if (static_cast<int64_t>(vids.size()) == page) out["next"] = vids.back()["id"];
      return send_json(res, out);
    }
    // For You: score the newest 600 videos, then page through the ranking.
    sql += "ORDER BY v.id DESC LIMIT 600";
    std::vector<std::pair<double, json>> ranked;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, sql.c_str());
      q.bi(1, me);
      int64_t now = now_s();
      while (q.step()) {
        auto v = video_json(q, me);
        ranked.push_back({rank_score(v, std::stod(q.t(24).empty() ? "0" : q.t(24)), q.i(25), me, now), v});
      }
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](auto& a, auto& b) { return a.first > b.first; });
    json vids = json::array();
    std::size_t start = static_cast<std::size_t>(std::max<int64_t>(0, cursor));
    std::size_t n = static_cast<std::size_t>(page);
    for (std::size_t i = start; i < ranked.size() && i < start + n; i++) vids.push_back(ranked[i].second);
    json out{{"videos", vids}, {"next", nullptr}};
    if (start + n < ranked.size()) out["next"] = start + n;
    send_json(res, out);
  });

  svr.Get(R"(/api/videos/(\d+))", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    std::string sql = std::string(kVideoSelect) + "AND (" + kPublished + " OR v.user_id = ?1) AND v.id = ?2";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, me).bi(2, to_id(req.matches[1]));
    if (!q.step()) return send_error(res, 404, "Video not found");
    send_json(res, video_json(q, me));
  });

  // A view counts at most once per network per video every 10 minutes.
  svr.Post(R"(/api/videos/(\d+)/view)", [&](const Request& req, Response& res) {
    auto id = to_id(req.matches[1]);
    if (app.limiter.hit("view:" + client_ip(app, req) + ":" + std::to_string(id), 1, 600)) {
      Lock lk(app.db.mu);
      Stmt(app.db, "UPDATE videos SET views = views + 1 WHERE id = ?1").bi(1, id).run();
      if (app.db.changes())
        Stmt(app.db,
             "INSERT INTO view_days (video_id, day, views) VALUES (?1, ?2, 1) "
             "ON CONFLICT (video_id, day) DO UPDATE SET views = views + 1")
            .bi(1, id).bi(2, now_s() / 86400).run();
    }
    send_json(res, json{{"ok", true}});
  });

  // How long someone watched: feeds the For You ranking and creator stats.
  svr.Post(R"(/api/videos/(\d+)/watch)", [&](const Request& req, Response& res) {
    auto id = to_id(req.matches[1]);
    json b;
    if (!parse_body(req, res, b)) return;
    double secs = b.value("seconds", 0.0);
    bool done = b.value("completed", false);
    if (!std::isfinite(secs) || secs < 0) secs = 0;
    secs = std::min(secs, 600.0);
    if (app.limiter.hit("watch:" + client_ip(app, req) + ":" + std::to_string(id), 1, 60)) {
      Lock lk(app.db.mu);
      Stmt(app.db, "UPDATE videos SET watch_seconds = watch_seconds + ?1, completions = completions + ?2 WHERE id = ?3")
          .bt(1, std::to_string(secs)).bi(2, done ? 1 : 0).bi(3, id).run();
    }
    send_json(res, json{{"ok", true}});
  });

  // Owner edits: caption, who can comment, pin.
  svr.Put(R"(/api/videos/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto id = to_id(req.matches[1]);
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT user_id FROM videos WHERE id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "Video not found");
    if (q.i(0) != u->id) return send_error(res, 403, "Only the creator can edit this video");
    if (b.contains("caption"))
      Stmt(app.db, "UPDATE videos SET caption = ?1 WHERE id = ?2")
          .bt(1, clean_text(str_field(b, "caption"), 5000, true)).bi(2, id).run();
    if (b.contains("title"))
      Stmt(app.db, "UPDATE videos SET title = ?1 WHERE id = ?2")
          .bt(1, clean_text(str_field(b, "title"), 100, false)).bi(2, id).run();
    if (b.contains("comments_mode")) {
      auto m = str_field(b, "comments_mode");
      if (m != "everyone" && m != "followers" && m != "off") return send_error(res, 400, "Unknown comment setting");
      Stmt(app.db, "UPDATE videos SET comments_mode = ?1 WHERE id = ?2").bt(1, m).bi(2, id).run();
    }
    if (b.contains("pinned")) {
      bool pin = b.value("pinned", false);
      if (pin) {
        Stmt c(app.db, "SELECT COUNT(*) FROM videos WHERE user_id = ?1 AND pinned = 1 AND id <> ?2");
        c.bi(1, u->id).bi(2, id);
        c.step();
        if (c.i(0) >= 3) return send_error(res, 400, "You can pin up to 3 videos. Unpin one first.");
      }
      Stmt(app.db, "UPDATE videos SET pinned = ?1 WHERE id = ?2").bi(1, pin ? 1 : 0).bi(2, id).run();
    }
    send_json(res, json{{"ok", true}});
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

  // ---------- likes & saves ----------
  svr.Post(R"(/api/videos/(\d+)/like)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    auto owner = visible_video_owner(app, u->id, id);
    if (!owner) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM likes WHERE user_id = ?1 AND video_id = ?2").bi(1, u->id).bi(2, id).run();
    bool liked = app.db.changes() == 0;
    if (liked)
      Stmt(app.db, "INSERT INTO likes (user_id, video_id, created_at) VALUES (?1, ?2, ?3)")
          .bi(1, u->id).bi(2, id).bi(3, now_s()).run();
    if (liked) notify(app, owner, u->id, "like", id);
    else unnotify(app, owner, u->id, "like", id);
    Stmt c(app.db, "SELECT COUNT(*) FROM likes WHERE video_id = ?1");
    c.bi(1, id);
    c.step();
    send_json(res, json{{"liked", liked}, {"likes", c.i(0)}});
  });

  svr.Post(R"(/api/videos/(\d+)/save)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    if (!visible_video_owner(app, u->id, id)) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM saves WHERE user_id = ?1 AND video_id = ?2").bi(1, u->id).bi(2, id).run();
    bool saved = app.db.changes() == 0;
    if (saved)
      Stmt(app.db, "INSERT INTO saves (user_id, video_id, created_at) VALUES (?1, ?2, ?3)")
          .bi(1, u->id).bi(2, id).bi(3, now_s()).run();
    send_json(res, json{{"saved", saved}});
  });

  // ---------- comments ----------
  svr.Get(R"(/api/videos/(\d+)/comments)", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    int64_t me = u ? u->id : 0;
    bool admin = u && u->admin();
    auto vid = to_id(req.matches[1]);
    auto owner = visible_video_owner(app, me, vid);
    if (!owner) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt info(app.db,
              "SELECT v.comments_mode, u.filter_words, "
              "EXISTS(SELECT 1 FROM follows WHERE follower_id = ?2 AND followee_id = u.id AND status = 'accepted') "
              "FROM videos v JOIN users u ON u.id = v.user_id WHERE v.id = ?1");
    info.bi(1, vid).bi(2, me);
    info.step();
    std::string mode = info.t(0);
    std::vector<std::string> filters;
    for (auto& w : split_words(info.t(1))) filters.push_back(lower(w));
    bool follower = info.i(2) != 0;
    bool can_comment = me && mode != "off" && !(mode == "followers" && !follower && me != owner);
    if (me == owner && me) can_comment = true;

    Stmt q(app.db,
           "SELECT c.id, c.body, c.created_at, u.username, u.display_name, c.user_id, u.avatar, u.verified, "
           "c.parent_id, (SELECT COUNT(*) FROM comment_likes cl WHERE cl.comment_id = c.id), "
           "EXISTS(SELECT 1 FROM comment_likes cl WHERE cl.comment_id = c.id AND cl.user_id = ?2) "
           "FROM comments c JOIN users u ON u.id = c.user_id "
           "WHERE c.video_id = ?1 AND u.banned = 0 "
           "AND NOT EXISTS(SELECT 1 FROM blocks b WHERE (b.blocker_id = ?2 AND b.blocked_id = c.user_id) "
           "OR (b.blocker_id = c.user_id AND b.blocked_id = ?2)) "
           "AND NOT EXISTS(SELECT 1 FROM mutes m WHERE m.muter_id = ?2 AND m.muted_id = c.user_id) "
           "ORDER BY c.id ASC LIMIT 1000");
    q.bi(1, vid).bi(2, me);
    std::vector<json> top;
    std::map<int64_t, json> replies;  // parent id -> array
    int hidden = 0;
    while (q.step()) {
      auto body = q.t(1);
      if (q.i(5) != me && !filters.empty()) {
        auto lb = lower(body);
        bool hit = std::any_of(filters.begin(), filters.end(), [&](auto& w) { return lb.find(w) != std::string::npos; });
        if (hit) { hidden++; continue; }
      }
      json c{{"id", q.i(0)}, {"body", body}, {"created_at", q.i(2)},
             {"author", {{"username", q.t(3)}, {"display_name", q.t(4)}, {"avatar", media_url(q.t(6))},
                         {"verified", q.t(7)}, {"is_creator", q.i(5) == owner}}},
             {"likes", q.i(9)}, {"liked", q.i(10) != 0},
             {"can_delete", me && (q.i(5) == me || owner == me || admin)}};
      if (q.is_null(8)) {
        c["replies"] = json::array();
        top.push_back(c);
      } else {
        replies[q.i(8)].push_back(c);
      }
    }
    for (auto& c : top) {
      auto it = replies.find(c["id"].get<int64_t>());
      if (it != replies.end()) c["replies"] = it->second;
    }
    // Most-liked first, then newest.
    std::stable_sort(top.begin(), top.end(), [](const json& a, const json& b) {
      if (a["likes"] != b["likes"]) return a["likes"].get<int64_t>() > b["likes"].get<int64_t>();
      return a["id"].get<int64_t>() > b["id"].get<int64_t>();
    });
    send_json(res, json{{"comments", top}, {"mode", mode}, {"can_comment", can_comment},
                        {"hidden", me == owner ? hidden : 0}});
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
    auto owner = visible_video_owner(app, u->id, id);
    if (!owner) return send_error(res, 404, "Video not found");
    int64_t parent = b.value("parent_id", int64_t(0)), parent_author = 0;
    {
      Lock lk(app.db.mu);
      Stmt m(app.db,
             "SELECT v.comments_mode, EXISTS(SELECT 1 FROM follows WHERE follower_id = ?2 AND followee_id = v.user_id "
             "AND status = 'accepted') FROM videos v WHERE v.id = ?1");
      m.bi(1, id).bi(2, u->id);
      m.step();
      if (u->id != owner) {
        if (m.t(0) == "off") return send_error(res, 403, "Comments are turned off for this video");
        if (m.t(0) == "followers" && !m.i(1))
          return send_error(res, 403, "Only people who follow this creator can comment");
      }
      if (parent) {
        Stmt p(app.db, "SELECT COALESCE(parent_id, id), user_id FROM comments WHERE id = ?1 AND video_id = ?2");
        p.bi(1, parent).bi(2, id);
        if (!p.step()) return send_error(res, 404, "The comment you're replying to is gone");
        parent = p.i(0);  // replies to replies attach to the top comment
        parent_author = p.i(1);
      }
      Stmt ins(app.db, "INSERT INTO comments (video_id, user_id, body, parent_id, created_at) VALUES (?1, ?2, ?3, ?4, ?5)");
      ins.bi(1, id).bi(2, u->id).bt(3, body).bi(5, now_s());
      if (parent) ins.bi(4, parent);
      else ins.bnull(4);
      ins.run();
    }
    auto comment_id = app.db.last_id();
    notify(app, owner, u->id, "comment", id, body);
    if (parent_author && parent_author != owner) notify(app, parent_author, u->id, "reply", id, body);
    notify_mentions(app, u->id, body, id, {owner, parent_author});
    send_json(res, json{{"id", comment_id}}, 201);
  });

  svr.Post(R"(/api/comments/(\d+)/like)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    int64_t vid = 0, author = 0;
    std::string body;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT video_id, user_id, body FROM comments WHERE id = ?1");
      q.bi(1, id);
      if (!q.step()) return send_error(res, 404, "Comment not found");
      vid = q.i(0);
      author = q.i(1);
      body = q.t(2);
    }
    if (!visible_video_owner(app, u->id, vid) || blocked_between(app, u->id, author))
      return send_error(res, 404, "Comment not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM comment_likes WHERE user_id = ?1 AND comment_id = ?2").bi(1, u->id).bi(2, id).run();
    bool liked = app.db.changes() == 0;
    if (liked) {
      Stmt(app.db, "INSERT INTO comment_likes (user_id, comment_id, created_at) VALUES (?1, ?2, ?3)")
          .bi(1, u->id).bi(2, id).bi(3, now_s()).run();
      notify(app, author, u->id, "comment_like", vid, body);
    }
    Stmt c(app.db, "SELECT COUNT(*) FROM comment_likes WHERE comment_id = ?1");
    c.bi(1, id);
    c.step();
    send_json(res, json{{"liked", liked}, {"likes", c.i(0)}});
  });

  svr.Delete(R"(/api/comments/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT c.user_id, v.user_id FROM comments c JOIN videos v ON v.id = c.video_id WHERE c.id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "Comment not found");
    if (q.i(0) != u->id && q.i(1) != u->id && !u->admin()) return send_error(res, 403, "You can't delete this comment");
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
    if (!visible_video_owner(app, u->id, id)) return send_error(res, 404, "Video not found");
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
           "(SELECT COUNT(*) FROM follows WHERE followee_id = u.id AND status = 'accepted'), "
           "(SELECT COUNT(*) FROM follows WHERE follower_id = u.id AND status = 'accepted'), "
           "(SELECT COUNT(*) FROM likes l JOIN videos v ON v.id = l.video_id WHERE v.user_id = u.id), "
           "EXISTS(SELECT 1 FROM follows WHERE follower_id = ?2 AND followee_id = u.id AND status = 'accepted'), "
           "u.avatar, u.banner, u.website, u.location, u.accent, u.verified, u.private, "
           "EXISTS(SELECT 1 FROM follows WHERE follower_id = ?2 AND followee_id = u.id AND status = 'pending'), "
           "EXISTS(SELECT 1 FROM blocks WHERE blocker_id = ?2 AND blocked_id = u.id), "
           "EXISTS(SELECT 1 FROM blocks WHERE blocker_id = u.id AND blocked_id = ?2), "
           "EXISTS(SELECT 1 FROM mutes WHERE muter_id = ?2 AND muted_id = u.id), "
           "EXISTS(SELECT 1 FROM follows WHERE follower_id = u.id AND followee_id = ?2 AND status = 'accepted') "
           "FROM users u WHERE u.username = ?1 AND u.banned = 0");
    q.bt(1, std::string(req.matches[1])).bi(2, me);
    if (!q.step() || q.i(19)) return send_error(res, 404, "User not found");  // they blocked you
    int64_t uid = q.i(0);
    if (q.i(18))  // you blocked them: show just enough to unblock
      return send_json(res, json{{"username", q.t(1)}, {"display_name", q.t(2)}, {"avatar", media_url(q.t(10))},
                                 {"blocked", true}});
    bool is_me = uid == me, following = q.i(9) != 0, priv = q.i(16) != 0;
    bool locked = priv && !is_me && !following;
    json user{{"username", q.t(1)},  {"display_name", q.t(2)}, {"bio", q.t(3)},
              {"joined", q.i(4)},    {"admin", q.t(5) == "admin"}, {"owner", q.t(1) == app.cfg.owner},
              {"followers", q.i(6)}, {"following_count", q.i(7)}, {"likes", q.i(8)},
              {"following", following}, {"requested", q.i(17) != 0}, {"is_me", is_me},
              {"avatar", media_url(q.t(10))}, {"banner", media_url(q.t(11))}, {"website", q.t(12)},
              {"location", q.t(13)}, {"accent", q.t(14)}, {"verified", q.t(15)}, {"private", priv},
              {"locked", locked}, {"muted", q.i(20) != 0}, {"follows_you", q.i(21) != 0}};
    // Presence is shown to anyone who can see the channel (not to strangers of a private account).
    if (!locked) user["presence"] = presence_of(app, uid);
    if (is_me) {
      Stmt pm(app.db, "SELECT presence_mode FROM users WHERE id = ?1");
      pm.bi(1, uid);
      if (pm.step()) user["presence_mode"] = pm.t(0);
    }
    if (locked) {
      user["videos"] = json::array();
    } else {
      std::string sql = std::string(kVideoSelect) + "AND v.user_id = ?2 AND (" + kPublished +
                        " OR v.user_id = ?1) ORDER BY v.pinned DESC, v.id DESC LIMIT 200";
      Stmt v(app.db, sql.c_str());
      v.bi(1, me).bi(2, uid);
      user["videos"] = video_list(v, me);
    }
    send_json(res, user);
  });

  svr.Post(R"(/api/users/([A-Za-z0-9_.]{1,24})/follow)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT id, private FROM users WHERE username = ?1 AND banned = 0");
    q.bt(1, std::string(req.matches[1]));
    if (!q.step()) return send_error(res, 404, "User not found");
    int64_t target = q.i(0);
    bool priv = q.i(1) != 0;
    if (target == u->id) return send_error(res, 400, "You can't follow yourself");
    if (blocked_between(app, u->id, target)) return send_error(res, 403, "You can't follow this account");
    Stmt(app.db, "DELETE FROM follows WHERE follower_id = ?1 AND followee_id = ?2").bi(1, u->id).bi(2, target).run();
    if (app.db.changes()) {  // unfollow or cancel a request
      unnotify(app, target, u->id, "follow", 0);
      unnotify(app, target, u->id, "follow_request", 0);
      return send_json(res, json{{"following", false}, {"requested", false}});
    }
    Stmt(app.db, "INSERT INTO follows (follower_id, followee_id, status, created_at) VALUES (?1, ?2, ?3, ?4)")
        .bi(1, u->id).bi(2, target).bt(3, priv ? "pending" : "accepted").bi(4, now_s()).run();
    notify(app, target, u->id, priv ? "follow_request" : "follow", 0);
    send_json(res, json{{"following", !priv}, {"requested", priv}});
  });

  svr.Get("/api/me/liked", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    if (!me) return send_error(res, 401, "Please sign in first");
    std::string sql = std::string(kVideoSelect) + "AND " + kPublished +
                      " AND v.id IN (SELECT video_id FROM likes WHERE user_id = ?1) ORDER BY v.id DESC LIMIT 200";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, me);
    send_json(res, json{{"videos", video_list(q, me)}});
  });

  svr.Get("/api/me/saved", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    if (!me) return send_error(res, 401, "Please sign in first");
    std::string sql = std::string(kVideoSelect) + "AND " + kPublished +
                      " AND v.id IN (SELECT video_id FROM saves WHERE user_id = ?1) ORDER BY v.id DESC LIMIT 200";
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
               "SELECT username, display_name, avatar, verified, private FROM users u WHERE banned = 0 AND "
               "(username LIKE ?1 ESCAPE '\\' OR display_name LIKE ?1 ESCAPE '\\') "
               "AND NOT EXISTS(SELECT 1 FROM blocks b WHERE (b.blocker_id = ?2 AND b.blocked_id = u.id) "
               "OR (b.blocker_id = u.id AND b.blocked_id = ?2)) LIMIT 12");
    users.bt(1, pat).bi(2, me);
    json ua = json::array();
    while (users.step())
      ua.push_back({{"username", users.t(0)}, {"display_name", users.t(1)}, {"avatar", media_url(users.t(2))},
                    {"verified", users.t(3)}, {"private", users.i(4) != 0}});
    std::string sql = std::string(kVideoSelect) + "AND " + kPublished + " AND " + kNotMuted +
                      "AND (v.caption LIKE ?2 ESCAPE '\\' OR u.username LIKE ?2 ESCAPE '\\' "
                      "OR v.sound_name LIKE ?2 ESCAPE '\\') ORDER BY v.id DESC LIMIT 48";
    Stmt v(app.db, sql.c_str());
    v.bi(1, me).bt(2, pat);
    send_json(res, json{{"users", ua}, {"videos", video_list(v, me)}});
  });

  svr.Get("/api/trending", [&](const Request&, Response& res) {
    std::map<std::string, int> counts;
    {
      Lock lk(app.db.mu);
      std::string sql = std::string("SELECT v.caption FROM videos v JOIN users u ON u.id = v.user_id "
                                    "WHERE u.banned = 0 AND u.private = 0 AND ") +
                        kPublished + " ORDER BY v.id DESC LIMIT 500";
      Stmt q(app.db, sql.c_str());
      while (q.step()) {
        auto c = q.t(0);
        for (std::size_t i = 0; i < c.size(); i++) {
          if (c[i] != '#') continue;
          std::size_t j = i + 1;
          while (j < c.size() && (std::isalnum(static_cast<unsigned char>(c[j])) || c[j] == '_')) j++;
          if (j - i > 1 && j - i <= 40) counts[lower(c.substr(i + 1, j - i - 1))]++;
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
