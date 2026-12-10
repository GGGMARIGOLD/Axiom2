// Shared SQL fragments and helpers for anything that lists videos.
// In every fragment, ?1 is the viewer's user id (0 when signed out).
#pragma once
#include <string>
#include <vector>

#include "app.hpp"

namespace axiom {

// A draft is never public; a scheduled video becomes public at its publish time.
// Videos still being processed (or that failed) are only visible to their owner.
constexpr const char* kPublished =
    "(v.processing = 0 AND (v.status = 'published' OR (v.status = 'scheduled' AND v.publish_at <= "
    "CAST(strftime('%s','now') AS INTEGER))))";

// Private accounts are visible to themselves and accepted followers; blocks hide both ways.
constexpr const char* kCanSeeAuthor =
    "(u.private = 0 OR u.id = ?1 OR EXISTS(SELECT 1 FROM follows f2 WHERE f2.follower_id = ?1 "
    "AND f2.followee_id = u.id AND f2.status = 'accepted')) "
    "AND NOT EXISTS(SELECT 1 FROM blocks b WHERE (b.blocker_id = ?1 AND b.blocked_id = u.id) "
    "OR (b.blocker_id = u.id AND b.blocked_id = ?1)) ";

// Muted accounts are left out of feeds and search (but their channel still opens).
constexpr const char* kNotMuted = "NOT EXISTS(SELECT 1 FROM mutes m WHERE m.muter_id = ?1 AND m.muted_id = u.id) ";

// Column order is relied on by video_json().
#define AXIOM_VIDEO_COLUMNS                                                                                    \
  "SELECT v.id, v.file, v.caption, v.created_at, v.views, u.username, u.display_name, "                        \
  "(SELECT COUNT(*) FROM likes l WHERE l.video_id = v.id), "                                                    \
  "(SELECT COUNT(*) FROM comments c WHERE c.video_id = v.id), "                                                 \
  "EXISTS(SELECT 1 FROM likes l WHERE l.video_id = v.id AND l.user_id = ?1), "                                  \
  "EXISTS(SELECT 1 FROM follows f WHERE f.follower_id = ?1 AND f.followee_id = u.id AND f.status = 'accepted'), " \
  "u.id, v.poster, u.avatar, u.verified, "                                                                      \
  "EXISTS(SELECT 1 FROM saves s WHERE s.video_id = v.id AND s.user_id = ?1), "                                  \
  "v.pinned, v.comments_mode, v.status, v.publish_at, v.overlays, v.sound_id, v.sound_name, v.duet_of, "      \
  "v.watch_seconds, v.completions, "                                                                            \
  "EXISTS(SELECT 1 FROM follows f WHERE f.follower_id = ?1 AND f.followee_id = u.id AND f.status = 'pending'), " \
  "v.duration, u.private, "                                                                                     \
  "(SELECT h.position FROM watch_history h WHERE h.user_id = ?1 AND h.video_id = v.id), "                       \
  "v.title, v.kind, v.processing, "                                                                            \
  "(SELECT COUNT(*) FROM reposts r WHERE r.video_id = v.id), "                                                  \
  "EXISTS(SELECT 1 FROM reposts r WHERE r.video_id = v.id AND r.user_id = ?1) "                                \
  "FROM videos v JOIN users u ON u.id = v.user_id WHERE u.banned = 0 AND "

inline const std::string kVideoSelect = std::string(AXIOM_VIDEO_COLUMNS) + kCanSeeAuthor;

json video_json(const Stmt& q, int64_t me);
json video_list(Stmt& q, int64_t me);
int64_t to_id(const std::string& s);
int64_t me_id(App& app, const Request& req);
std::string like_pattern(const std::string& s);
std::string lower(std::string s);
std::vector<std::string> split_words(const std::string& s);
int64_t visible_video_owner(App& app, int64_t me, int64_t video_id);
bool blocked_between(App& app, int64_t a, int64_t b);
// Notifies @mentioned people, skipping anyone in `skip` (who was already notified about the same thing).
void notify_mentions(App& app, int64_t actor, const std::string& text, int64_t video_id,
                     const std::vector<int64_t>& skip = {});

// "online", "idle" or "offline" for someone, as others see it (appear-offline shows as offline).
std::string presence_of(App& app, int64_t user_id);

json post_list(App& app, const std::string& where, int64_t me, int64_t arg, bool admin, int limit);

}  // namespace axiom
