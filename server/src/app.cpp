// Shared helpers and the sign-up / sign-in / session routes.
#include <algorithm>
#include <cctype>

#include "app.hpp"
#include "crypto.hpp"

namespace axiom {

int64_t now_s() {
  using namespace std::chrono;
  return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

// ---------------- rate limiter ----------------

void RateLimiter::prune(std::deque<int64_t>& q, int64_t now, int window_s) {
  while (!q.empty() && q.front() <= now - window_s) q.pop_front();
}

bool RateLimiter::hit(const std::string& key, int limit, int window_s) {
  std::lock_guard<std::mutex> lk(mu_);
  int64_t now = now_s();
  if (++sweeps_ % 1000 == 0) {  // occasional cleanup so the map can't grow forever
    for (auto it = hits_.begin(); it != hits_.end();) {
      prune(it->second, now, 86400);
      it = it->second.empty() ? hits_.erase(it) : std::next(it);
    }
  }
  auto& q = hits_[key];
  prune(q, now, window_s);
  if (static_cast<int>(q.size()) >= limit) return false;
  q.push_back(now);
  return true;
}

bool RateLimiter::blocked(const std::string& key, int limit, int window_s) {
  std::lock_guard<std::mutex> lk(mu_);
  auto it = hits_.find(key);
  if (it == hits_.end()) return false;
  prune(it->second, now_s(), window_s);
  return static_cast<int>(it->second.size()) >= limit;
}

void RateLimiter::reset(const std::string& key) {
  std::lock_guard<std::mutex> lk(mu_);
  hits_.erase(key);
}

// ---------------- responses ----------------

void send_json(Response& res, const json& j, int status) {
  res.status = status;
  res.set_header("Cache-Control", "no-store");
  res.set_content(j.dump(-1, ' ', false, json::error_handler_t::replace), "application/json");
}

void send_error(Response& res, int status, const std::string& message) {
  send_json(res, json{{"error", message}}, status);
}

// ---------------- request helpers ----------------

static std::string trim(const std::string& s) {
  auto b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return "";
  auto e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

std::string client_ip(const App& app, const Request& req) {
  if (app.cfg.trust_proxy) {
    auto xff = req.get_header_value("X-Forwarded-For");
    if (!xff.empty()) {
      auto pos = xff.rfind(',');  // last hop = address our proxy saw
      return trim(pos == std::string::npos ? xff : xff.substr(pos + 1));
    }
  }
  return req.remote_addr;
}

std::string get_cookie(const Request& req, const std::string& name) {
  auto header = req.get_header_value("Cookie");
  std::size_t pos = 0;
  while (pos < header.size()) {
    auto end = header.find(';', pos);
    if (end == std::string::npos) end = header.size();
    auto part = trim(header.substr(pos, end - pos));
    auto eq = part.find('=');
    if (eq != std::string::npos && part.substr(0, eq) == name) return part.substr(eq + 1);
    pos = end + 1;
  }
  return "";
}

bool parse_body(const Request& req, Response& res, json& out) {
  if (req.body.size() > 64 * 1024) {
    send_error(res, 413, "Request too large");
    return false;
  }
  out = json::parse(req.body, nullptr, false);
  if (out.is_discarded() || !out.is_object()) {
    send_error(res, 400, "Expected a JSON object");
    return false;
  }
  return true;
}

std::string str_field(const json& j, const char* key) {
  auto it = j.find(key);
  return (it != j.end() && it->is_string()) ? it->get<std::string>() : "";
}

bool origin_ok(const App& app, const Request& req) {
  (void)app;
  auto origin = req.get_header_value("Origin");
  if (origin.empty()) {
    // Browsers always send Sec-Fetch-Site; non-browser clients (curl, tests) send neither.
    auto site = req.get_header_value("Sec-Fetch-Site");
    return site.empty() || site == "same-origin" || site == "none";
  }
  auto pos = origin.find("://");
  if (pos == std::string::npos) return false;
  std::string origin_host = origin.substr(pos + 3);
  std::string host = req.get_header_value("Host");
  if (!host.empty() && origin_host == host) return true;
  // Behind a forwarding proxy (Caddy, GitHub Codespaces, ...) the Host header can be the
  // internal address while the browser's Origin is the public one. A cross-site page can't
  // add X-Forwarded-Host itself (custom headers need a CORS preflight we never approve),
  // so matching against it is still safe.
  auto fwd = req.get_header_value("X-Forwarded-Host");
  auto comma = fwd.find(',');
  if (comma != std::string::npos) fwd = fwd.substr(0, comma);
  return !fwd.empty() && origin_host == fwd;
}

std::string public_base(const App& app, const Request& req) {
  if (!app.cfg.public_url.empty()) return app.cfg.public_url;
  std::string host = req.get_header_value("X-Forwarded-Host");
  if (host.empty()) host = req.get_header_value("Host");
  auto comma = host.find(',');
  if (comma != std::string::npos) host = host.substr(0, comma);
  for (char c : host)
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':')) return "";
  std::string proto = req.get_header_value("X-Forwarded-Proto");
  if (proto != "https" && proto != "http") proto = app.cfg.secure_cookies ? "https" : "http";
  return proto + "://" + host;
}

// ---------------- text ----------------

// Keeps valid UTF-8 only, strips control characters, trims and caps length.
std::string clean_text(const std::string& s, std::size_t max_chars, bool allow_newlines) {
  std::string out;
  std::size_t chars = 0, i = 0;
  while (i < s.size() && chars < max_chars) {
    unsigned char c = s[i];
    int len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
    if (len == 0 || i + len > s.size()) { i++; continue; }
    bool ok = true;
    for (int k = 1; k < len; k++)
      if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) ok = false;
    if (!ok) { i++; continue; }
    if (len == 1) {
      if (c == '\n' && allow_newlines) out += '\n';
      else if (c == '\t' || c == '\n' || c == '\r') out += ' ';
      else if (c >= 0x20 && c != 0x7F) out += static_cast<char>(c);
    } else {
      out.append(s, i, len);
    }
    i += len;
    chars++;
  }
  return trim(out);
}

