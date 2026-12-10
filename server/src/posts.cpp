// Channel posts: text updates with up to 4 images. Same privacy rules as videos
// (private accounts, blocks), images checked and cleaned like profile photos.
#include <filesystem>
#include <fstream>
#include <vector>

#include "app.hpp"
#include "crypto.hpp"
#include "media.hpp"
#include "video_sql.hpp"

namespace axiom {
namespace fs = std::filesystem;

namespace {

constexpr int kMaxImages = 4;
constexpr std::size_t kMaxImageMb = 8;

// Can `me` see `owner`'s content (public, self, or accepted follower; no blocks)?
bool can_see(App& app, int64_t me, int64_t owner) {
  Lock lk(app.db.mu);
  std::string sql = std::string("SELECT 1 FROM users u WHERE u.id = ?2 AND u.banned = 0 AND ") + kCanSeeAuthor;
  Stmt q(app.db, sql.c_str());
  q.bi(1, me).bi(2, owner);
  return q.step();
}

}  // namespace

// Posts matching `where` (?1 = viewer, ?2 = arg) that the viewer may see, newest first.
json post_list(App& app, const std::string& where, int64_t me, int64_t arg, bool admin, int limit) {
  std::string sql =
      std::string("SELECT p.id, p.body, p.created_at, u.id, u.username, u.display_name, u.avatar, u.verified, "
                  "(SELECT COUNT(*) FROM post_likes l WHERE l.post_id = p.id), "
                  "EXISTS(SELECT 1 FROM post_likes l WHERE l.post_id = p.id AND l.user_id = ?1), "
                  "(SELECT COUNT(*) FROM post_comments c WHERE c.post_id = p.id), "
                  "(SELECT COUNT(*) FROM reposts r WHERE r.post_id = p.id), "
                  "EXISTS(SELECT 1 FROM reposts r WHERE r.post_id = p.id AND r.user_id = ?1), "
                  "(SELECT options FROM post_polls WHERE post_id = p.id), "
                  "(SELECT option FROM poll_votes WHERE post_id = p.id AND user_id = ?1) "
                  "FROM posts p JOIN users u ON u.id = p.user_id WHERE u.banned = 0 AND ") +
      kCanSeeAuthor + "AND " + where + " ORDER BY p.id DESC LIMIT " + std::to_string(limit);
  Lock lk(app.db.mu);
  Stmt q(app.db, sql.c_str());
  q.bi(1, me).bi(2, arg);
  json arr = json::array();
  while (q.step()) {
    json p{{"id", q.i(0)}, {"body", q.t(1)}, {"created_at", q.i(2)},
           {"author", {{"username", q.t(4)}, {"display_name", q.t(5)}, {"avatar", media_url(q.t(6))}, {"verified", q.t(7)}}},
           {"likes", q.i(8)}, {"liked", q.i(9) != 0}, {"mine", q.i(3) == me},
           {"can_delete", me && (q.i(3) == me || admin)}, {"images", json::array()},
           {"comments", q.i(10)}, {"reposts", q.i(11)}, {"reposted", q.i(12) != 0}, {"poll", nullptr}};
    if (!q.is_null(13)) {  // poll: counts are shown once you've voted (and always to the author)
      json opts = json::parse(q.t(13), nullptr, false);
      int64_t voted = q.is_null(14) ? -1 : q.i(14);
      bool show = voted >= 0 || q.i(3) == me;
      json poll{{"options", json::array()}, {"voted", voted}, {"total", 0}, {"show_results", show}};
      std::vector<int64_t> counts(opts.is_array() ? opts.size() : 0, 0);
      Stmt v(app.db, "SELECT option, COUNT(*) FROM poll_votes WHERE post_id = ?1 GROUP BY option");
      v.bi(1, q.i(0));
      int64_t total = 0;
      while (v.step())
        if (v.i(0) >= 0 && v.i(0) < static_cast<int64_t>(counts.size())) { counts[v.i(0)] = v.i(1); total += v.i(1); }
      for (std::size_t i = 0; i < counts.size(); i++)
        poll["options"].push_back({{"text", opts[i]}, {"votes", show ? counts[i] : 0}});
      poll["total"] = total;
      p["poll"] = poll;
    }
    Stmt im(app.db, "SELECT file FROM post_images WHERE post_id = ?1 ORDER BY position");
    im.bi(1, q.i(0));
    while (im.step()) p["images"].push_back(media_url(im.t(0)));
    arr.push_back(p);
  }
  return arr;
}

void register_post_routes(httplib::Server& svr, App& app) {
  svr.Get(R"(/api/users/([A-Za-z0-9_.]{1,24})/posts)", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    int64_t me = u ? u->id : 0;
    int64_t owner = 0;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT id FROM users WHERE username = ?1 AND banned = 0");
      q.bt(1, std::string(req.matches[1]));
      if (!q.step()) return send_error(res, 404, "User not found");
      owner = q.i(0);
    }
    if (!can_see(app, me, owner)) return send_json(res, json{{"posts", json::array()}, {"locked", true}});
    send_json(res, json{{"posts", post_list(app, "p.user_id = ?2", me, owner, u && u->admin(), 100)}});
  });

  svr.Get(R"(/api/posts/(\d+))", [&](const Request& req, Response& res) {
    auto u = current_user(app, req);
    auto list = post_list(app, "p.id = ?2", u ? u->id : 0, to_id(req.matches[1]), u && u->admin(), 1);
    if (list.empty()) return send_error(res, 404, "Post not found");
    send_json(res, list[0]);
  });

  svr.Post("/api/posts", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    if (!req.is_multipart_form_data()) return send_error(res, 400, "Expected a form upload");
    auto body = req.has_file("body") ? clean_text(req.get_file_value("body").content, 1000, true) : "";

    // Check every image before saving any of them.
    std::vector<std::pair<std::string, std::string>> images;  // cleaned bytes, extension
    for (int i = 0; i < 10; i++) {
      auto key = "image" + std::to_string(i);
      if (!req.has_file(key)) continue;
      if (static_cast<int>(images.size()) >= kMaxImages) return send_error(res, 400, "Up to 4 images per post");
      auto f = req.get_file_value(key);
      if (f.content.size() > kMaxImageMb * 1024 * 1024)
        return send_error(res, 413, "Each image must be under " + std::to_string(kMaxImageMb) + " MB");
      auto kind = media::sniff_image(f.content);
      if (kind.empty()) return send_error(res, 415, "Images must be JPEG or PNG");
      unsigned w = 0, h = 0;
      if (kind == "png" && (!media::png_size(f.content, w, h) || w > 8000 || h > 8000))
        return send_error(res, 400, "That image is too large");
      std::string clean;
      if (!media::strip_image_metadata(f.content, kind, clean)) return send_error(res, 400, "One of the images looks damaged");
      images.push_back({clean, kind});
    }
    json poll = json::array();
    if (req.has_file("poll")) {
      auto in = json::parse(req.get_file_value("poll").content, nullptr, false);
      if (!in.is_array()) return send_error(res, 400, "Poll options are malformed");
      for (auto& o : in)
        if (o.is_string()) {
          auto t = clean_text(o.get<std::string>(), 60, false);
          if (!t.empty()) poll.push_back(t);
        }
      if (poll.size() == 1 || poll.size() > 4) return send_error(res, 400, "A poll needs 2 to 4 options");
    }
    if (body.empty() && images.empty()) return send_error(res, 400, "Write something or add an image");
    if (!poll.empty() && body.empty()) return send_error(res, 400, "Add a question for your poll");
    if (!app.limiter.hit("post:" + std::to_string(u->id), 30, 3600))
      return send_error(res, 429, "You've posted a lot this hour. Try again later.");

    std::vector<std::string> saved;
    for (auto& [bytes, ext] : images) {
      auto name = crypto::random_token(18) + "." + ext;
      std::ofstream out(fs::path(app.cfg.media_dir()) / name, std::ios::binary);
      out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
      if (!out) {
        for (auto& s : saved) remove_media(app, s);
        return send_error(res, 500, "Could not save the image");
      }
      saved.push_back(name);
    }
    int64_t id;
    {
      Lock lk(app.db.mu);
      Stmt(app.db, "INSERT INTO posts (user_id, body, created_at) VALUES (?1, ?2, ?3)")
          .bi(1, u->id).bt(2, body).bi(3, now_s()).run();
      id = app.db.last_id();
      if (!poll.empty())
        Stmt(app.db, "INSERT INTO post_polls (post_id, options) VALUES (?1, ?2)").bi(1, id).bt(2, poll.dump()).run();
      for (std::size_t i = 0; i < saved.size(); i++)
        Stmt(app.db, "INSERT INTO post_images (post_id, file, position) VALUES (?1, ?2, ?3)")
            .bi(1, id).bt(2, saved[i]).bi(3, static_cast<int64_t>(i)).run();
    }
    if (!body.empty()) notify_mentions(app, u->id, body, 0);
    send_json(res, json{{"id", id}}, 201);
  });

  svr.Delete(R"(/api/posts/(\d+))", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    std::vector<std::string> files;
    int64_t owner;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT user_id FROM posts WHERE id = ?1");
      q.bi(1, id);
      if (!q.step()) return send_error(res, 404, "Post not found");
      owner = q.i(0);
      if (owner != u->id && !u->admin()) return send_error(res, 403, "You can only delete your own posts");
      Stmt f(app.db, "SELECT file FROM post_images WHERE post_id = ?1");
      f.bi(1, id);
      while (f.step()) files.push_back(f.t(0));
      Stmt(app.db, "DELETE FROM posts WHERE id = ?1").bi(1, id).run();
    }
    for (auto& f : files) remove_media(app, f);
    if (owner != u->id) audit(app, u->id, "delete_post", "post " + std::to_string(id));
    send_json(res, json{{"ok", true}});
  });

  svr.Post(R"(/api/posts/(\d+)/like)", [&](const Request& req, Response& res) {
    auto u = require_user(app, req, res);
    if (!u) return;
    auto id = to_id(req.matches[1]);
    int64_t owner = 0;
    std::string body;
    {
      Lock lk(app.db.mu);
      Stmt q(app.db, "SELECT user_id, body FROM posts WHERE id = ?1");
      q.bi(1, id);
      if (!q.step()) return send_error(res, 404, "Post not found");
      owner = q.i(0);
      body = q.t(1);
    }
    if (!can_see(app, u->id, owner)) return send_error(res, 404, "Post not found");
    Lock lk(app.db.mu);
    Stmt(app.db, "DELETE FROM post_likes WHERE user_id = ?1 AND post_id = ?2").bi(1, u->id).bi(2, id).run();
    bool liked = app.db.changes() == 0;
    if (liked) {
      Stmt(app.db, "INSERT INTO post_likes (user_id, post_id, created_at) VALUES (?1, ?2, ?3)")
          .bi(1, u->id).bi(2, id).bi(3, now_s()).run();
      notify(app, owner, u->id, "post_like", 0, body.empty() ? "(image post)" : body);
    }
    Stmt c(app.db, "SELECT COUNT(*) FROM post_likes WHERE post_id = ?1");
    c.bi(1, id);
    c.step();
    send_json(res, json{{"liked", liked}, {"likes", c.i(0)}});
  });
}

}  // namespace axiom
