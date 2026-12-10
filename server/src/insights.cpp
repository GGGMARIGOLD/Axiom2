// Creator analytics, site-wide admin analytics, and the announcement banner.
#include "app.hpp"
#include "video_sql.hpp"

namespace axiom {

namespace {

// Fills a {day -> count} query into a dense array covering the last `days` days (oldest first).
json series(Stmt& q, int64_t first_day, int days) {
  std::vector<int64_t> v(days, 0);
  while (q.step()) {
    int64_t d = q.i(0) - first_day;
    if (d >= 0 && d < days) v[d] += q.i(1);
  }
  json arr = json::array();
  for (int i = 0; i < days; i++) arr.push_back({{"day", (first_day + i) * 86400}, {"n", v[i]}});
  return arr;
}

int clamp_days(const Request& req) {
  auto d = to_id(req.get_param_value("days"));
  return d == 7 || d == 90 ? static_cast<int>(d) : 30;
}

}  // namespace

void register_insight_routes(httplib::Server& svr, App& app) {
  // ---------- creator analytics ----------
  svr.Get("/api/me/analytics", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    int days = clamp_days(req);
    int64_t today = now_s() / 86400, first = today - days + 1, since = first * 86400;
    Lock lk(app.db.mu);
    json out{{"days", days}};
    Stmt t(app.db,
           "SELECT (SELECT COALESCE(SUM(views), 0) FROM videos WHERE user_id = ?1), "
           "(SELECT COUNT(*) FROM likes l JOIN videos v ON v.id = l.video_id WHERE v.user_id = ?1), "
           "(SELECT COUNT(*) FROM comments c JOIN videos v ON v.id = c.video_id WHERE v.user_id = ?1), "
           "(SELECT COUNT(*) FROM follows WHERE followee_id = ?1 AND status = 'accepted'), "
           "(SELECT COUNT(*) FROM videos WHERE user_id = ?1), "
           "(SELECT COALESCE(SUM(watch_seconds), 0) FROM videos WHERE user_id = ?1), "
           "(SELECT COALESCE(SUM(vd.views), 0) FROM view_days vd JOIN videos v ON v.id = vd.video_id "
           " WHERE v.user_id = ?1 AND vd.day >= ?2), "
           "(SELECT COUNT(*) FROM follows WHERE followee_id = ?1 AND status = 'accepted' AND created_at >= ?3), "
           "(SELECT COUNT(*) FROM likes l JOIN videos v ON v.id = l.video_id WHERE v.user_id = ?1 AND l.created_at >= ?3)");
    t.bi(1, u->id).bi(2, first).bi(3, since);
    t.step();
    out["totals"] = {{"views", t.i(0)}, {"likes", t.i(1)}, {"comments", t.i(2)}, {"followers", t.i(3)},
                     {"videos", t.i(4)}, {"watch_hours", std::stod(t.t(5).empty() ? "0" : t.t(5)) / 3600.0},
                     {"views_period", t.i(6)}, {"followers_period", t.i(7)}, {"likes_period", t.i(8)}};
    Stmt v(app.db,
           "SELECT vd.day, SUM(vd.views) FROM view_days vd JOIN videos v ON v.id = vd.video_id "
           "WHERE v.user_id = ?1 AND vd.day >= ?2 GROUP BY vd.day");
    v.bi(1, u->id).bi(2, first);
    out["views"] = series(v, first, days);
    Stmt f(app.db,
           "SELECT created_at / 86400, COUNT(*) FROM follows WHERE followee_id = ?1 AND status = 'accepted' "
           "AND created_at >= ?2 GROUP BY created_at / 86400");
    f.bi(1, u->id).bi(2, since);
    out["followers"] = series(f, first, days);
    Stmt l(app.db,
           "SELECT l.created_at / 86400, COUNT(*) FROM likes l JOIN videos v ON v.id = l.video_id "
           "WHERE v.user_id = ?1 AND l.created_at >= ?2 GROUP BY l.created_at / 86400");
    l.bi(1, u->id).bi(2, since);
    out["likes"] = series(l, first, days);
    Stmt top(app.db,
             "SELECT v.id, v.caption, v.poster, v.views, v.created_at, v.status, v.duration, v.watch_seconds, v.completions, "
             "(SELECT COUNT(*) FROM likes WHERE video_id = v.id), (SELECT COUNT(*) FROM comments WHERE video_id = v.id), "
             "(SELECT COUNT(*) FROM saves WHERE video_id = v.id), v.publish_at "
             "FROM videos v WHERE v.user_id = ?1 ORDER BY v.views DESC, v.id DESC LIMIT 100");
    top.bi(1, u->id);
    json vids = json::array();
    while (top.step()) {
      double views = static_cast<double>(top.i(3)), dur = std::stod(top.t(6).empty() ? "0" : top.t(6));
      double watch = std::stod(top.t(7).empty() ? "0" : top.t(7));
      vids.push_back({{"id", top.i(0)}, {"caption", top.t(1)}, {"poster", media_url(top.t(2))}, {"views", top.i(3)},
                      {"created_at", top.i(4)}, {"status", top.t(5)}, {"duration", dur},
                      {"avg_watch", views > 0 ? watch / views : 0.0},
                      {"completion", views > 0 ? std::min(1.0, top.i(8) / views) : 0.0},
                      {"likes", top.i(9)}, {"comments", top.i(10)}, {"saves", top.i(11)}, {"publish_at", top.i(12)}});
    }
    out["videos"] = vids;
    send_json(res, out);
  });

