// Privacy and safety controls (private accounts, follow requests, blocking, muting, word filter)
// and playlists.
#include "app.hpp"
#include "video_sql.hpp"

namespace axiom {

namespace {

int64_t user_id_by_name(App& app, const std::string& name) {
  Lock lk(app.db.mu);
  Stmt q(app.db, "SELECT id FROM users WHERE username = ?1 AND banned = 0");
  q.bt(1, name);
  return q.step() ? q.i(0) : 0;
}

json person(const Stmt& q, int col) {  // username, display_name, avatar, verified starting at `col`
  return json{{"username", q.t(col)}, {"display_name", q.t(col + 1)}, {"avatar", media_url(q.t(col + 2))},
              {"verified", q.t(col + 3)}};
}

// Can `me` see `owner`'s content (public, self, or accepted follower; no blocks)?
bool can_see_user(App& app, int64_t me, int64_t owner) {
  Lock lk(app.db.mu);
  std::string sql = std::string("SELECT 1 FROM users u WHERE u.id = ?2 AND u.banned = 0 AND ") + kCanSeeAuthor;
  Stmt q(app.db, sql.c_str());
  q.bi(1, me).bi(2, owner);
  return q.step();
}

}  // namespace

void register_social_routes(httplib::Server& svr, App& app) {
  // ---------- privacy settings ----------
  svr.Put("/api/me/privacy", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    bool priv = b.value("private", false);
    // Word filter: one word or phrase per line (commas also split), lower-case, max 50.
    std::string raw = str_field(b, "filter_words"), cleaned;
    int count = 0;
    std::string cur;
    auto flush = [&]() {
      auto w = lower(clean_text(cur, 30, false));
      cur.clear();
      if (w.empty() || count >= 50) return;
      if (cleaned.find("\n" + w + "\n") != std::string::npos || cleaned.rfind(w + "\n", 0) == 0) return;
      cleaned += w + "\n";
      count++;
    };
    for (char c : raw) {
      if (c == '\n' || c == ',') flush();
      else cur += c;
    }
    flush();
    if (!cleaned.empty()) cleaned.pop_back();
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET private = ?1, filter_words = ?2 WHERE id = ?3")
        .bi(1, priv ? 1 : 0).bt(2, cleaned).bi(3, u->id).run();
    int accepted = 0;
    if (!priv) {  // going public lets everyone who asked in
      Stmt(app.db, "UPDATE follows SET status = 'accepted' WHERE followee_id = ?1 AND status = 'pending'")
          .bi(1, u->id).run();
      accepted = app.db.changes();
      Stmt(app.db, "DELETE FROM notifications WHERE user_id = ?1 AND type = 'follow_request'").bi(1, u->id).run();
    }
    send_json(res, json{{"ok", true}, {"filter_words", cleaned}, {"accepted_requests", accepted}});
  });