std::size_t utf8_length(const std::string& s) {
  std::size_t n = 0;
  for (unsigned char c : s)
    if ((c & 0xC0) != 0x80) n++;
  return n;
}

bool valid_username(const std::string& s) {
  if (s.size() < 3 || s.size() > 24 || s.front() == '.' || s.back() == '.') return false;
  return std::all_of(s.begin(), s.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
  });
}

bool valid_email(const std::string& s) {
  if (s.size() < 5 || s.size() > 254) return false;
  auto at = s.find('@');
  if (at == std::string::npos || at == 0 || s.find('@', at + 1) != std::string::npos) return false;
  auto dot = s.find('.', at);
  if (dot == std::string::npos || dot == at + 1 || dot == s.size() - 1) return false;
  return std::none_of(s.begin(), s.end(), [](unsigned char c) { return c <= 0x20 || c == 0x7F; });
}

std::string password_problem(const std::string& pw, const std::string& username, const std::string& email) {
  auto n = utf8_length(pw);
  if (n < 10) return "Password must be at least 10 characters";
  if (n > 128) return "Password must be at most 128 characters";
  std::string lower = pw;
  std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
  static const char* kCommon[] = {
      "1234567890", "0123456789", "12345678910", "123456789a", "a123456789", "1111111111", "0000000000",
      "password12", "password123", "password1234", "passw0rd123", "password!!", "password1!", "passwordpassword",
      "qwertyuiop", "qwerty1234", "qwerty12345", "qwerty123456", "1q2w3e4r5t", "1qaz2wsx3edc", "zaq12wsxcde",
      "asdfghjkl1", "asdfghjkl;", "abcdefghij", "abc1234567", "iloveyou12", "iloveyou123", "letmein123",
      "welcome123", "welcome1234", "football123", "baseball123", "sunshine123", "princess123", "dragon1234",
      "monkey1234", "master1234", "shadow1234", "superman123", "administrator", "changeme123", "trustno1234",
      "starwars123", "computer123", "michael1234", "whatever123", "freedom1234", "pokemon1234", "minecraft123",
      "fortnite123", "tiktok1234", "tiktok12345", "axiom12345", "axiom123456", "axiompassword"};
  for (const char* c : kCommon)
    if (lower == c) return "That password is too common. Pick something harder to guess.";
  std::string distinct;
  for (char c : lower)
    if (distinct.find(c) == std::string::npos) distinct += c;
  if (distinct.size() < 5) return "Use more different characters in your password";
  if (!username.empty() && lower.find(username) != std::string::npos)
    return "Password must not contain your username";
  auto at = email.find('@');
  if (at != std::string::npos && at >= 4 && lower.find(email.substr(0, at)) != std::string::npos)
    return "Password must not contain your email address";
  return "";
}