  // ---------- admin analytics ----------
  svr.Get("/api/admin/analytics", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_error(res, 401, "Please sign in first");
    if (!u->admin()) return send_error(res, 403, "Admins only");
    int days = clamp_days(req);
    int64_t first = now_s() / 86400 - days + 1, since = first * 86400;
    Lock lk(app.db.mu);
    json out{{"days", days}};
    Stmt s(app.db, "SELECT created_at / 86400, COUNT(*) FROM users WHERE created_at >= ?1 GROUP BY created_at / 86400");
    s.bi(1, since);
    out["signups"] = series(s, first, days);
    Stmt up(app.db,
            "SELECT created_at / 86400, COUNT(*) FROM videos WHERE created_at >= ?1 AND status <> 'draft' "
            "GROUP BY created_at / 86400");
    up.bi(1, since);
    out["uploads"] = series(up, first, days);
    Stmt v(app.db, "SELECT day, SUM(views) FROM view_days WHERE day >= ?1 GROUP BY day");
    v.bi(1, first);
    out["views"] = series(v, first, days);
    Stmt si(app.db,
            "SELECT created_at / 86400, COUNT(DISTINCT user_id) FROM sessions WHERE created_at >= ?1 GROUP BY created_at / 86400");
    si.bi(1, since);
    out["signins"] = series(si, first, days);
    Stmt top(app.db,
             "SELECT u.username, u.display_name, u.avatar, u.verified, "
             "(SELECT COUNT(*) FROM follows WHERE followee_id = u.id AND status = 'accepted') AS f, "
             "(SELECT COALESCE(SUM(views), 0) FROM videos WHERE user_id = u.id) "
             "FROM users u WHERE u.banned = 0 ORDER BY f DESC LIMIT 10");
    json creators = json::array();
    while (top.step())
      creators.push_back({{"username", top.t(0)}, {"display_name", top.t(1)}, {"avatar", media_url(top.t(2))},
                          {"verified", top.t(3)}, {"followers", top.i(4)}, {"views", top.i(5)}});
    out["top_creators"] = creators;
    send_json(res, out);
  });

  // ---------- announcement banner ----------
  svr.Get("/api/announcement", [&](const Request&, Response& res) {
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT value FROM settings WHERE key = 'announcement'");
    json a = q.step() ? json::parse(q.t(0), nullptr, false) : json(nullptr);
    if (a.is_discarded()) a = nullptr;
    send_json(res, json{{"announcement", a}});
  });

  svr.Put("/api/admin/announcement", [&](const Request& req, Response& res) {
    auto admin = require_admin(app, req, res);
    if (!admin) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto text = clean_text(str_field(b, "text"), 280, false);
    auto level = str_field(b, "level");
    if (level != "info" && level != "success" && level != "warning") level = "info";
    auto link = clean_text(str_field(b, "link"), 200, false);
    if (!link.empty() && link.rfind("https://", 0) != 0 && link.rfind("#/", 0) != 0)
      return send_error(res, 400, "Links must start with https:// or point to a page on Axiom (#/...)");
    Lock lk(app.db.mu);
    if (text.empty()) {
      Stmt(app.db, "DELETE FROM settings WHERE key = 'announcement'").run();
      audit(app, admin->id, "clear_announcement", "site");
    } else {
      json a{{"id", now_s()}, {"text", text}, {"level", level}, {"link", link}};
      Stmt(app.db, "INSERT INTO settings (key, value) VALUES ('announcement', ?1) "
                   "ON CONFLICT (key) DO UPDATE SET value = excluded.value")
          .bt(1, a.dump()).run();
      audit(app, admin->id, "set_announcement", text.substr(0, 60));
    }
    send_json(res, json{{"ok", true}});
  });
}

}  // namespace axiom
