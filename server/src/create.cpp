// Creating videos: upload (with drafts, scheduling, text overlays, sounds, duets, thumbnails),
// publishing, sound pages, and link-preview pages for sharing.
#include <cmath>
#include <filesystem>
#include <fstream>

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

std::string field(const Request& req, const char* name) {
  return req.has_file(name) ? req.get_file_value(name).content : "";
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

void register_create_routes(httplib::Server& svr, App& app) {
  svr.Post("/api/videos", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!req.is_multipart_form_data() || !req.has_file("file")) return send_error(res, 400, "Attach a video file");
    auto file = req.get_file_value("file");
    if (file.content.empty()) return send_error(res, 400, "The file is empty");
    if (file.content.size() > app.cfg.max_upload_mb * 1024 * 1024)
      return send_error(res, 413, "Video is too large (max " + std::to_string(app.cfg.max_upload_mb) + " MB)");
    auto kind = media::sniff_video(file.content);
    if (kind.empty()) return send_error(res, 415, "That file isn't a supported video. Use MP4, MOV, M4V, WebM or MKV.");

    // ---- options ----
    auto caption = clean_text(field(req, "caption"), 300, true);
    auto comments_mode = field(req, "comments_mode");
    if (comments_mode != "followers" && comments_mode != "off") comments_mode = "everyone";
    auto status = field(req, "status");
    int64_t publish_at = to_id(field(req, "publish_at"));
    if (status == "scheduled") {
      if (publish_at <= now_s() + 60) return send_error(res, 400, "Pick a time at least a few minutes from now");
      if (publish_at > now_s() + 60 * 86400) return send_error(res, 400, "You can schedule up to 60 days ahead");
    } else if (status != "draft") {
      status = "published";
      publish_at = 0;
    }
    json overlays;
    std::string err;
    if (!clean_overlays(field(req, "overlays"), overlays, err)) return send_error(res, 400, err);
    double thumb_at = 0.5;
    try { if (req.has_file("thumb_at")) thumb_at = std::stod(field(req, "thumb_at")); } catch (...) {}
    if (!std::isfinite(thumb_at) || thumb_at < 0) thumb_at = 0.5;

    // Sound and duet sources must be videos the uploader is allowed to see.
    int64_t sound_id = to_id(field(req, "sound_id")), duet_of = to_id(field(req, "duet_of"));
    std::string sound_file, sound_name, duet_file;
    if ((sound_id || duet_of) && !app.has_ffmpeg)
      return send_error(res, 400, "Sounds and duets need ffmpeg on the server (run: make deps)");
    if (sound_id) {
      if (!visible_video_owner(app, u->id, sound_id)) return send_error(res, 404, "That sound isn't available");
      Lock lk(app.db.mu);
      Stmt q(app.db,
             "SELECT v.file, COALESCE(v.sound_id, v.id), v.sound_name, u.username FROM videos v "
             "JOIN users u ON u.id = v.user_id WHERE v.id = ?1");
      q.bi(1, sound_id);
      q.step();
      sound_file = q.t(0);
      sound_id = q.i(1);  // always point at the original sound
      sound_name = q.t(2).empty() ? "Original sound · @" + q.t(3) : q.t(2);
    }
    if (duet_of) {
      if (!visible_video_owner(app, u->id, duet_of)) return send_error(res, 404, "That video isn't available");
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT file FROM videos WHERE id = ?1");
      q.bi(1, duet_of);
      q.step();
      duet_file = q.t(0);
    }
    if (!app.limiter.hit("upload:" + std::to_string(u->id), 20, 3600))
      return send_error(res, 429, "Upload limit reached (20 per hour)");

    auto id = crypto::random_token(18);
    std::string name, poster, mime;
    double length = 0;
    std::error_code ec;
    if (app.has_ffmpeg) {
      if (app.transcoding.fetch_add(1) >= 2) {
        app.transcoding--;
        return send_error(res, 503, "The server is busy processing other videos. Try again in a minute.");
      }
      struct Done { std::atomic<int>& n; ~Done() { n--; } } done{app.transcoding};
      auto tmp = fs::path(app.cfg.tmp_dir()) / (id + ".upload");
      auto tmp2 = fs::path(app.cfg.tmp_dir()) / (id + ".step.mp4");
      {
        std::ofstream out(tmp, std::ios::binary);
        out.write(file.content.data(), static_cast<std::streamsize>(file.content.size()));
      }
      auto media_dir = fs::path(app.cfg.media_dir());
      auto mp4 = media_dir / (id + ".mp4"), jpg = media_dir / (id + ".jpg");
      std::string source = tmp.string();
      if (!duet_file.empty()) {
        if (!media::duet((media_dir / duet_file).string(), tmp.string(), tmp2.string())) {
          fs::remove(tmp, ec);
          return send_error(res, 422, "We couldn't make the duet. Try a different video.");
        }
        source = tmp2.string();
      }
      bool ok = media::transcode(source, mp4.string(), jpg.string(), thumb_at);
      fs::remove(tmp, ec);
      fs::remove(tmp2, ec);
      if (!ok) return send_error(res, 422, "We couldn't process that video. Try exporting it as MP4 and upload again.");
      if (!sound_file.empty()) {
        auto with_sound = fs::path(app.cfg.tmp_dir()) / (id + ".sound.mp4");
        if (!media::replace_audio(mp4.string(), (media_dir / sound_file).string(), with_sound.string())) {
          fs::remove(mp4, ec);
          fs::remove(jpg, ec);
          return send_error(res, 422, "That sound couldn't be added (the original may have no audio)");
        }
        fs::rename(with_sound, mp4, ec);
      }
      name = id + ".mp4";
      mime = "video/mp4";
      if (fs::exists(jpg, ec)) poster = id + ".jpg";
      length = media::duration(mp4.string());
    } else {
      name = id + (kind == "mp4" ? ".mp4" : ".webm");
      mime = kind == "mp4" ? "video/mp4" : "video/webm";
      std::ofstream out(fs::path(app.cfg.media_dir()) / name, std::ios::binary);
      out.write(file.content.data(), static_cast<std::streamsize>(file.content.size()));
      if (!out) return send_error(res, 500, "Could not save the file");
    }
    int64_t new_id;
    try {
      Lock lk(app.db.mu);
      Stmt ins(app.db,
               "INSERT INTO videos (user_id, file, mime, caption, poster, created_at, status, publish_at, comments_mode, "
               "overlays, sound_id, sound_name, duet_of, duration) "
               "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14)");
      ins.bi(1, u->id).bt(2, name).bt(3, mime).bt(4, caption).bt(5, poster)
          .bi(6, status == "scheduled" ? publish_at : now_s()).bt(7, status).bi(8, publish_at).bt(9, comments_mode)
          .bt(10, overlays.dump()).bt(12, sound_name).bt(14, std::to_string(length));
      if (sound_id) ins.bi(11, sound_id); else ins.bnull(11);
      if (duet_of) ins.bi(13, duet_of); else ins.bnull(13);
      ins.run();
      new_id = app.db.last_id();
    } catch (...) {
      remove_media(app, name);
      remove_media(app, poster);
      throw;
    }
    if (status == "published") notify_mentions(app, u->id, caption, new_id);
    send_json(res, json{{"id", new_id}, {"status", status}}, 201);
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