// ---------------- auth ----------------

std::optional<User> current_user(App& app, const Request& req) {
  auto token = get_cookie(req, app.cfg.cookie_name());
  if (token.size() < 20 || token.size() > 100) return std::nullopt;
  auto hash = crypto::sha256_hex(token);
  Lock lk(app.db.mu);
  Stmt q(app.db,
         "SELECT u.id, u.username, u.display_name, u.role, s.csrf FROM sessions s "
         "JOIN users u ON u.id = s.user_id "
         "WHERE s.token_hash = ?1 AND s.expires_at > ?2 AND u.banned = 0");
  q.bt(1, hash).bi(2, now_s());
  if (!q.step()) return std::nullopt;
  User u;
  u.id = q.i(0);
  u.username = q.t(1);
  u.display_name = q.t(2);
  u.role = q.t(3);
  u.csrf = q.t(4);
  u.token_hash = hash;
  return u;
}

std::optional<User> require_user(App& app, const Request& req, Response& res) {
  if (!origin_ok(app, req)) {
    send_error(res, 403, "Cross-site request blocked");
    return std::nullopt;
  }
  auto u = current_user(app, req);
  if (!u) {
    send_error(res, 401, "Please sign in first");
    return std::nullopt;
  }
  if (!crypto::ct_equal(req.get_header_value("X-CSRF-Token"), u->csrf)) {
    send_error(res, 403, "Security token missing or expired. Reload the page.");
    return std::nullopt;
  }
  return u;
}

std::optional<User> require_admin(App& app, const Request& req, Response& res) {
  auto u = require_user(app, req, res);
  if (!u) return std::nullopt;
  if (!u->admin()) {
    send_error(res, 403, "Admins only");
    return std::nullopt;
  }
  return u;
}

void create_session(App& app, const Request& req, Response& res, int64_t user_id) {
  auto token = crypto::random_token(32);
  auto csrf = crypto::random_token(24);
  int64_t now = now_s(), max_age = int64_t(app.cfg.session_days) * 86400;
  {
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM sessions WHERE expires_at <= ?1").bi(1, now).run();
    Stmt ins(app.db,
             "INSERT INTO sessions (token_hash, user_id, csrf, ip, user_agent, created_at, expires_at) "
             "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)");
    ins.bt(1, crypto::sha256_hex(token)).bi(2, user_id).bt(3, csrf)
        .bt(4, client_ip(app, req)).bt(5, clean_text(req.get_header_value("User-Agent"), 200, false))
        .bi(6, now).bi(7, now + max_age);
    ins.run();
  }
  std::string cookie = app.cfg.cookie_name() + "=" + token +
                       "; Path=/; HttpOnly; SameSite=Lax; Max-Age=" + std::to_string(max_age);
  if (app.cfg.secure_cookies) cookie += "; Secure";
  res.set_header("Set-Cookie", cookie);
}

void clear_session_cookie(App& app, Response& res) {
  std::string cookie = app.cfg.cookie_name() + "=; Path=/; HttpOnly; SameSite=Lax; Max-Age=0";
  if (app.cfg.secure_cookies) cookie += "; Secure";
  res.set_header("Set-Cookie", cookie);
}

