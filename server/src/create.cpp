// Creating videos: upload (with drafts, scheduling, text overlays, sounds, duets, thumbnails),
// publishing, sound pages, and link-preview pages for sharing.
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "app.hpp"
#include "crypto.hpp"
#include "media.hpp"
#include "video_sql.hpp"

namespace axiom {
namespace fs = std::filesystem;

namespace {

// Text shown on top of a video at set times. Validated strictly; rendered as text, never HTML.
bool clean_overlays(const std::string& raw, json& out, std::string& err) {
  out = json::array();
  if (raw.empty()) return true;
  auto in = json::parse(raw, nullptr, false);
  if (!in.is_array()) { err = "Text overlays are malformed"; return false; }
  if (in.size() > 20) { err = "Up to 20 text overlays per video"; return false; }
  for (auto& o : in) {
    if (!o.is_object()) { err = "Text overlays are malformed"; return false; }
    auto text = clean_text(o.value("text", std::string()), 80, false);
    double start = o.value("start", 0.0), end = o.value("end", 0.0);
    auto pos = o.value("pos", std::string("middle"));
    auto style = o.value("style", std::string("plain"));
    if (text.empty()) continue;
    if (!std::isfinite(start) || !std::isfinite(end) || start < 0 || end <= start || end > 600) {
      err = "Each text needs a start time before its end time";
      return false;
    }
    if (pos != "top" && pos != "middle" && pos != "bottom") pos = "middle";
    if (style != "plain" && style != "box" && style != "blue") style = "plain";
    out.push_back({{"text", text}, {"start", std::round(start * 10) / 10}, {"end", std::round(end * 10) / 10},
                   {"pos", pos}, {"style", style}});
  }
  return true;
}


std::string html_escape(const std::string& s) {
  std::string o;
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      case '\'': o += "&#39;"; break;
      default: o += c;
    }
  }
  return o;
}

// A tiny page with Open Graph tags so links show a preview in chat apps, then sends people to the app.
void share_page(Response& res, const std::string& title, const std::string& desc, const std::string& image,
                const std::string& video, const std::string& target) {
  std::string h = "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">";
  h += "<title>" + html_escape(title) + "</title>";
  h += "<meta property=\"og:site_name\" content=\"Axiom\">";
  h += "<meta property=\"og:title\" content=\"" + html_escape(title) + "\">";
  h += "<meta property=\"og:description\" content=\"" + html_escape(desc) + "\">";
  h += "<meta name=\"description\" content=\"" + html_escape(desc) + "\">";
  if (!image.empty()) {
    h += "<meta property=\"og:image\" content=\"" + html_escape(image) + "\">";
    h += "<meta name=\"twitter:card\" content=\"summary_large_image\">";
  }
  if (!video.empty()) {
    h += "<meta property=\"og:type\" content=\"video.other\">";
    h += "<meta property=\"og:video\" content=\"" + html_escape(video) + "\"><meta property=\"og:video:type\" content=\"video/mp4\">";
  }
  h += "<meta http-equiv=\"refresh\" content=\"0;url=" + html_escape(target) + "\">";
  h += "<link rel=\"icon\" href=\"/favicon.png\"></head><body><p><a href=\"" + html_escape(target) +
       "\">Open on Axiom</a></p></body></html>";
  res.set_header("Cache-Control", "public, max-age=300");
  res.set_content(h, "text/html; charset=utf-8");
}

}  // namespace

