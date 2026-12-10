// Direct messages. People you follow (or who you've written to, or whose request you accepted) land in
// your inbox; anyone else arrives as a message request, limited to 3 messages until you accept.
#include "app.hpp"
#include "video_sql.hpp"

namespace axiom {

namespace {

int64_t user_by_name(App& app, const std::string& n) {
  Lock lk(app.db.mu);
  Stmt q(app.db, "SELECT id FROM users WHERE username = ?1 AND banned = 0");
  q.bt(1, n);
  return q.step() ? q.i(0) : 0;
}

// Does `recipient` already accept messages from `sender`?
bool trusted(App& app, int64_t recipient, int64_t sender) {
  Lock lk(app.db.mu);
  Stmt q(app.db,
         "SELECT EXISTS(SELECT 1 FROM follows WHERE follower_id = ?1 AND followee_id = ?2 AND status = 'accepted') "
         "OR EXISTS(SELECT 1 FROM message_accepts WHERE user_id = ?1 AND other_id = ?2) "
         "OR EXISTS(SELECT 1 FROM messages WHERE sender_id = ?1 AND recipient_id = ?2)");
  q.bi(1, recipient).bi(2, sender);
  q.step();
  return q.i(0) != 0;
}

}  // namespace

int64_t unread_messages(App& app, int64_t user) {
  Lock lk(app.db.mu);
  Stmt q(app.db, "SELECT COUNT(*) FROM messages WHERE recipient_id = ?1 AND seen = 0");
  q.bi(1, user);
  q.step();
  return q.i(0);
}

void register_message_routes(httplib::Server& svr, App& app) {
  svr.Get("/api/messages", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "WITH pairs AS (SELECT CASE WHEN sender_id = ?1 THEN recipient_id ELSE sender_id END AS other, MAX(id) AS last "
           "FROM messages WHERE sender_id = ?1 OR recipient_id = ?1 GROUP BY other) "
           "SELECT u.username, u.display_name, u.avatar, u.verified, m.body, m.created_at, m.sender_id = ?1, "
           "(SELECT COUNT(*) FROM messages x WHERE x.sender_id = u.id AND x.recipient_id = ?1 AND x.seen = 0), "
           "EXISTS(SELECT 1 FROM follows WHERE follower_id = ?1 AND followee_id = u.id AND status = 'accepted') "
           "OR EXISTS(SELECT 1 FROM message_accepts WHERE user_id = ?1 AND other_id = u.id) "
           "OR EXISTS(SELECT 1 FROM messages WHERE sender_id = ?1 AND recipient_id = u.id), m.video_id "
           "FROM pairs p JOIN messages m ON m.id = p.last JOIN users u ON u.id = p.other "
           "WHERE u.banned = 0 AND NOT EXISTS(SELECT 1 FROM blocks b WHERE (b.blocker_id = ?1 AND b.blocked_id = u.id) "
           "OR (b.blocker_id = u.id AND b.blocked_id = ?1)) ORDER BY m.id DESC LIMIT 100");
    q.bi(1, u->id);
    json chats = json::array(), requests = json::array();
    while (q.step()) {
      json c{{"user", {{"username", q.t(0)}, {"display_name", q.t(1)}, {"avatar", media_url(q.t(2))}, {"verified", q.t(3)}}},
             {"last", q.is_null(9) || !q.t(4).empty() ? q.t(4) : "Shared a video"}, {"at", q.i(5)},
             {"from_me", q.i(6) != 0}, {"unread", q.i(7)}};
      (q.i(8) ? chats : requests).push_back(c);
    }
    send_json(res, json{{"chats", chats}, {"requests", requests}});
  });

  svr.Get(R"(/api/messages/([A-Za-z0-9_.]{1,24}))", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    auto other = user_by_name(app, req.matches[1]);
    if (!other || other == u->id || blocked_between(app, u->id, other)) return send_error(res, 404, "User not found");
    bool is_request = !trusted(app, u->id, other);
    Lock lk(app.db.mu);
    Stmt info(app.db, "SELECT username, display_name, avatar, verified FROM users WHERE id = ?1");
    info.bi(1, other);
    info.step();
    json who{{"username", info.t(0)}, {"display_name", info.t(1)}, {"avatar", media_url(info.t(2))}, {"verified", info.t(3)}};
    Stmt q(app.db,
           "SELECT m.id, m.sender_id = ?1, m.body, m.created_at, m.seen, v.id, v.poster, v.file FROM messages m "
           "LEFT JOIN videos v ON v.id = m.video_id "
           "WHERE (m.sender_id = ?1 AND m.recipient_id = ?2) OR (m.sender_id = ?2 AND m.recipient_id = ?1) "
           "ORDER BY m.id DESC LIMIT 200");
    q.bi(1, u->id).bi(2, other);
    json msgs = json::array();
    while (q.step()) {
      json m{{"id", q.i(0)}, {"mine", q.i(1) != 0}, {"body", q.t(2)}, {"at", q.i(3)}, {"seen", q.i(4) != 0}};
      if (!q.is_null(5)) m["video"] = {{"id", q.i(5)}, {"poster", media_url(q.t(6))}, {"url", "/media/" + q.t(7)}};
      msgs.insert(msgs.begin(), m);
    }
    if (!is_request)  // opening a request doesn't mark it read; accepting does
      Stmt(app.db, "UPDATE messages SET seen = 1 WHERE sender_id = ?1 AND recipient_id = ?2 AND seen = 0")
          .bi(1, other).bi(2, u->id).run();
    send_json(res, json{{"user", who}, {"messages", msgs}, {"is_request", is_request}});
  });

  svr.Post(R"(/api/messages/([A-Za-z0-9_.]{1,24}))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.limiter.hit("dm:" + std::to_string(u->id), 30, 60))
      return send_error(res, 429, "You're sending messages too fast. Wait a moment.");
    json b;
    if (!parse_body(req, res, b)) return;
    auto body = clean_text(str_field(b, "body"), 1000, true);
    int64_t vid = b.value("video_id", int64_t(0));
    if (body.empty() && !vid) return send_error(res, 400, "Write a message first");
    auto other = user_by_name(app, req.matches[1]);
    if (!other) return send_error(res, 404, "User not found");
    if (other == u->id) return send_error(res, 400, "You can't message yourself");
    if (blocked_between(app, u->id, other)) return send_error(res, 403, "You can't message this account");
    if (vid && !visible_video_owner(app, u->id, vid)) return send_error(res, 404, "Video not found");
    if (!trusted(app, other, u->id)) {
      Lock lk(app.db.mu);
      Stmt c(app.db, "SELECT COUNT(*) FROM messages WHERE sender_id = ?1 AND recipient_id = ?2");
      c.bi(1, u->id).bi(2, other);
      c.step();
      if (c.i(0) >= 3)
        return send_error(res, 403, "They haven't accepted your message request yet. You can send up to 3 messages until they do.");
    }
    Lock lk(app.db.mu);
    Stmt ins(app.db, "INSERT INTO messages (sender_id, recipient_id, body, video_id, created_at) VALUES (?1, ?2, ?3, ?4, ?5)");
    ins.bi(1, u->id).bi(2, other).bt(3, body).bi(5, now_s());
    if (vid) ins.bi(4, vid);
    else ins.bnull(4);
    ins.run();
    send_json(res, json{{"id", app.db.last_id()}}, 201);
  });

  svr.Post(R"(/api/messages/([A-Za-z0-9_.]{1,24})/accept)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto other = user_by_name(app, req.matches[1]);
    if (!other) return send_error(res, 404, "User not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "INSERT OR IGNORE INTO message_accepts (user_id, other_id) VALUES (?1, ?2)").bi(1, u->id).bi(2, other).run();
    send_json(res, json{{"ok", true}});
  });

  svr.Delete(R"(/api/messages/([A-Za-z0-9_.]{1,24}))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto other = user_by_name(app, req.matches[1]);
    Lock lk(app.db.mu);
    // Deleting a request removes their messages to you; your own copies of a chat stay with the other person.
    Stmt(app.db, "DELETE FROM messages WHERE sender_id = ?1 AND recipient_id = ?2").bi(1, other).bi(2, u->id).run();
    Stmt(app.db, "DELETE FROM message_accepts WHERE user_id = ?1 AND other_id = ?2").bi(1, u->id).bi(2, other).run();
    send_json(res, json{{"ok", true}});
  });
}

}  // namespace axiom
