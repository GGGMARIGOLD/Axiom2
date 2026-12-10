// Admin panel API. Every route checks the admin role on the server;
// every change is written to the audit log.
#include "app.hpp"

namespace axiom {

namespace {

std::optional<User> admin_read(App& app, const Request& req, Response& res) {
  auto u = current_user(app, req);
  if (!u) {
    send_error(res, 401, "Please sign in first");
    return std::nullopt;
  }
  if (!u->admin()) {
    send_error(res, 403, "Admins only");
    return std::nullopt;
  }
  return u;
}

int64_t to_id(const std::string& s) {
  try {
    return std::stoll(s);
  } catch (...) {
    return 0;
  }
}

int64_t count(App& app, const char* sql, int64_t arg = -1) {
  Stmt q(app.db, sql);
  if (arg >= 0) q.bi(1, arg);
  q.step();
  return q.i(0);
}

}  // namespace

void register_admin_routes(httplib::Server& svr, App& app) {
  svr.Get("/api/admin/stats", [&](const Request& req, Response& res) {
    if (!admin_read(app, req, res)) return;
    Lock lk(app.db.mu);
    int64_t week = now_s() - 7 * 86400;
    send_json(res, json{
        {"users", count(app, "SELECT COUNT(*) FROM users")},
        {"new_users_7d", count(app, "SELECT COUNT(*) FROM users WHERE created_at > ?1", week)},
        {"banned", count(app, "SELECT COUNT(*) FROM users WHERE banned = 1")},
        {"videos", count(app, "SELECT COUNT(*) FROM videos")},
        {"new_videos_7d", count(app, "SELECT COUNT(*) FROM videos WHERE created_at > ?1", week)},
        {"views", count(app, "SELECT COALESCE(SUM(views), 0) FROM videos")},
        {"likes", count(app, "SELECT COUNT(*) FROM likes")},
        {"comments", count(app, "SELECT COUNT(*) FROM comments")},
        {"open_reports", count(app, "SELECT COUNT(*) FROM reports WHERE status = 'open'")},
        {"open_verifications", count(app, "SELECT COUNT(*) FROM verification_requests WHERE status = 'open'")},
        {"verified", count(app, "SELECT COUNT(*) FROM users WHERE verified <> ''")},
        {"active_sessions", count(app, "SELECT COUNT(*) FROM sessions WHERE expires_at > ?1", now_s())},
    });
  });

  svr.Get("/api/admin/users", [&](const Request& req, Response& res) {
    if (!admin_read(app, req, res)) return;
    auto term = clean_text(req.get_param_value("q"), 60, false);
    std::string pat = "%";
    for (char c : term) {
      if (c == '%' || c == '_' || c == '\\') pat += '\\';
      pat += c;
    }
    pat += "%";
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT u.id, u.username, u.email, u.display_name, u.role, u.banned, u.created_at, "
           "(SELECT COUNT(*) FROM videos WHERE user_id = u.id), "
           "(SELECT MAX(created_at) FROM sessions WHERE user_id = u.id), u.verified, u.avatar "
           "FROM users u WHERE u.username LIKE ?1 ESCAPE '\\' OR u.email LIKE ?1 ESCAPE '\\' "
           "ORDER BY u.id DESC LIMIT 200");
    q.bt(1, pat);
    json arr = json::array();
    while (q.step())
      arr.push_back({{"id", q.i(0)},       {"username", q.t(1)}, {"email", q.t(2)}, {"owner", q.t(1) == app.cfg.owner},
                     {"display_name", q.t(3)}, {"role", q.t(4)}, {"banned", q.i(5) != 0},
                     {"created_at", q.i(6)}, {"videos", q.i(7)},
                     {"last_login", q.is_null(8) ? json(nullptr) : json(q.i(8))},
                     {"verified", q.t(9)}, {"avatar", media_url(q.t(10))}});
    send_json(res, json{{"users", arr}});
  });