// ---------- background processing ----------
namespace {
// Allocated once and never destroyed: the worker threads wait on these until the process exits,
// and destroying a condition variable that threads are waiting on would hang shutdown.
std::mutex& g_qmu = *new std::mutex;
std::condition_variable& g_qcv = *new std::condition_variable;
std::deque<std::pair<int64_t, double>>& g_jobs = *new std::deque<std::pair<int64_t, double>>;  // video id, thumbnail time

void process_video(App& app, int64_t id, double thumb_at) {
  std::string file, duet_file, sound_file, status, caption;
  int64_t owner = 0;
  {
    Lock lk(app.db.mu);
    Stmt q(app.db,
           "SELECT v.file, v.user_id, v.status, v.caption, (SELECT file FROM videos d WHERE d.id = v.duet_of), "
           "(SELECT file FROM videos s WHERE s.id = v.sound_id) FROM videos v WHERE v.id = ?1 AND v.processing = 1");
    q.bi(1, id);
    if (!q.step()) return;
    file = q.t(0); owner = q.i(1); status = q.t(2); caption = q.t(3); duet_file = q.t(4); sound_file = q.t(5);
  }
  auto token = file.substr(0, file.rfind('.'));
  auto tmp = fs::path(app.cfg.tmp_dir()) / (token + ".upload");
  auto step = fs::path(app.cfg.tmp_dir()) / (token + ".step.mp4");
  auto media_dir = fs::path(app.cfg.media_dir());
  auto mp4 = media_dir / file, jpg = media_dir / (token + ".jpg");
  std::error_code ec;
  auto finish = [&](bool ok) {
    fs::remove(tmp, ec);
    fs::remove(step, ec);
    double len = ok ? media::duration(mp4.string()) : 0;
    Lock lk(app.db.mu);
    if (!ok) {
      fs::remove(mp4, ec);
      fs::remove(jpg, ec);
      Stmt(app.db, "UPDATE videos SET processing = 2 WHERE id = ?1").bi(1, id).run();
      return;
    }
    Stmt(app.db, "UPDATE videos SET processing = 0, poster = ?1, duration = ?2, kind = ?3, mime = 'video/mp4' WHERE id = ?4")
        .bt(1, fs::exists(jpg, ec) ? token + ".jpg" : "").bt(2, std::to_string(len))
        .bt(3, len >= 180 ? "video" : "short").bi(4, id).run();
  };
  if (!fs::exists(tmp, ec)) return finish(false);
  std::string source = tmp.string();
  if (!duet_file.empty()) {
    if (!media::duet((media_dir / duet_file).string(), tmp.string(), step.string())) return finish(false);
    source = step.string();
  }
  if (!media::transcode(source, mp4.string(), jpg.string(), thumb_at)) return finish(false);
  if (!sound_file.empty()) {
    auto with_sound = fs::path(app.cfg.tmp_dir()) / (token + ".sound.mp4");
    if (!media::replace_audio(mp4.string(), (media_dir / sound_file).string(), with_sound.string())) return finish(false);
    fs::rename(with_sound, mp4, ec);
  }
  finish(true);
  if (status == "published") notify_mentions(app, owner, caption, id);
}
}  // namespace

void enqueue_processing(App& app, int64_t video_id, double thumb_at) {
  (void)app;
  {
    std::lock_guard<std::mutex> lk(g_qmu);
    g_jobs.push_back({video_id, thumb_at});
  }
  g_qcv.notify_one();
}

// Two workers: at most two videos are converted at once, the rest wait their turn.
void start_processing(App& app) {
  for (int i = 0; i < 2; i++)
    std::thread([&app]() {
      for (;;) {
        std::pair<int64_t, double> job;
        {
          std::unique_lock<std::mutex> lk(g_qmu);
          g_qcv.wait(lk, [] { return !g_jobs.empty(); });
          job = g_jobs.front();
          g_jobs.pop_front();
        }
        try {
          process_video(app, job.first, job.second);
        } catch (const std::exception& e) {
          std::cerr << "[processing] video " << job.first << ": " << e.what() << std::endl;
        }
      }
    }).detach();
  // Anything left half-done when the server stopped gets another go.
  std::vector<int64_t> pending;
  {
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT id FROM videos WHERE processing = 1");
    while (q.step()) pending.push_back(q.i(0));
  }
  for (auto id : pending) enqueue_processing(app, id, 0.5);
}