static json me_json(App& app, int64_t user_id) {
  Lock lk(app.db.mu);
  Stmt q(app.db,
         "SELECT u.id, u.username, u.display_name, u.bio, u.role, u.avatar, u.verified, u.email_verified, u.private, u.presence_mode "
         "FROM users u WHERE u.id = ?1");
  q.bi(1, user_id);
  if (!q.step()) return json{{"user", nullptr}};
  json j{{"user", {{"id", q.i(0)}, {"username", q.t(1)}, {"display_name", q.t(2)},
                   {"bio", q.t(3)}, {"role", q.t(4)}, {"owner", q.t(1) == app.cfg.owner},
                   {"avatar", media_url(q.t(5))}, {"verified", q.t(6)}, {"email_verified", q.i(7) != 0},
                   {"private", q.i(8) != 0}, {"presence_mode", q.t(9)}}}};
  Stmt n(app.db, "SELECT COUNT(*) FROM notifications WHERE user_id = ?1 AND seen = 0");
  n.bi(1, user_id);
  n.step();
  j["unread"] = n.i(0);
  j["messages"] = unread_messages(app, user_id);
  return j;
}

static const std::string& dummy_hash() {
  static const std::string h = crypto::hash_password(crypto::random_token(16));
  return h;
}

void register_auth_routes(httplib::Server& svr, App& app) {
  dummy_hash();  // compute once at startup

  svr.Get("/api/auth/me", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    if (!u) return send_json(res, json{{"user", nullptr}});
    auto j = me_json(app, u->id);
    j["csrf"] = u->csrf;  // the token of *this* session
    send_json(res, j);
  });

  svr.Post("/api/auth/signup", [&](const Request& req, Response& res) {
    if (!origin_ok(app, req)) return send_error(res, 403, "Cross-site request blocked");
    auto ip = client_ip(app, req);
    if (!app.limiter.hit("signup:" + ip, 10, 3600))
      return send_error(res, 429, "Too many sign-ups from your network. Try again later.");
    json b;
    if (!parse_body(req, res, b)) return;
    std::string username = clean_text(str_field(b, "username"), 40, false);
    std::transform(username.begin(), username.end(), username.begin(), ::tolower);
    std::string email = clean_text(str_field(b, "email"), 260, false);
    std::transform(email.begin(), email.end(), email.begin(), ::tolower);
    std::string password = str_field(b, "password");
    std::string display = clean_text(str_field(b, "display_name"), 40, false);
    if (display.empty()) display = username;

    if (!valid_username(username))
      return send_error(res, 400, "Username must be 3-24 characters: letters, numbers, _ or .");
    if (!valid_email(email)) return send_error(res, 400, "Enter a valid email address");
    auto weak = password_problem(password, username, email);
    if (!weak.empty()) return send_error(res, 400, weak);
    bool is_owner = username == app.cfg.owner;
    if (is_owner) {
      Lock lk(app.db.mu);
      if (app.owner_code.empty() || !crypto::ct_equal(str_field(b, "setup_code"), app.owner_code))
        return send_json(res, json{{"error", "This username is reserved for the site owner. Enter the owner setup code "
                                             "printed in the server terminal."},
                                   {"need_setup_code", true}}, 403);
    }

    auto hash = crypto::hash_password(password);  // slow on purpose, done outside the DB lock
    int64_t id;
    {
      Lock lk(app.db.mu);
      Stmt exists(app.db, "SELECT 1 FROM users WHERE username = ?1 OR email = ?2");
      exists.bt(1, username).bt(2, email);
      if (exists.step()) return send_error(res, 409, "That username or email is already registered");
      try {
        Stmt ins(app.db,
                 "INSERT INTO users (username, email, pass_hash, display_name, role, created_at) "
                 "VALUES (?1, ?2, ?3, ?4, ?5, ?6)");
        ins.bt(1, username).bt(2, email).bt(3, hash).bt(4, display).bt(5, is_owner ? "admin" : "user").bi(6, now_s());
        ins.run();
        if (is_owner) app.owner_code.clear();
      } catch (const DbError& e) {
        if (e.is_constraint()) return send_error(res, 409, "That username or email is already registered");
        throw;
      }
      id = app.db.last_id();
    }
    create_session(app, req, res, id);
    send_verification_email(app, req, id);
    send_json(res, json{{"ok", true}}, 201);
  });

  svr.Post("/api/auth/login", [&](const Request& req, Response& res) {
    if (!origin_ok(app, req)) return send_error(res, 403, "Cross-site request blocked");
    json b;
    if (!parse_body(req, res, b)) return;
    std::string login = clean_text(str_field(b, "login"), 260, false);
    std::transform(login.begin(), login.end(), login.begin(), ::tolower);
    std::string password = str_field(b, "password");
    if (login.empty() || password.empty() || password.size() > 512)
      return send_error(res, 400, "Enter your username or email and password");

    auto ip_key = "login-ip:" + client_ip(app, req), acct_key = "login-acct:" + login;
    if (app.limiter.blocked(ip_key, 20, 900) || app.limiter.blocked(acct_key, 8, 900))
      return send_error(res, 429, "Too many failed attempts. Wait 15 minutes and try again.");

    int64_t id = 0;
    bool banned = false, two_factor = false;
    std::string stored = dummy_hash();
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT id, pass_hash, banned, totp_enabled FROM users WHERE username = ?1 OR email = ?1");
      q.bt(1, login);
      if (q.step()) {
        id = q.i(0);
        stored = q.t(1);
        banned = q.i(2) != 0;
        two_factor = q.i(3) != 0;
      }
    }
    // Always run scrypt so response time doesn't reveal whether the account exists.
    bool ok = crypto::verify_password(password, stored) && id != 0;
    if (!ok) {
      app.limiter.hit(ip_key, 20, 900);
      app.limiter.hit(acct_key, 8, 900);
      return send_error(res, 401, "Incorrect username or password");
    }
    if (banned) return send_error(res, 403, "This account has been suspended");
    app.limiter.reset(acct_key);
    if (two_factor) {  // password was right; now ask for the code
      auto ticket = crypto::random_token(24);
      std::lock_guard<std::mutex> lk(app.ticket_mu);
      for (auto it = app.tickets.begin(); it != app.tickets.end();)
        it = it->second.expires < now_s() ? app.tickets.erase(it) : std::next(it);
      app.tickets[ticket] = App::Ticket{id, now_s() + 300, 0};
      return send_json(res, json{{"need_2fa", true}, {"ticket", ticket}});
    }
    create_session(app, req, res, id);
    send_json(res, json{{"ok", true}});
  });

  svr.Post("/api/auth/logout", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    {
      Lock lk(app.db.mu);
      Stmt(app.db, "DELETE FROM sessions WHERE token_hash = ?1").bt(1, u->token_hash).run();
      Stmt(app.db, "UPDATE users SET presence_at = 0 WHERE id = ?1").bi(1, u->id).run();  // signed out = offline
    }
    clear_session_cookie(app, res);
    send_json(res, json{{"ok", true}});
  });

  svr.Post("/api/auth/password", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    std::string current = str_field(b, "current"), next = str_field(b, "new");
    if (!app.limiter.hit("pw:" + std::to_string(u->id), 10, 900))
      return send_error(res, 429, "Too many attempts. Try again later.");
    std::string stored, email;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT pass_hash, email FROM users WHERE id = ?1");
      q.bi(1, u->id);
      if (q.step()) { stored = q.t(0); email = q.t(1); }
    }
    auto weak = password_problem(next, u->username, email);
    if (!weak.empty()) return send_error(res, 400, weak);
    if (!crypto::verify_password(current, stored))
      return send_error(res, 401, "Current password is incorrect");
    auto hash = crypto::hash_password(next);
    {
      Lock lk(app.db.mu);
      Stmt(app.db, "UPDATE users SET pass_hash = ?1 WHERE id = ?2").bt(1, hash).bi(2, u->id).run();
      // Sign out every other device.
      Stmt(app.db, "DELETE FROM sessions WHERE user_id = ?1 AND token_hash <> ?2")
          .bi(1, u->id).bt(2, u->token_hash).run();
    }
    send_json(res, json{{"ok", true}});
  });
}

}  // namespace axiom
