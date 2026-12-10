// Email verification, password reset and two-factor sign-in (authenticator app + recovery codes).
#include <algorithm>

#include "app.hpp"
#include "crypto.hpp"

namespace axiom {

namespace {

std::string make_email_token(App& app, int64_t user, const std::string& purpose, int ttl_s) {
  auto token = crypto::random_token(32);
  Lock lk(app.db.mu);
  Stmt(app.db, "DELETE FROM email_tokens WHERE user_id = ?1 AND purpose = ?2").bi(1, user).bt(2, purpose).run();
  Stmt(app.db, "INSERT INTO email_tokens (token_hash, user_id, purpose, expires_at) VALUES (?1, ?2, ?3, ?4)")
      .bt(1, crypto::sha256_hex(token)).bi(2, user).bt(3, purpose).bi(4, now_s() + ttl_s).run();
  return token;
}

// Returns the user id for a valid, unexpired token and deletes it (single use).
int64_t use_email_token(App& app, const std::string& token, const std::string& purpose) {
  if (token.size() < 20 || token.size() > 100) return 0;
  Lock lk(app.db.mu);
  auto h = crypto::sha256_hex(token);
  Stmt q(app.db, "SELECT user_id FROM email_tokens WHERE token_hash = ?1 AND purpose = ?2 AND expires_at > ?3");
  q.bt(1, h).bt(2, purpose).bi(3, now_s());
  if (!q.step()) return 0;
  int64_t uid = q.i(0);
  Stmt(app.db, "DELETE FROM email_tokens WHERE token_hash = ?1").bt(1, h).run();
  return uid;
}

std::string normalize_code(std::string c) {
  c.erase(std::remove_if(c.begin(), c.end(), [](char ch) { return ch == ' ' || ch == '-'; }), c.end());
  return c;
}

// Checks a 6-digit code (allowing one step of clock drift) or a one-time recovery code.
// Each authenticator code works only once.
bool check_second_factor(App& app, int64_t user, const std::string& input) {
  auto code = normalize_code(input);
  std::string secret_b32;
  int64_t last = 0;
  {
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT totp_secret, totp_last FROM users WHERE id = ?1");
    q.bi(1, user);
    if (!q.step()) return false;
    secret_b32 = q.t(0);
    last = q.i(1);
  }
  if (code.size() == 6 && std::all_of(code.begin(), code.end(), ::isdigit)) {
    std::string secret;
    if (!crypto::base32_decode(secret_b32, secret) || secret.empty()) return false;
    int64_t step = now_s() / 30;
    for (int64_t s = step - 1; s <= step + 1; s++) {
      if (s <= last) continue;  // replayed or older code
      if (crypto::ct_equal(crypto::totp(secret, s), code)) {
        Lock lk(app.db.mu);
        Stmt(app.db, "UPDATE users SET totp_last = ?1 WHERE id = ?2").bi(1, s).bi(2, user).run();
        return true;
      }
    }
    return false;
  }
  std::string lowered = code;
  std::transform(lowered.begin(), lowered.end(), lowered.begin(), ::tolower);
  Lock lk(app.db.mu);
  Stmt(app.db, "DELETE FROM recovery_codes WHERE user_id = ?1 AND code_hash = ?2")
      .bi(1, user).bt(2, crypto::sha256_hex(lowered)).run();
  return app.db.changes() > 0;
}

}  // namespace

void send_verification_email(App& app, const Request& req, int64_t user) {
  std::string email, name;
  {
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT email, display_name, email_verified FROM users WHERE id = ?1");
    q.bi(1, user);
    if (!q.step() || q.i(2)) return;
    email = q.t(0);
    name = q.t(1);
  }
  auto token = make_email_token(app, user, "verify", 48 * 3600);
  send_email(app, email, "Confirm your email for Axiom",
             "Hi " + name + ",\n\nConfirm this is your email address by opening this link:\n\n" + public_base(app, req) +
                 "/#/verify?token=" + token + "\n\nThe link works for 48 hours. If you didn't create an Axiom account, "
                 "you can ignore this email.\n\n- Axiom");
}

void register_security_routes(httplib::Server& svr, App& app) {
  // ---------- email verification ----------
  svr.Post("/api/auth/verify/send", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.limiter.hit("verify-mail:" + std::to_string(u->id), 3, 3600))
      return send_error(res, 429, "We've sent a few emails already. Check your inbox and spam folder, or try in an hour.");
    send_verification_email(app, req, u->id);
    send_json(res, json{{"ok", true}, {"dev_mode", app.cfg.smtp_url.empty()}});
  });

  svr.Post("/api/auth/verify", [&](const Request& req, Response& res) {
    if (!origin_ok(app, req)) return send_error(res, 403, "Cross-site request blocked");
    json b;
    if (!parse_body(req, res, b)) return;
    auto uid = use_email_token(app, str_field(b, "token"), "verify");
    if (!uid) return send_error(res, 400, "This link is invalid or has expired. Send a new one from Settings.");
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET email_verified = 1 WHERE id = ?1").bi(1, uid).run();
    send_json(res, json{{"ok", true}});
  });

  // ---------- forgot / reset password ----------
  svr.Post("/api/auth/forgot", [&](const Request& req, Response& res) {
    if (!origin_ok(app, req)) return send_error(res, 403, "Cross-site request blocked");
    json b;
    if (!parse_body(req, res, b)) return;
    auto email = clean_text(str_field(b, "email"), 260, false);
    std::transform(email.begin(), email.end(), email.begin(), ::tolower);
    // Same answer whether or not the account exists, so this can't be used to find out who has one.
    json ok{{"ok", true}, {"dev_mode", app.cfg.smtp_url.empty()}};
    if (!app.limiter.hit("forgot-ip:" + client_ip(app, req), 5, 3600) || !app.limiter.hit("forgot:" + email, 3, 3600))
      return send_json(res, ok);
    int64_t uid = 0;
    std::string name;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT id, display_name FROM users WHERE email = ?1 AND banned = 0");
      q.bt(1, email);
      if (q.step()) { uid = q.i(0); name = q.t(1); }
    }
    if (uid) {
      auto token = make_email_token(app, uid, "reset", 3600);
      send_email(app, email, "Reset your Axiom password",
                 "Hi " + name + ",\n\nSomeone (hopefully you) asked to reset your Axiom password. Choose a new one here:\n\n" +
                     public_base(app, req) + "/#/reset?token=" + token +
                     "\n\nThe link works for 1 hour and only once. If you didn't ask for this, ignore this email; "
                     "your password stays the same.\n\n- Axiom");
    }
    send_json(res, ok);
  });

  svr.Post("/api/auth/reset", [&](const Request& req, Response& res) {
    if (!origin_ok(app, req)) return send_error(res, 403, "Cross-site request blocked");
    if (!app.limiter.hit("reset-ip:" + client_ip(app, req), 10, 3600))
      return send_error(res, 429, "Too many attempts. Try again later.");
    json b;
    if (!parse_body(req, res, b)) return;
    auto password = str_field(b, "password");
    std::string token = str_field(b, "token"), username, email;
    {
      // Check strength before using up the token, so a weak first try doesn't burn the link.
      Lock lk(app.db.mu);
      Stmt q(app.db,
             "SELECT u.username, u.email FROM email_tokens t JOIN users u ON u.id = t.user_id "
             "WHERE t.token_hash = ?1 AND t.purpose = 'reset' AND t.expires_at > ?2");
      q.bt(1, crypto::sha256_hex(token)).bi(2, now_s());
      if (!q.step()) return send_error(res, 400, "This reset link is invalid or has expired. Ask for a new one.");
      username = q.t(0);
      email = q.t(1);
    }
    auto weak = password_problem(password, username, email);
    if (!weak.empty()) return send_error(res, 400, weak);
    auto uid = use_email_token(app, token, "reset");
    if (!uid) return send_error(res, 400, "This reset link is invalid or has expired. Ask for a new one.");
    auto hash = crypto::hash_password(password);
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET pass_hash = ?1, email_verified = 1 WHERE id = ?2").bt(1, hash).bi(2, uid).run();
    Stmt(app.db, "DELETE FROM sessions WHERE user_id = ?1").bi(1, uid).run();  // sign out everywhere
    send_json(res, json{{"ok", true}});
  });

  // ---------- two-factor sign-in ----------
  svr.Post("/api/me/2fa/setup", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT totp_enabled FROM users WHERE id = ?1");
      q.bi(1, u->id);
      q.step();
      if (q.i(0)) return send_error(res, 400, "Two-factor sign-in is already on");
    }
    auto secret = crypto::base32(crypto::random_bytes(20));
    {
      Lock lk(app.db.mu);
      Stmt(app.db, "UPDATE users SET totp_secret = ?1, totp_last = 0 WHERE id = ?2").bt(1, secret).bi(2, u->id).run();
    }
    std::string uri = "otpauth://totp/Axiom:" + u->username + "?secret=" + secret + "&issuer=Axiom&digits=6&period=30";
    send_json(res, json{{"secret", secret}, {"uri", uri}});
  });

  svr.Post("/api/me/2fa/enable", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.limiter.hit("2fa-enable:" + std::to_string(u->id), 10, 900))
      return send_error(res, 429, "Too many attempts. Wait a few minutes.");
    json b;
    if (!parse_body(req, res, b)) return;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT totp_enabled, totp_secret FROM users WHERE id = ?1");
      q.bi(1, u->id);
      q.step();
      if (q.i(0)) return send_error(res, 400, "Two-factor sign-in is already on");
      if (q.t(1).empty()) return send_error(res, 400, "Start the setup first");
    }
    auto code = normalize_code(str_field(b, "code"));
    if (code.size() != 6 || !check_second_factor(app, u->id, code))
      return send_error(res, 400, "That code didn't match. Check your phone's clock and try the newest code.");
    json codes = json::array();
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM recovery_codes WHERE user_id = ?1").bi(1, u->id).run();
    for (int i = 0; i < 8; i++) {
      auto raw = crypto::base32(crypto::random_bytes(5));  // 8 chars
      std::transform(raw.begin(), raw.end(), raw.begin(), ::tolower);
      Stmt(app.db, "INSERT INTO recovery_codes (user_id, code_hash) VALUES (?1, ?2)")
          .bi(1, u->id).bt(2, crypto::sha256_hex(raw)).run();
      codes.push_back(raw.substr(0, 4) + "-" + raw.substr(4));
    }
    Stmt(app.db, "UPDATE users SET totp_enabled = 1 WHERE id = ?1").bi(1, u->id).run();
    Stmt(app.db, "DELETE FROM sessions WHERE user_id = ?1 AND token_hash <> ?2").bi(1, u->id).bt(2, u->token_hash).run();
    send_json(res, json{{"ok", true}, {"recovery_codes", codes}});
  });

  svr.Post("/api/me/2fa/disable", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.limiter.hit("2fa-disable:" + std::to_string(u->id), 5, 900))
      return send_error(res, 429, "Too many attempts. Wait a few minutes.");
    json b;
    if (!parse_body(req, res, b)) return;
    std::string stored;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT pass_hash FROM users WHERE id = ?1");
      q.bi(1, u->id);
      q.step();
      stored = q.t(0);
    }
    if (!crypto::verify_password(str_field(b, "password"), stored)) return send_error(res, 401, "Password is incorrect");
    if (!check_second_factor(app, u->id, str_field(b, "code")))
      return send_error(res, 401, "That code didn't match");
    Lock lk(app.db.mu);
    Stmt(app.db, "UPDATE users SET totp_enabled = 0, totp_secret = '', totp_last = 0 WHERE id = ?1").bi(1, u->id).run();
    Stmt(app.db, "DELETE FROM recovery_codes WHERE user_id = ?1").bi(1, u->id).run();
    send_json(res, json{{"ok", true}});
  });

  // Second step of signing in, after the password was correct.
  svr.Post("/api/auth/2fa", [&](const Request& req, Response& res) {
    if (!origin_ok(app, req)) return send_error(res, 403, "Cross-site request blocked");
    json b;
    if (!parse_body(req, res, b)) return;
    auto ticket = str_field(b, "ticket");
    int64_t uid = 0;
    {
      std::lock_guard<std::mutex> lk(app.ticket_mu);
      auto it = app.tickets.find(ticket);
      if (it == app.tickets.end() || it->second.expires < now_s()) {
        if (it != app.tickets.end()) app.tickets.erase(it);
        return send_error(res, 400, "Your sign-in timed out. Enter your password again.");
      }
      if (++it->second.attempts > 5) {
        app.tickets.erase(it);
        return send_error(res, 429, "Too many wrong codes. Enter your password again.");
      }
      uid = it->second.user;
    }
    if (!check_second_factor(app, uid, str_field(b, "code"))) return send_error(res, 401, "That code didn't match");
    {
      std::lock_guard<std::mutex> lk(app.ticket_mu);
      app.tickets.erase(ticket);
    }
    int64_t left = 0;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT COUNT(*) FROM recovery_codes WHERE user_id = ?1");
      q.bi(1, uid);
      q.step();
      left = q.i(0);
    }
    create_session(app, req, res, uid);
    send_json(res, json{{"ok", true}, {"recovery_codes_left", left}});
  });
}

}  // namespace axiom
