// Sending email over SMTP with libcurl. With no SMTP server configured (development), emails are
// printed in the server terminal instead, so links still work while you build.
#include <curl/curl.h>

#include <cstring>
#include <iostream>
#include <mutex>
#include <thread>

#include "app.hpp"
#include "crypto.hpp"

namespace axiom {

namespace {

struct Upload {
  std::string data;
  std::size_t pos = 0;
};

size_t read_cb(char* ptr, size_t size, size_t nmemb, void* userp) {
  auto* u = static_cast<Upload*>(userp);
  size_t room = size * nmemb, left = u->data.size() - u->pos, n = std::min(room, left);
  std::memcpy(ptr, u->data.data() + u->pos, n);
  u->pos += n;
  return n;
}

std::string address_only(const std::string& from) {  // "Axiom <no-reply@x.com>" -> "<no-reply@x.com>"
  auto a = from.find('<');
  return a == std::string::npos ? "<" + from + ">" : from.substr(a);
}

std::mutex g_print_mu;

}  // namespace

void send_email(App& app, const std::string& to, const std::string& subject, const std::string& body) {
  // Addresses come from validated accounts and subjects from our own code, so no header injection is possible;
  // still, refuse anything with a line break to be safe.
  if (to.find_first_of("\r\n") != std::string::npos || subject.find_first_of("\r\n") != std::string::npos) return;
  if (app.cfg.smtp_url.empty()) {
    std::lock_guard<std::mutex> lk(g_print_mu);
    std::cout << "\n------------ EMAIL (not sent: no SMTP configured) ------------\n"
              << "To: " << to << "\nSubject: " << subject << "\n\n" << body
              << "\n--------------------------------------------------------------\n" << std::endl;
    return;
  }
  Config cfg = app.cfg;
  std::thread([cfg, to, subject, body]() {
    Upload up;
    std::string from = cfg.mail_from.empty() ? "Axiom <no-reply@localhost>" : cfg.mail_from;
    up.data = "From: " + from + "\r\nTo: <" + to + ">\r\nSubject: " + subject +
              "\r\nMIME-Version: 1.0\r\nContent-Type: text/plain; charset=utf-8\r\nMessage-ID: <" +
              crypto::random_token(16) + "@axiom>\r\n\r\n" + body + "\r\n";
    CURL* c = curl_easy_init();
    if (!c) return;
    curl_slist* rcpt = curl_slist_append(nullptr, ("<" + to + ">").c_str());
    curl_easy_setopt(c, CURLOPT_URL, cfg.smtp_url.c_str());
    if (!cfg.smtp_user.empty()) {
      curl_easy_setopt(c, CURLOPT_USERNAME, cfg.smtp_user.c_str());
      curl_easy_setopt(c, CURLOPT_PASSWORD, cfg.smtp_pass.c_str());
    }
    curl_easy_setopt(c, CURLOPT_USE_SSL, static_cast<long>(CURLUSESSL_ALL));  // never send passwords in clear text
    curl_easy_setopt(c, CURLOPT_MAIL_FROM, address_only(from).c_str());
    curl_easy_setopt(c, CURLOPT_MAIL_RCPT, rcpt);
    curl_easy_setopt(c, CURLOPT_READFUNCTION, read_cb);
    curl_easy_setopt(c, CURLOPT_READDATA, &up);
    curl_easy_setopt(c, CURLOPT_UPLOAD, 1L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) std::cerr << "[mail] could not send to " << to << ": " << curl_easy_strerror(rc) << std::endl;
    curl_slist_free_all(rcpt);
    curl_easy_cleanup(c);
  }).detach();
}

}  // namespace axiom