  svr.Post(R"(/api/admin/users/(\d+)/ban)", [&](const Request& req, Response& res) {
    auto admin = require_admin(app, req, res);
    if (!admin) return;
    json b;
    if (!parse_body(req, res, b)) return;
    bool banned = b.value("banned", false);
    auto id = to_id(req.matches[1]);
    if (id == admin->id) return send_error(res, 400, "You can't suspend yourself");
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT username FROM users WHERE id = ?1");
      q.bi(1, id);
      if (!q.step()) return send_error(res, 404, "User not found");
      if (q.t(0) == app.cfg.owner) return send_error(res, 403, "The site owner can't be suspended");
      Stmt(app.db, "UPDATE users SET banned = ?1 WHERE id = ?2").bi(1, banned ? 1 : 0).bi(2, id).run();
      if (banned) Stmt(app.db, "DELETE FROM sessions WHERE user_id = ?1").bi(1, id).run();  // sign them out now
      audit(app, admin->id, banned ? "suspend_user" : "restore_user", "@" + q.t(0));
    }
    send_json(res, json{{"ok", true}});
  });

  svr.Post(R"(/api/admin/users/(\d+)/role)", [&](const Request& req, Response& res) {
    auto admin = require_admin(app, req, res);
    if (!admin) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto role = str_field(b, "role");
    if (role != "user" && role != "admin") return send_error(res, 400, "Role must be user or admin");
    auto id = to_id(req.matches[1]);
    if (id == admin->id) return send_error(res, 400, "You can't change your own role");
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT username FROM users WHERE id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "User not found");
    if (q.t(0) == app.cfg.owner) return send_error(res, 403, "The site owner is always an admin");
    Stmt(app.db, "UPDATE users SET role = ?1 WHERE id = ?2").bt(1, role).bi(2, id).run();
    audit(app, admin->id, "set_role_" + role, "@" + q.t(0));
    send_json(res, json{{"ok", true}});
  });

  svr.Post(R"(/api/admin/users/(\d+)/verified)", [&](const Request& req, Response& res) {
    auto admin = require_admin(app, req, res);
    if (!admin) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto v = str_field(b, "verified");
    if (v != "" && v != "personal" && v != "business") return send_error(res, 400, "Unknown checkmark type");
    auto id = to_id(req.matches[1]);
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT username FROM users WHERE id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "User not found");
    Stmt(app.db, "UPDATE users SET verified = ?1 WHERE id = ?2").bt(1, v).bi(2, id).run();
    Stmt(app.db, "UPDATE verification_requests SET status = 'approved' WHERE user_id = ?1 AND status = 'open' AND kind = ?2")
        .bi(1, id).bt(2, v).run();
    audit(app, admin->id, v.empty() ? "unverify" : "verify_" + v, "@" + q.t(0));
    send_json(res, json{{"ok", true}});
  });

  svr.Get("/api/admin/verifications", [&](const Request& req, Response& res) {
    if (!admin_read(app, req, res)) return;
    auto status = req.get_param_value("status");
    if (status != "approved" && status != "denied") status = "open";
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT r.id, r.kind, r.note, r.status, r.created_at, u.id, u.username, u.display_name, u.email, "
           "u.verified, u.avatar, u.created_at, (SELECT COUNT(*) FROM follows WHERE followee_id = u.id), "
           "(SELECT COUNT(*) FROM videos WHERE user_id = u.id) "
           "FROM verification_requests r JOIN users u ON u.id = r.user_id WHERE r.status = ?1 "
           "ORDER BY r.created_at DESC LIMIT 200");
    q.bt(1, status);
    json arr = json::array();
    while (q.step())
      arr.push_back({{"id", q.i(0)}, {"kind", q.t(1)}, {"note", q.t(2)}, {"status", q.t(3)}, {"created_at", q.i(4)},
                     {"user", {{"id", q.i(5)}, {"username", q.t(6)}, {"display_name", q.t(7)}, {"email", q.t(8)},
                               {"verified", q.t(9)}, {"avatar", media_url(q.t(10))}, {"joined", q.i(11)},
                               {"followers", q.i(12)}, {"videos", q.i(13)}}}});
    send_json(res, json{{"requests", arr}});
  });

  svr.Post(R"(/api/admin/verifications/(\d+))", [&](const Request& req, Response& res) {
    auto admin = require_admin(app, req, res);
    if (!admin) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto decision = str_field(b, "decision");
    if (decision != "approve" && decision != "deny") return send_error(res, 400, "Approve or deny");
    auto id = to_id(req.matches[1]);
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT r.user_id, r.kind, u.username FROM verification_requests r JOIN users u ON u.id = r.user_id "
           "WHERE r.id = ?1");
    q.bi(1, id);
    if (!q.step()) return send_error(res, 404, "Request not found");
    Stmt(app.db, "UPDATE verification_requests SET status = ?1 WHERE id = ?2")
        .bt(1, decision == "approve" ? "approved" : "denied").bi(2, id).run();
    if (decision == "approve")
      Stmt(app.db, "UPDATE users SET verified = ?1 WHERE id = ?2").bt(1, q.t(1)).bi(2, q.i(0)).run();
    audit(app, admin->id, decision == "approve" ? "verify_" + q.t(1) : "deny_verification", "@" + q.t(2));
    send_json(res, json{{"ok", true}});
  });

  svr.Get("/api/admin/reports", [&](const Request& req, Response& res) {
    if (!admin_read(app, req, res)) return;
    auto status = req.get_param_value("status");
    if (status != "dismissed" && status != "actioned") status = "open";
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT r.id, r.reason, r.status, r.created_at, v.id, v.file, v.caption, "
           "owner.username, rep.username, "
           "(SELECT COUNT(*) FROM reports r2 WHERE r2.video_id = v.id AND r2.status = 'open') "
           "FROM reports r JOIN videos v ON v.id = r.video_id "
           "JOIN users owner ON owner.id = v.user_id JOIN users rep ON rep.id = r.reporter_id "
           "WHERE r.status = ?1 ORDER BY r.id DESC LIMIT 200");
    q.bt(1, status);
    json arr = json::array();
    while (q.step())
      arr.push_back({{"id", q.i(0)}, {"reason", q.t(1)}, {"status", q.t(2)}, {"created_at", q.i(3)},
                     {"video", {{"id", q.i(4)}, {"url", "/media/" + q.t(5)}, {"caption", q.t(6)},
                                {"author", q.t(7)}}},
                     {"reporter", q.t(8)}, {"open_on_video", q.i(9)}});
    send_json(res, json{{"reports", arr}});
  });

  svr.Post(R"(/api/admin/reports/(\d+))", [&](const Request& req, Response& res) {
    auto admin = require_admin(app, req, res);
    if (!admin) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto status = str_field(b, "status");
    if (status != "dismissed" && status != "actioned" && status != "open")
      return send_error(res, 400, "Unknown status");
    auto id = to_id(req.matches[1]);
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE reports SET status = ?1 WHERE id = ?2").bt(1, status).bi(2, id).run();
    if (app.db.changes() == 0) return send_error(res, 404, "Report not found");
    audit(app, admin->id, "report_" + status, "report " + std::to_string(id));
    send_json(res, json{{"ok", true}});
  });

  svr.Get("/api/admin/videos", [&](const Request& req, Response& res) {
    if (!admin_read(app, req, res)) return;
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT v.id, v.file, v.caption, v.views, v.created_at, u.username, "
           "(SELECT COUNT(*) FROM likes WHERE video_id = v.id), "
           "(SELECT COUNT(*) FROM reports WHERE video_id = v.id AND status = 'open') "
           "FROM videos v JOIN users u ON u.id = v.user_id ORDER BY v.id DESC LIMIT 200");
    json arr = json::array();
    while (q.step())
      arr.push_back({{"id", q.i(0)}, {"url", "/media/" + q.t(1)}, {"caption", q.t(2)}, {"views", q.i(3)},
                     {"created_at", q.i(4)}, {"author", q.t(5)}, {"likes", q.i(6)}, {"reports", q.i(7)}});
    send_json(res, json{{"videos", arr}});
  });

  svr.Get("/api/admin/audit", [&](const Request& req, Response& res) {
    if (!admin_read(app, req, res)) return;
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT a.id, COALESCE(u.username, '(deleted)'), a.action, a.target, a.created_at "
           "FROM audit_log a LEFT JOIN users u ON u.id = a.admin_id ORDER BY a.id DESC LIMIT 300");
    json arr = json::array();
    while (q.step())
      arr.push_back({{"id", q.i(0)}, {"admin", q.t(1)}, {"action", q.t(2)}, {"target", q.t(3)},
                     {"created_at", q.i(4)}});
    send_json(res, json{{"entries", arr}});
  });
}

}  // namespace axiom
