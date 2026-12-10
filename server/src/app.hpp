// Shared application state, configuration and HTTP helpers.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

#include "db.hpp"
#include "httplib.h"
#include "json.hpp"

namespace axiom {

using json = nlohmann::json;
using httplib::Request;
using httplib::Response;

struct Config {
  std::string host = "0.0.0.0";
  int port = 8080;
  std::string data_dir = "data";
  std::string web_dir = "web";
  bool secure_cookies = false;   // set true in production (HTTPS)
  bool trust_proxy = false;      // honour X-Forwarded-For / X-Forwarded-Host
  std::size_t max_upload_mb = 2048;  // long videos; streamed to disk, never held in memory
  int session_days = 14;
  // This account is always an admin: it can't be demoted, suspended or deleted,
  // and the username can only be registered with the setup code printed at startup.
  std::string owner = "marigold";
  std::string public_url;  // e.g. https://axiom.example.com, used in emails and link previews
  // Email (optional). Without smtp_url, emails are printed in the terminal.
  std::string smtp_url, smtp_user, smtp_pass, mail_from;

  std::string cookie_name() const { return secure_cookies ? "__Host-axiom_session" : "axiom_session"; }
  std::string media_dir() const { return data_dir + "/media"; }
  std::string tmp_dir() const { return data_dir + "/tmp"; }  // never served
};

// Sliding-window limiter kept in memory (per process).
class RateLimiter {
 public:
  // Records a hit and returns true if the key is still within `limit` hits per `window_s` seconds.
  bool hit(const std::string& key, int limit, int window_s);
  // Returns true if the key is already at the limit (without recording a hit).
  bool blocked(const std::string& key, int limit, int window_s);
  void reset(const std::string& key);

 private:
  std::mutex mu_;
  std::unordered_map<std::string, std::deque<int64_t>> hits_;
  int64_t sweeps_ = 0;
  void prune(std::deque<int64_t>& q, int64_t now, int window_s);
};

struct App {
  Config cfg;
  Db db;
  RateLimiter limiter;
  std::string owner_code;  // one-time code to claim the owner username; empty once claimed
  bool has_ffmpeg = false;
  // Half-finished sign-ins waiting for a two-factor code (ticket -> user), kept in memory for 5 minutes.
  struct Ticket { int64_t user; int64_t expires; int attempts; };
  std::mutex ticket_mu;
  std::unordered_map<std::string, Ticket> tickets;
  std::atomic<int> transcoding{0};
  App(Config c, const std::string& db_path) : cfg(std::move(c)), db(db_path) {}
};

struct User {
  int64_t id = 0;
  std::string username, display_name, role, csrf, token_hash;
  bool admin() const { return role == "admin"; }
};

int64_t now_s();
inline std::string media_url(const std::string& file) { return file.empty() ? "" : "/media/" + file; }
void remove_media(App& app, const std::string& file);

// ---- responses ----
void send_json(Response& res, const json& j, int status = 200);
void send_error(Response& res, int status, const std::string& message);

// ---- request helpers ----
std::string client_ip(const App& app, const Request& req);
std::string get_cookie(const Request& req, const std::string& name);
bool parse_body(const Request& req, Response& res, json& out);
std::string str_field(const json& j, const char* key);
bool origin_ok(const App& app, const Request& req);

// ---- auth ----
std::optional<User> current_user(App& app, const Request& req);
// For state-changing requests: checks origin, session and CSRF token.
// Writes an error response and returns nullopt on failure.
std::optional<User> require_user(App& app, const Request& req, Response& res);
std::optional<User> require_admin(App& app, const Request& req, Response& res);
void create_session(App& app, const Request& req, Response& res, int64_t user_id);
void clear_session_cookie(App& app, Response& res);

// ---- text ----
std::string clean_text(const std::string& s, std::size_t max_chars, bool allow_newlines);
std::size_t utf8_length(const std::string& s);
bool valid_username(const std::string& s);
bool valid_email(const std::string& s);
// Returns an error message if the password is too weak, or "" if it's acceptable.
std::string password_problem(const std::string& pw, const std::string& username, const std::string& email);

// ---- notifications ----
void notify(App& app, int64_t user_id, int64_t actor_id, const std::string& type, int64_t video_id,
            const std::string& text = "");
void unnotify(App& app, int64_t user_id, int64_t actor_id, const std::string& type, int64_t video_id);

// ---- routes ----
void register_auth_routes(httplib::Server& svr, App& app);
void register_api_routes(httplib::Server& svr, App& app);
void register_admin_routes(httplib::Server& svr, App& app);
void register_account_routes(httplib::Server& svr, App& app);
void register_social_routes(httplib::Server& svr, App& app);
void register_create_routes(httplib::Server& svr, App& app);
void register_message_routes(httplib::Server& svr, App& app);
int64_t unread_messages(App& app, int64_t user);
void register_security_routes(httplib::Server& svr, App& app);
void register_insight_routes(httplib::Server& svr, App& app);
void register_post_routes(httplib::Server& svr, App& app);
void enqueue_processing(App& app, int64_t video_id, double thumb_at);
void start_processing(App& app);  // background video workers
void register_extra_routes(httplib::Server& svr, App& app);  // watch history, reposts, stories, post comments & polls
void send_email(App& app, const std::string& to, const std::string& subject, const std::string& body);
void send_verification_email(App& app, const Request& req, int64_t user);
// The site's public address, for links in emails and previews.
std::string public_base(const App& app, const Request& req);
void audit(App& app, int64_t admin_id, const std::string& action, const std::string& target);

}  // namespace axiom