  // ---------- follow requests ----------
  svr.Get("/api/me/requests", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT u.username, u.display_name, u.avatar, u.verified, f.created_at FROM follows f "
           "JOIN users u ON u.id = f.follower_id WHERE f.followee_id = ?1 AND f.status = 'pending' AND u.banned = 0 "
           "ORDER BY f.created_at DESC");
    q.bi(1, u->id);
    json arr = json::array();
    while (q.step()) {
      auto p = person(q, 0);
      p["requested_at"] = q.i(4);
      arr.push_back(p);
    }
    send_json(res, json{{"requests", arr}});
  });

  svr.Post(R"(/api/me/requests/([A-Za-z0-9_.]{1,24}))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    bool accept = b.value("accept", false);
    auto other = user_id_by_name(app, req.matches[1]);
    if (!other) return send_error(res, 404, "User not found");
    Lock lk(app.db.mu);
    if (accept) {
      Stmt(app.db, "UPDATE follows SET status = 'accepted' WHERE follower_id = ?1 AND followee_id = ?2 AND status = 'pending'")
          .bi(1, other).bi(2, u->id).run();
      if (!app.db.changes()) return send_error(res, 404, "No request from this person");
      notify(app, other, u->id, "follow_accept", 0);
      notify(app, u->id, other, "follow", 0);
    } else {
      Stmt(app.db, "DELETE FROM follows WHERE follower_id = ?1 AND followee_id = ?2 AND status = 'pending'")
          .bi(1, other).bi(2, u->id).run();
    }
    unnotify(app, u->id, other, "follow_request", 0);
    send_json(res, json{{"ok", true}});
  });

  // Remove someone from your followers.
  svr.Post(R"(/api/me/followers/([A-Za-z0-9_.]{1,24})/remove)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto other = user_id_by_name(app, req.matches[1]);
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM follows WHERE follower_id = ?1 AND followee_id = ?2").bi(1, other).bi(2, u->id).run();
    send_json(res, json{{"ok", true}});
  });

  // ---------- block & mute ----------
  svr.Post(R"(/api/users/([A-Za-z0-9_.]{1,24})/block)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto other = user_id_by_name(app, req.matches[1]);
    if (!other) return send_error(res, 404, "User not found");
    if (other == u->id) return send_error(res, 400, "You can't block yourself");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM blocks WHERE blocker_id = ?1 AND blocked_id = ?2").bi(1, u->id).bi(2, other).run();
    if (app.db.changes()) return send_json(res, json{{"blocked", false}});
    Stmt(app.db, "INSERT INTO blocks (blocker_id, blocked_id, created_at) VALUES (?1, ?2, ?3)")
        .bi(1, u->id).bi(2, other).bi(3, now_s()).run();
    // A block cuts every connection both ways.
    Stmt(app.db, "DELETE FROM follows WHERE (follower_id = ?1 AND followee_id = ?2) OR (follower_id = ?2 AND followee_id = ?1)")
        .bi(1, u->id).bi(2, other).run();
    Stmt(app.db, "DELETE FROM message_accepts WHERE (user_id = ?1 AND other_id = ?2) OR (user_id = ?2 AND other_id = ?1)")
        .bi(1, u->id).bi(2, other).run();
    Stmt(app.db, "DELETE FROM notifications WHERE (user_id = ?1 AND actor_id = ?2) OR (user_id = ?2 AND actor_id = ?1)")
        .bi(1, u->id).bi(2, other).run();
    send_json(res, json{{"blocked", true}});
  });

  svr.Post(R"(/api/users/([A-Za-z0-9_.]{1,24})/mute)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto other = user_id_by_name(app, req.matches[1]);
    if (!other) return send_error(res, 404, "User not found");
    if (other == u->id) return send_error(res, 400, "You can't mute yourself");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM mutes WHERE muter_id = ?1 AND muted_id = ?2").bi(1, u->id).bi(2, other).run();
    if (app.db.changes()) return send_json(res, json{{"muted", false}});
    Stmt(app.db, "INSERT INTO mutes (muter_id, muted_id, created_at) VALUES (?1, ?2, ?3)")
        .bi(1, u->id).bi(2, other).bi(3, now_s()).run();
    send_json(res, json{{"muted", true}});
  });

  svr.Get("/api/me/blocked", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    json out{{"blocked", json::array()}, {"muted", json::array()}};
    Stmt b(app.db,
           "SELECT u.username, u.display_name, u.avatar, u.verified FROM blocks x JOIN users u ON u.id = x.blocked_id "
           "WHERE x.blocker_id = ?1 ORDER BY x.created_at DESC");
    b.bi(1, u->id);
    while (b.step()) out["blocked"].push_back(person(b, 0));
    Stmt m(app.db,
           "SELECT u.username, u.display_name, u.avatar, u.verified FROM mutes x JOIN users u ON u.id = x.muted_id "
           "WHERE x.muter_id = ?1 ORDER BY x.created_at DESC");
    m.bi(1, u->id);
    while (m.step()) out["muted"].push_back(person(m, 0));
    send_json(res, out);
  });

  // ---------- playlists ----------
  svr.Get(R"(/api/users/([A-Za-z0-9_.]{1,24})/playlists)", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    auto owner = user_id_by_name(app, req.matches[1]);
    if (!owner || !can_see_user(app, me, owner)) return send_json(res, json{{"playlists", json::array()}});
    Lock lk(app.db.mu);
    std::string sql =
        std::string("SELECT p.id, p.title, (SELECT COUNT(*) FROM playlist_items i JOIN videos v ON v.id = i.video_id "
                    "WHERE i.playlist_id = p.id AND (") + kPublished + " OR v.user_id = ?1)), "
        "(SELECT v.poster FROM playlist_items i JOIN videos v ON v.id = i.video_id WHERE i.playlist_id = p.id AND (" +
        kPublished + " OR v.user_id = ?1) ORDER BY i.added_at DESC LIMIT 1) "
        "FROM playlists p WHERE p.user_id = ?2 ORDER BY p.created_at DESC";
    Stmt q(app.db, sql.c_str());
    q.bi(1, me).bi(2, owner);
    json arr = json::array();
    while (q.step())
      arr.push_back({{"id", q.i(0)}, {"title", q.t(1)}, {"count", q.i(2)}, {"cover", media_url(q.t(3))}});
    send_json(res, json{{"playlists", arr}});
  });

  svr.Get("/api/me/playlists", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    auto vid = to_id(req.get_param_value("video_id"));
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT p.id, p.title, (SELECT COUNT(*) FROM playlist_items WHERE playlist_id = p.id), "
           "EXISTS(SELECT 1 FROM playlist_items WHERE playlist_id = p.id AND video_id = ?2) "
           "FROM playlists p WHERE p.user_id = ?1 ORDER BY p.created_at DESC");
    q.bi(1, u->id).bi(2, vid);
    json arr = json::array();
    while (q.step()) arr.push_back({{"id", q.i(0)}, {"title", q.t(1)}, {"count", q.i(2)}, {"has", q.i(3) != 0}});
    send_json(res, json{{"playlists", arr}});
  });

  svr.Post("/api/playlists", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto title = clean_text(str_field(b, "title"), 60, false);
    if (title.empty()) return send_error(res, 400, "Give the playlist a name");
    Lock lk(app.db.mu);
    Stmt c(app.db, "SELECT COUNT(*) FROM playlists WHERE user_id = ?1");
    c.bi(1, u->id);
    c.step();
    if (c.i(0) >= 50) return send_error(res, 400, "You can have up to 50 playlists");
    Stmt(app.db, "INSERT INTO playlists (user_id, title, created_at) VALUES (?1, ?2, ?3)")
        .bi(1, u->id).bt(2, title).bi(3, now_s()).run();
    send_json(res, json{{"id", app.db.last_id()}}, 201);
  });

  svr.Get(R"(/api/playlists/(\d+))", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    auto id = to_id(req.matches[1]);
    int64_t owner = 0;
    json pl;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db,
             "SELECT p.title, p.user_id, u.username, u.display_name, u.avatar, u.verified FROM playlists p "
             "JOIN users u ON u.id = p.user_id WHERE p.id = ?1 AND u.banned = 0");
      q.bi(1, id);
      if (!q.step()) return send_error(res, 404, "Playlist not found");
      owner = q.i(1);
      pl = {{"id", id}, {"title", q.t(0)}, {"owner", person(q, 2)}, {"mine", owner == me}};
    }
    if (!can_see_user(app, me, owner)) return send_error(res, 404, "Playlist not found");
    std::string sql = kVideoSelect + "AND (" + kPublished +
                      " OR v.user_id = ?1) AND v.id IN (SELECT video_id FROM playlist_items WHERE playlist_id = ?2) "
                      "ORDER BY (SELECT added_at FROM playlist_items WHERE playlist_id = ?2 AND video_id = v.id) DESC";
    Lock lk(app.db.mu);
    Stmt v(app.db, sql.c_str());
    v.bi(1, me).bi(2, id);
    pl["videos"] = video_list(v, me);
    send_json(res, pl);
  });

  auto own_playlist = [&app](int64_t user, int64_t id) {
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT 1 FROM playlists WHERE id = ?1 AND user_id = ?2");
    q.bi(1, id).bi(2, user);
    return q.step();
  };

  svr.Put(R"(/api/playlists/(\d+))", [&, own_playlist](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    if (!own_playlist(u->id, id)) return send_error(res, 404, "Playlist not found");
    json b;
    if (!parse_body(req, res, b)) return;
    auto title = clean_text(str_field(b, "title"), 60, false);
    if (title.empty()) return send_error(res, 400, "Give the playlist a name");
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE playlists SET title = ?1 WHERE id = ?2").bt(1, title).bi(2, id).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Delete(R"(/api/playlists/(\d+))", [&, own_playlist](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    if (!own_playlist(u->id, id)) return send_error(res, 404, "Playlist not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM playlists WHERE id = ?1").bi(1, id).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Post(R"(/api/playlists/(\d+)/items)", [&, own_playlist](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    if (!own_playlist(u->id, id)) return send_error(res, 404, "Playlist not found");
    json b;
    if (!parse_body(req, res, b)) return;
    auto vid = b.value("video_id", int64_t(0));
    if (!visible_video_owner(app, u->id, vid)) return send_error(res, 404, "Video not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM playlist_items WHERE playlist_id = ?1 AND video_id = ?2").bi(1, id).bi(2, vid).run();
    if (app.db.changes()) return send_json(res, json{{"added", false}});
    Stmt c(app.db, "SELECT COUNT(*) FROM playlist_items WHERE playlist_id = ?1");
    c.bi(1, id);
    c.step();
    if (c.i(0) >= 500) return send_error(res, 400, "A playlist can hold up to 500 videos");
    Stmt(app.db, "INSERT INTO playlist_items (playlist_id, video_id, added_at) VALUES (?1, ?2, ?3)")
        .bi(1, id).bi(2, vid).bi(3, now_s()).run();
    send_json(res, json{{"added", true}});
  });
}

}  // namespace axiom
