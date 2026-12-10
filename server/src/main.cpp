// Axiom server entry point.
//   axiom-server [--port N] [--host H] [--data DIR] [--web DIR] [--secure-cookies] [--trust-proxy]
//   axiom-server --make-admin USERNAME     (promote an existing account, then exit)
//   axiom-server --owner USERNAME          (the permanent admin; default "marigold")
// Every option can also come from the environment: AXIOM_PORT, AXIOM_HOST, AXIOM_DATA_DIR,
// AXIOM_WEB_DIR, AXIOM_SECURE_COOKIES=1, AXIOM_TRUST_PROXY=1, AXIOM_MAX_UPLOAD_MB, AXIOM_OWNER.
#include <curl/curl.h>

#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>

#include "app.hpp"
#include "crypto.hpp"
#include "media.hpp"
#include "schema_sql.hpp"

namespace fs = std::filesystem;
using namespace axiom;

namespace {

httplib::Server* g_server = nullptr;

void on_signal(int) {
  if (g_server) g_server->stop();
}

std::string env(const char* name, const std::string& fallback) {
  const char* v = std::getenv(name);
  return (v && *v) ? v : fallback;
}

bool env_flag(const char* name) {
  auto v = env(name, "");
  return v == "1" || v == "true" || v == "yes";
}

// Adds columns that newer versions introduced, so existing databases keep working.
void ensure_column(Db& db, const char* table, const char* column, const char* decl) {
  Stmt q(db, (std::string("SELECT 1 FROM pragma_table_info('") + table + "') WHERE name = ?1").c_str());
  q.bt(1, column);
  if (!q.step()) db.exec(std::string("ALTER TABLE ") + table + " ADD COLUMN " + column + " " + decl);
}

void migrate(Db& db) {
  ensure_column(db, "users", "avatar", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "users", "banner", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "users", "website", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "users", "location", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "users", "accent", "TEXT NOT NULL DEFAULT 'blue'");
  ensure_column(db, "users", "verified",
                "TEXT NOT NULL DEFAULT '' CHECK (verified IN ('', 'personal', 'business'))");
  ensure_column(db, "videos", "poster", "TEXT NOT NULL DEFAULT ''");
  // v2: privacy, safety, creator tools
  ensure_column(db, "users", "private", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "users", "filter_words", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "users", "email_verified", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "users", "totp_secret", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "users", "totp_enabled", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "users", "totp_last", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "follows", "status", "TEXT NOT NULL DEFAULT 'accepted' CHECK (status IN ('pending', 'accepted'))");
  ensure_column(db, "comments", "parent_id", "INTEGER REFERENCES comments(id) ON DELETE CASCADE");
  ensure_column(db, "videos", "status",
                "TEXT NOT NULL DEFAULT 'published' CHECK (status IN ('draft', 'scheduled', 'published'))");
  ensure_column(db, "videos", "publish_at", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "videos", "comments_mode",
                "TEXT NOT NULL DEFAULT 'everyone' CHECK (comments_mode IN ('everyone', 'followers', 'off'))");
  ensure_column(db, "videos", "pinned", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "videos", "overlays", "TEXT NOT NULL DEFAULT '[]'");
  ensure_column(db, "videos", "sound_id", "INTEGER");
  ensure_column(db, "videos", "sound_name", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "videos", "duet_of", "INTEGER");
  ensure_column(db, "videos", "duration", "REAL NOT NULL DEFAULT 0");
  ensure_column(db, "videos", "watch_seconds", "REAL NOT NULL DEFAULT 0");
  ensure_column(db, "videos", "completions", "INTEGER NOT NULL DEFAULT 0");
  db.exec("CREATE INDEX IF NOT EXISTS idx_comments_parent ON comments(parent_id)");
  // v3: long videos vs shorts, background processing, history
  ensure_column(db, "videos", "title", "TEXT NOT NULL DEFAULT ''");
  ensure_column(db, "videos", "kind", "TEXT NOT NULL DEFAULT 'short' CHECK (kind IN ('short', 'video'))");
  ensure_column(db, "videos", "processing", "INTEGER NOT NULL DEFAULT 0");  // 0 ready, 1 processing, 2 failed
  ensure_column(db, "users", "history_paused", "INTEGER NOT NULL DEFAULT 0");
  // Presence: last heartbeat, whether the tab reported idle, and the status the person picked.
  ensure_column(db, "users", "presence_at", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "users", "presence_idle", "INTEGER NOT NULL DEFAULT 0");
  ensure_column(db, "users", "presence_mode", "TEXT NOT NULL DEFAULT 'auto'");
  db.exec("UPDATE videos SET kind = 'video' WHERE duration >= 180 AND kind = 'short'");
  db.exec("CREATE INDEX IF NOT EXISTS idx_videos_kind ON videos(kind, id)");

  // Older databases limited notification types with a CHECK; rebuild the table without it.
  std::string notif_sql;
  {
    Stmt n(db, "SELECT sql FROM sqlite_master WHERE type = 'table' AND name = 'notifications'");
    if (n.step()) notif_sql = n.t(0);
  }  // statement closed before the table is rebuilt
  if (notif_sql.find("CHECK (type IN") != std::string::npos) {
    db.exec(
        "BEGIN; ALTER TABLE notifications RENAME TO notifications_old;"
        "CREATE TABLE notifications (id INTEGER PRIMARY KEY, user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE "
        "CASCADE, actor_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE, type TEXT NOT NULL, video_id "
        "INTEGER REFERENCES videos(id) ON DELETE CASCADE, text TEXT NOT NULL DEFAULT '', seen INTEGER NOT NULL "
        "DEFAULT 0, created_at INTEGER NOT NULL);"
        "INSERT INTO notifications SELECT id, user_id, actor_id, type, video_id, text, seen, created_at FROM "
        "notifications_old; DROP TABLE notifications_old;"
        "CREATE INDEX IF NOT EXISTS idx_notifications_user ON notifications(user_id, id); COMMIT;");
  }
}

void usage() {
  std::cout << "Usage: axiom-server [--port N] [--host H] [--data DIR] [--web DIR]\n"
               "                    [--secure-cookies] [--trust-proxy] [--max-upload-mb N] [--owner USERNAME]\n"
               "       axiom-server --make-admin USERNAME [--data DIR]\n";
}

}  // namespace