void register_create_routes(httplib::Server& svr, App& app) {
  // Uploads stream straight to disk (up to max_upload_mb, 2 GB by default), so long videos never sit in memory.
  // With ffmpeg, the video is processed in the background and appears once it's ready.
  svr.Post("/api/videos", [&](const Request& req, Response& res, const httplib::ContentReader& reader) {
    // If we answer before reading the whole upload (not signed in, rate limited, too big...), the rest
    // of the file is still on the connection. Tell the client to close it, or those leftover bytes
    // would be read as the next request.
    struct CloseUnlessRead {
      Response& res;
      bool read = false;
      ~CloseUnlessRead() { if (!read) res.set_header("Connection", "close"); }
    } guard{res};
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!req.is_multipart_form_data()) return send_error(res, 400, "Attach a video file");
    if (app.limiter.blocked("upload:" + std::to_string(u->id), 20, 3600))
      return send_error(res, 429, "Upload limit reached (20 per hour)");
    auto token = crypto::random_token(18);
    auto tmp = fs::path(app.cfg.tmp_dir()) / (token + ".upload");
    std::ofstream out;
    std::map<std::string, std::string> fields;
    std::string cur, head;
    bool in_file = false, too_big = false, bad = false;
    std::size_t written = 0, max = app.cfg.max_upload_mb * 1024 * 1024;
    bool ok = reader(
        [&](const httplib::MultipartFormData& f) {
          cur = f.name;
          in_file = f.name == "file";
          if (in_file) {
            if (out.is_open()) { bad = true; return false; }
            out.open(tmp, std::ios::binary);
            return static_cast<bool>(out);
          }
          if (fields.size() > 20) { bad = true; return false; }
          fields[cur];
          return true;
        },
        [&](const char* d, std::size_t n) {
          if (in_file) {
            written += n;
            if (written > max) { too_big = true; return false; }
            if (head.size() < 64) head.append(d, std::min(n, 64 - head.size()));
            out.write(d, static_cast<std::streamsize>(n));
            return static_cast<bool>(out);
          }
          auto& f = fields[cur];
          if (f.size() + n > 16384) { bad = true; return false; }
          f.append(d, n);
          return true;
        });
    out.close();
    guard.read = ok && !too_big && !bad;
    std::error_code ec;
    auto fail = [&](int code, const std::string& msg) { fs::remove(tmp, ec); send_error(res, code, msg); };
    if (too_big) return fail(413, "Video is too large (max " + std::to_string(app.cfg.max_upload_mb) + " MB)");
    if (!ok || bad) return fail(400, "The upload was interrupted. Try again.");
    if (!written) return fail(400, "Attach a video file");
    auto container = media::sniff_video(head);
    if (container.empty()) return fail(415, "That file isn't a supported video. Use MP4, MOV, M4V, WebM or MKV.");
    auto field = [&](const char* k) { auto it = fields.find(k); return it == fields.end() ? std::string() : it->second; };

    // ---- options ----
    auto title = clean_text(field("title"), 100, false);
    auto caption = clean_text(field("caption"), 5000, true);
    auto comments_mode = field("comments_mode");
    if (comments_mode != "followers" && comments_mode != "off") comments_mode = "everyone";
    auto status = field("status");
    int64_t publish_at = to_id(field("publish_at"));
    if (status == "scheduled") {
      if (publish_at <= now_s() + 60) return fail(400, "Pick a time at least a few minutes from now");
      if (publish_at > now_s() + 60 * 86400) return fail(400, "You can schedule up to 60 days ahead");
    } else if (status != "draft") {
      status = "published";
      publish_at = 0;
    }
    json overlays;
    std::string err;
    if (!clean_overlays(field("overlays"), overlays, err)) return fail(400, err);
    double thumb_at = 0.5, hint = 0;
    try { if (!field("thumb_at").empty()) thumb_at = std::stod(field("thumb_at")); } catch (...) {}
    try { if (!field("duration").empty()) hint = std::stod(field("duration")); } catch (...) {}
    if (!std::isfinite(thumb_at) || thumb_at < 0) thumb_at = 0.5;
    if (!std::isfinite(hint) || hint < 0) hint = 0;

    int64_t sound_id = to_id(field("sound_id")), duet_of = to_id(field("duet_of"));
    std::string sound_name;
    if ((sound_id || duet_of) && !app.has_ffmpeg) return fail(400, "Sounds and duets need ffmpeg on the server (run: make deps)");
    if (sound_id) {
      if (!visible_video_owner(app, u->id, sound_id)) return fail(404, "That sound isn't available");
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT COALESCE(v.sound_id, v.id), v.sound_name, u.username FROM videos v JOIN users u ON u.id = v.user_id WHERE v.id = ?1");
      q.bi(1, sound_id);
      q.step();
      sound_id = q.i(0);  // always point at the original sound
      sound_name = q.t(1).empty() ? "Original sound · @" + q.t(2) : q.t(1);
    }
    if (duet_of && !visible_video_owner(app, u->id, duet_of)) return fail(404, "That video isn't available");
    app.limiter.hit("upload:" + std::to_string(u->id), 20, 3600);

    std::string name, mime = "video/mp4";
    if (app.has_ffmpeg) {
      name = token + ".mp4";
    } else {  // no ffmpeg: keep the file as it is
      name = token + (container == "mp4" ? ".mp4" : ".webm");
      mime = container == "mp4" ? "video/mp4" : "video/webm";
      fs::rename(tmp, fs::path(app.cfg.media_dir()) / name, ec);
      if (ec) return fail(500, "Could not save the file");
    }
    std::string kind = hint >= 180 ? "video" : "short";
    int64_t new_id;
    {
      Lock lk(app.db.mu);
      Stmt ins(app.db,
               "INSERT INTO videos (user_id, file, mime, caption, poster, created_at, status, publish_at, comments_mode, "
               "overlays, sound_id, sound_name, duet_of, duration, title, kind, processing) "
               "VALUES (?1, ?2, ?3, ?4, '', ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16)");
      ins.bi(1, u->id).bt(2, name).bt(3, mime).bt(4, caption)
          .bi(5, status == "scheduled" ? publish_at : now_s()).bt(6, status).bi(7, publish_at).bt(8, comments_mode)
          .bt(9, overlays.dump()).bt(11, sound_name).bt(13, std::to_string(hint)).bt(14, title).bt(15, kind)
          .bi(16, app.has_ffmpeg ? 1 : 0);
      if (sound_id) ins.bi(10, sound_id); else ins.bnull(10);
      if (duet_of) ins.bi(12, duet_of); else ins.bnull(12);
      ins.run();
      new_id = app.db.last_id();
    }
    if (app.has_ffmpeg) enqueue_processing(app, new_id, thumb_at);
    else if (status == "published") notify_mentions(app, u->id, caption, new_id);
    send_json(res, json{{"id", new_id}, {"status", status}, {"processing", app.has_ffmpeg}}, 201);
  });

  // Draft -> published / scheduled, or back to draft.
  svr.Post(R"(/api/videos/(\d+)/publish)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    json b;
    if (!parse_body(req, res, b)) return;
    auto id = to_id(req.matches[1]);
    auto status = str_field(b, "status");
    int64_t at = b.value("publish_at", int64_t(0));
    if (status != "published" && status != "draft" && status != "scheduled") return send_error(res, 400, "Unknown status");
    if (status == "scheduled" && (at <= now_s() + 60 || at > now_s() + 60 * 86400))
      return send_error(res, 400, "Pick a time between a few minutes and 60 days from now");
    std::string caption, old;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT user_id, caption, status FROM videos WHERE id = ?1");
      q.bi(1, id);
      if (!q.step() || q.i(0) != u->id) return send_error(res, 404, "Video not found");
      caption = q.t(1);
      old = q.t(2);
      // created_at becomes the publish time so it appears as new in feeds.
      Stmt(app.db, "UPDATE videos SET status = ?1, publish_at = ?2, created_at = ?3 WHERE id = ?4")
          .bt(1, status).bi(2, status == "scheduled" ? at : 0)
          .bi(3, status == "scheduled" ? at : now_s()).bi(4, id).run();
    }
    if (status == "published" && old != "published") notify_mentions(app, u->id, caption, id);
    send_json(res, json{{"ok", true}});
  });

  // Pick a new thumbnail from a moment in the video.
  svr.Post(R"(/api/videos/(\d+)/thumbnail)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!app.has_ffmpeg) return send_error(res, 400, "Choosing a thumbnail needs ffmpeg on the server (run: make deps)");
    json b;
    if (!parse_body(req, res, b)) return;
    double at = b.value("time", 0.0);
    if (!std::isfinite(at) || at < 0) at = 0;
    auto id = to_id(req.matches[1]);
    std::string file, old;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT user_id, file, poster FROM videos WHERE id = ?1");
      q.bi(1, id);
      if (!q.step() || q.i(0) != u->id) return send_error(res, 404, "Video not found");
      file = q.t(1);
      old = q.t(2);
    }
    auto name = crypto::random_token(18) + ".jpg";
    auto out = fs::path(app.cfg.media_dir()) / name;
    if (!media::poster_frame((fs::path(app.cfg.media_dir()) / file).string(), at, out.string()))
      return send_error(res, 422, "Couldn't grab that frame. Try a slightly earlier time.");
    {
      Lock lk(app.db.mu);
      Stmt(app.db, "UPDATE videos SET poster = ?1 WHERE id = ?2").bt(1, name).bi(2, id).run();
    }
    remove_media(app, old);
    send_json(res, json{{"poster", media_url(name)}});
  });

  // A sound and every video that uses it.
  svr.Get(R"(/api/sounds/(\d+))", [&](const Request& req, Response& res) {
    auto me = me_id(app, req);
    auto id = to_id(req.matches[1]);
    if (!visible_video_owner(app, me, id)) return send_error(res, 404, "Sound not found");
    std::string sql = kVideoSelect + "AND " + kPublished + " AND (v.id = ?2 OR v.sound_id = ?2) ORDER BY v.id = ?2 DESC, "
                      "v.id DESC LIMIT 100";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, me).bi(2, id);
    auto vids = video_list(q, me);
    std::string name;
    for (auto& v : vids)
      if (v["id"].get<int64_t>() == id) name = v["sound"]["name"];
    send_json(res, json{{"id", id}, {"name", name}, {"videos", vids}, {"uses", vids.size()}});
  });

  // ---------- share pages with link previews ----------
  svr.Get(R"(/v/(\d+))", [&](const Request& req, Response& res) {
    auto id = to_id(req.matches[1]);
    auto base = public_base(app, req);
    std::string target = "/#/v/" + std::to_string(id);
    std::string sql = kVideoSelect + "AND " + kPublished + " AND u.private = 0 AND v.id = ?2";
    Lock lk(app.db.mu);
    Stmt q(app.db, sql.c_str());
    q.bi(1, 0).bi(2, id);
    if (!q.step()) return share_page(res, "Axiom", "Watch short videos on Axiom.", base + "/logo.png", "", target);
    auto v = video_json(q, 0);
    std::string who = v["author"]["display_name"].get<std::string>() + " (@" + v["author"]["username"].get<std::string>() + ")";
    std::string cap = v["caption"].get<std::string>();
    share_page(res, who + " on Axiom", cap.empty() ? "Watch this video on Axiom." : cap,
               v["poster"].get<std::string>().empty() ? base + "/logo.png" : base + v["poster"].get<std::string>(),
               base + v["url"].get<std::string>(), target);
  });

  svr.Get(R"(/@([A-Za-z0-9_.]{1,24}))", [&](const Request& req, Response& res) {
    auto base = public_base(app, req);
    std::string uname = req.matches[1];
    std::string target = "/#/@" + uname;
    Lock lk(app.db.mu);
    Stmt q(app.db, "SELECT display_name, bio, avatar FROM users WHERE username = ?1 AND banned = 0");
    q.bt(1, uname);
    if (!q.step()) return share_page(res, "Axiom", "Watch short videos on Axiom.", base + "/logo.png", "", target);
    share_page(res, q.t(0) + " (@" + uname + ") on Axiom", q.t(1).empty() ? "See their videos on Axiom." : q.t(1),
               q.t(2).empty() ? base + "/logo.png" : base + media_url(q.t(2)), "", target);
  });
}

}  // namespace axiom