int main(int argc, char** argv) {
  Config cfg;
  cfg.host = env("AXIOM_HOST", cfg.host);
  cfg.port = std::stoi(env("AXIOM_PORT", std::to_string(cfg.port)));
  cfg.data_dir = env("AXIOM_DATA_DIR", cfg.data_dir);
  cfg.web_dir = env("AXIOM_WEB_DIR", cfg.web_dir);
  cfg.secure_cookies = env_flag("AXIOM_SECURE_COOKIES");
  cfg.trust_proxy = env_flag("AXIOM_TRUST_PROXY");
  cfg.max_upload_mb = std::stoul(env("AXIOM_MAX_UPLOAD_MB", std::to_string(cfg.max_upload_mb)));
  cfg.owner = env("AXIOM_OWNER", cfg.owner);
  cfg.public_url = env("AXIOM_PUBLIC_URL", "");
  cfg.smtp_url = env("AXIOM_SMTP_URL", "");
  cfg.smtp_user = env("AXIOM_SMTP_USER", "");
  cfg.smtp_pass = env("AXIOM_SMTP_PASS", "");
  cfg.mail_from = env("AXIOM_MAIL_FROM", "");
  while (!cfg.public_url.empty() && cfg.public_url.back() == '/') cfg.public_url.pop_back();
  std::string make_admin;

  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) { usage(); std::exit(2); }
      return argv[++i];
    };
    if (a == "--port") cfg.port = std::stoi(next());
    else if (a == "--host") cfg.host = next();
    else if (a == "--data") cfg.data_dir = next();
    else if (a == "--web") cfg.web_dir = next();
    else if (a == "--max-upload-mb") cfg.max_upload_mb = std::stoul(next());
    else if (a == "--secure-cookies") cfg.secure_cookies = true;
    else if (a == "--trust-proxy") cfg.trust_proxy = true;
    else if (a == "--make-admin") make_admin = next();
    else if (a == "--owner") cfg.owner = next();
    else if (a == "-h" || a == "--help") { usage(); return 0; }
    else { std::cerr << "Unknown option: " << a << "\n"; usage(); return 2; }
  }

  curl_global_init(CURL_GLOBAL_DEFAULT);
  fs::create_directories(cfg.media_dir());
  fs::create_directories(cfg.tmp_dir());
  App app(cfg, cfg.data_dir + "/axiom.db");
  app.db.exec(kSchemaSql);
  migrate(app.db);

  if (!make_admin.empty()) {
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET role = 'admin' WHERE username = ?1").bt(1, make_admin).run();
    if (app.db.changes() == 0) {
      std::cerr << "No user named '" << make_admin << "'. Sign up on the website first.\n";
      return 1;
    }
    std::cout << "@" << make_admin << " is now an admin.\n";
    return 0;
  }

  std::transform(cfg.owner.begin(), cfg.owner.end(), cfg.owner.begin(), ::tolower);
  if (!valid_username(cfg.owner)) {
    std::cerr << "Owner username '" << cfg.owner << "' isn't a valid username.\n";
    return 1;
  }
  {
    // The owner is always an admin and never suspended, whatever happened while the server was off.
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET role = 'admin', banned = 0 WHERE username = ?1").bt(1, cfg.owner).run();
    Stmt q(app.db, "SELECT 1 FROM users WHERE username = ?1");
    q.bt(1, cfg.owner);
    if (q.step()) {
      std::cout << "Site owner: @" << cfg.owner << " (permanent admin)" << std::endl;
    } else {
      app.owner_code = crypto::random_token(12);
      std::cout << "\n  The owner username @" << cfg.owner << " is reserved and not registered yet.\n"
                << "  To claim it, sign up as \"" << cfg.owner << "\" and enter this setup code:\n\n"
                << "      " << app.owner_code << "\n\n"
                << "  (A new code is printed each time the server starts until the account exists.)\n"
                << std::endl;
    }
  }

  std::cout << (cfg.smtp_url.empty() ? "Email: no SMTP server set, so emails are printed here in the terminal."
                                     : "Email: sending through your SMTP server.")
            << std::endl;
  app.has_ffmpeg = media::ffmpeg_available();
  std::cout << (app.has_ffmpeg ? "ffmpeg found: uploads are converted to web-friendly MP4 and cleaned of metadata."
                               : "ffmpeg not found: only MP4/MOV and WebM uploads are accepted, stored as-is. "
                                 "Install ffmpeg (make deps) for best results.")
            << std::endl;

  if (!fs::exists(fs::path(cfg.web_dir) / "index.html")) {
    std::cerr << "Can't find " << cfg.web_dir << "/index.html. Run from the repo root or pass --web.\n";
    return 1;
  }

  httplib::Server svr;
  g_server = &svr;
  svr.new_task_queue = [] { return new httplib::ThreadPool(16); };
  svr.set_payload_max_length((cfg.max_upload_mb + 2) * 1024 * 1024);
  // Size limits per route, checked from the headers before any of the body is read. Only video uploads
  // (which stream to disk) may be large; everything else is held in memory, so it stays small.
  svr.set_pre_routing_handler([&cfg](const Request& req, Response& res) {
    if (req.method == "GET" || req.method == "HEAD" || req.method == "OPTIONS") return httplib::Server::HandlerResponse::Unhandled;
    std::size_t mb = 1;
    if (req.path == "/api/videos") mb = cfg.max_upload_mb + 1;
    else if (req.path == "/api/stories") mb = 60;
    else if (req.path == "/api/posts") mb = 40;
    else if (req.path == "/api/me/avatar" || req.path == "/api/me/banner" || req.path.find("/thumbnail-image") != std::string::npos) mb = 12;
    bool has_len = req.has_header("Content-Length");
    if ((has_len && req.get_header_value_u64("Content-Length") > mb * 1024 * 1024) ||
        (!has_len && req.has_header("Transfer-Encoding") && mb == 1)) {
      res.set_header("Connection", "close");
      send_error(res, 413, "That's too large");
      return httplib::Server::HandlerResponse::Handled;
    }
    return httplib::Server::HandlerResponse::Unhandled;
  });
  svr.set_read_timeout(30, 0);
  svr.set_write_timeout(30, 0);

  httplib::Headers security{
      {"X-Content-Type-Options", "nosniff"},
      {"X-Frame-Options", "DENY"},
      {"Referrer-Policy", "same-origin"},
      {"Cross-Origin-Opener-Policy", "same-origin"},
      {"Cross-Origin-Resource-Policy", "same-origin"},
      {"Permissions-Policy", "camera=(), microphone=(), geolocation=(), payment=()"},
      {"Content-Security-Policy",
       "default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data: blob:; "
       "media-src 'self' blob:; connect-src 'self'; font-src 'self'; object-src 'none'; "
       "base-uri 'none'; form-action 'self'; frame-ancestors 'none'"},
  };
  if (cfg.secure_cookies)
    security.emplace("Strict-Transport-Security", "max-age=31536000; includeSubDomains");
  svr.set_default_headers(security);

  svr.set_file_extension_and_mimetype_mapping("mp4", "video/mp4");
  svr.set_file_extension_and_mimetype_mapping("webm", "video/webm");
  svr.set_file_extension_and_mimetype_mapping("svg", "image/svg+xml");
  svr.set_file_extension_and_mimetype_mapping("jpg", "image/jpeg");
  svr.set_file_extension_and_mimetype_mapping("png", "image/png");
  // Uploaded files have random, never-reused names, so they can be cached for a long time.
  svr.set_mount_point("/media", cfg.media_dir(),
                      {{"Cache-Control", "public, max-age=31536000, immutable"}});
  svr.set_mount_point("/", cfg.web_dir, {{"Cache-Control", "no-cache"}});

  register_auth_routes(svr, app);
  register_api_routes(svr, app);
  register_admin_routes(svr, app);
  register_account_routes(svr, app);
  register_social_routes(svr, app);
  register_create_routes(svr, app);
  register_message_routes(svr, app);
  register_security_routes(svr, app);
  register_insight_routes(svr, app);
  register_post_routes(svr, app);
  register_extra_routes(svr, app);
  if (app.has_ffmpeg) start_processing(app);

  svr.set_exception_handler([](const Request& req, Response& res, std::exception_ptr ep) {
    try {
      std::rethrow_exception(ep);
    } catch (const std::exception& e) {
      std::cerr << "[error] " << req.method << " " << req.path << ": " << e.what() << "\n";
    } catch (...) {
      std::cerr << "[error] " << req.method << " " << req.path << ": unknown\n";
    }
    send_error(res, 500, "Something went wrong on our side");  // never leak internals
  });

  svr.set_error_handler([](const Request& req, Response& res) {
    if (!res.body.empty()) return httplib::Server::HandlerResponse::Unhandled;
    if (res.status == 413) send_error(res, 413, "That file is too large");
    else if (req.path.rfind("/api/", 0) == 0) send_error(res, res.status, res.status == 404 ? "Not found" : "Request failed");
    else res.set_content("Not found", "text/plain");
    return httplib::Server::HandlerResponse::Handled;
  });

  svr.set_logger([&app](const Request& req, const Response& res) {
    std::cout << client_ip(app, req) << " " << req.method << " " << req.path << " " << res.status << "\n";
  });

  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);

  std::cout << "Axiom listening on http://" << cfg.host << ":" << cfg.port
            << (cfg.secure_cookies ? " (secure cookies on)" : " (dev mode: secure cookies off)") << std::endl;
  if (!svr.listen(cfg.host, cfg.port)) {
    std::cerr << "Could not bind to " << cfg.host << ":" << cfg.port << "\n";
    return 1;
  }
  std::cout << "Axiom stopped." << std::endl;
  return 0;
}
