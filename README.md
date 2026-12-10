# Axiom

A video website for desktop browsers that does both: long videos with a YouTube-style watch page, and Shorts in a full-height TikTok-style feed. Anything **3:00 or longer is a Video**; anything **2:59 or shorter is a Short**. People sign up, upload, like, comment, follow creators, post updates and polls, share 24-hour stories, message each other, and remix Shorts with sounds and duets. Creators get a studio with analytics. Admins moderate everything from a built-in admin panel.

![Home: stories, a grid of long videos with durations, and a Shorts shelf](docs/home.png)

| Watch page | Shorts |
|---|---|
| ![Long video with chapters, Up next and autoplay](docs/watch.png) | ![A Short playing with its colours glowing around it](docs/feed.png) |

| Your Channel | Discover |
|---|---|
| ![Your Channel page with banner, photo and checkmark](docs/channel.png) | ![Discover page with trending tags](docs/discover.png) |
| **Studio** | **Admin** |
| ![Creator analytics with charts](docs/studio.png) | ![Admin user management](docs/admin.png) |

## Features

**Videos and Shorts**
- **Automatic split:** the server measures every upload. 3 minutes or longer becomes a Video, shorter becomes a Short.
- **Home:** a grid of long videos (ranked like For You) with a Shorts shelf and stories at the top.
- **Watch page for long videos:**
  - 16:9 player with title, channel row, likes, reposts, share, save and a description that expands.
  - **Chapters** from timestamp lines in the description ("0:00 Intro", "2:15 Setup"), with the current one highlighted.
  - Timestamps in descriptions and comments jump the video.
  - **Resume:** it remembers where you stopped.
  - **Up next** list, with **autoplay** and a 5-second countdown you can cancel.
  - **Theater mode** (T), plus YouTube-style keys: K/Space, J/L, arrows, 0–9, F, M, Shift+N.
- **Shorts:** the vertical full-height feed. Click to pause, double-click to like, arrows or J/K to move.
- **Big uploads:** up to 2 GB and 1 hour. The upload streams to disk and is converted in the background, so you can keep browsing; a "Processing…" page updates by itself.
- **Custom thumbnails:** pick a frame or upload your own image.

**Watching**
- **Feeds:** a For You feed ranked by likes, comments, watch time, freshness and who you follow. The Following page has Videos, Shorts and Posts tabs.
- **History:** every video you watch, with a progress bar on long videos. Remove one, clear everything, or pause history.
- **Keyboard:** press **?** anywhere for the shortcut list, and **/** to search.
- **Ambient glow:** each video's colours glow around it.
- **Discover:** trending hashtags, and search across creators, captions and sounds.
- **Saving:** a private Saved tab, plus playlists anyone can view.

**Creating**
- **Upload studio:**
  - Accepts MP4, MOV (phone videos), WebM and MKV.
  - Text that pops up on the video at times you choose.
  - Pick your thumbnail.
  - Post now, save as a draft, or schedule up to 60 days ahead.
  - Choose who can comment: everyone, followers only, or no one.
- **Sounds:** "Use this sound" puts another video's audio on yours, and each sound has a page listing every video that uses it.
- **Duets:** your video plays side by side with someone else's.
- **Pinning:** pin up to 3 videos to the top of your channel, and change a video's caption, comment setting or thumbnail later.
- **Studio:** views, new followers, likes and watch time over 7, 30 or 90 days. Each video shows its average watch time and how many people watched to the end.
- **Processing:** with ffmpeg installed, every upload is converted to a web-friendly MP4, and location and camera details are removed.

**Social**
- **Comments:** threaded replies, comment likes, a "Creator" label on the video owner's comments, and @mentions that notify people.
- **Direct messages:** share videos in chat. People you don't follow arrive as message requests, limited to 3 messages until you accept.
- **Inbox:** likes, comments, replies, mentions, comment likes, reposts, post comments, new followers and follow requests.
- **Link previews:** links to videos and channels (`/v/123`, `/@name`) show a thumbnail preview in Discord, iMessage and similar apps.
- **Your Channel:** profile photo and banner (cropped in the browser), bio, website, location and a channel colour.
- **Posts:** a Posts tab on every channel for text updates with up to 4 images. Images open full size. Photos are resized in the browser and stripped of location data.
  - **Polls** with 2–4 options. Results show after you vote, and you can change your vote.
  - **Comments** on posts, with replies, comment likes and @mentions.
- **Reposts:** repost videos and posts to a Reposts tab on your channel. People who can't see the original still can't see it through a repost.
- **Stories:** photo or video (up to 60 s) stories that disappear after 24 hours. Followers see a blue ring until they've watched; you can see who viewed yours.
- **Status dot:** like Discord, channel photos show a green dot when someone is online, a yellow moon when they're idle (5 minutes without using the mouse or keyboard, unless a video is playing) and a grey ring when they're offline. Click your own dot to pick Online, Idle or Appear offline. Private accounts only show it to approved followers.
- **Channel tabs:** Videos, Shorts, Posts, Playlists, Reposts, plus Liked and Saved on your own channel.
- **Verification:** a **blue** checkmark means a verified personal account, and a **gold** checkmark means a verified business account. Users request one, and admins approve it.

**Safety & privacy**
- **Private accounts:** you approve each follower before they can see anything.
- **Blocking:** removes the person both ways. Neither of you sees the other's videos, comments or messages.
- **Muting:** hides someone from your feed without blocking them.
- **Hidden words:** comments containing words you choose are hidden from everyone except the person who wrote them.
- **Two-factor sign-in:** uses an authenticator app (QR code setup) and gives you 8 one-time recovery codes.
- **Email:** email confirmation and "forgot password" links. Without an email service, they're printed in the terminal.
- **Your devices:** see every device you're signed in on and sign any of them out. You can also delete your account.
- **Under the hood:** scrypt passwords, hashed session tokens, CSRF protection, rate limits and a strict CSP. See [SECURITY.md](SECURITY.md).

**Running the site**
- **Owner account:** `@marigold` is permanently the site owner (see below).
- **Admin panel:**
  - Overview and analytics charts (sign-ups, uploads, views, sign-ins, top creators)
  - Users: roles, checkmarks, suspensions
  - Verification requests
  - Reports
  - All videos
  - A site-wide **announcement banner**
  - An audit log of every admin action

## Tech stack

| Part | Language / tool |
|---|---|
| Server | **C++17**, using [cpp-httplib](https://github.com/yhirose/cpp-httplib) and [nlohmann/json](https://github.com/nlohmann/json) (vendored in `third_party/`) |
| Database | **SQLite** (schema in `server/sql/schema.sql`) |
| Crypto | **OpenSSL** (scrypt, SHA-256, HMAC for two-factor codes, secure random) |
| Email | **libcurl** over SMTP (any provider) |
| Website | **HTML, CSS, JavaScript**, with no framework and no build step |
| Tests | **Python**: `tests/test_api.py` and `tests/test_features.py`, 231 checks |
| Build & deploy | **CMake**, **Docker**, **Caddy** (automatic HTTPS), **GitHub Actions** |

## Quick start (local)

```bash
make deps     # once: installs the compiler, libraries and ffmpeg (Ubuntu, Debian, Codespaces or macOS)
make run      # builds and starts the site at http://localhost:8080
```

Run `make` on its own to list every command. In GitHub Codespaces, open the **Ports** tab and click the globe icon next to port 8080. New Codespaces install everything automatically from `.devcontainer/`.

### The owner account (@marigold)

`@marigold` is the site owner. It is always an admin: other admins can't demote, suspend or delete it, and the server restores its admin role every time it starts.

So that nobody else can grab the name first, the username is **reserved** until it's claimed. When the server starts and `marigold` doesn't exist yet, it prints a one-time setup code in the terminal:

```
  The owner username @marigold is reserved and not registered yet.
  To claim it, sign up as "marigold" and enter this setup code:

      la7XW3OqtFKVjBws
```

Sign up as `marigold`. The form asks for the code; paste it in. If `marigold` already exists in your database, it just becomes the permanent admin. To use a different owner name, pass `--owner NAME` or set `AXIOM_OWNER`.

To make other people admins, use **Admin → Users**, or run `make admin NAME=username` in a second terminal.

Reload the page and the **Admin** item appears in the sidebar.

If you want sample content while developing, and you have ffmpeg installed, run `make seed` while the site is running. It creates six demo accounts with generated videos.

## Put it on the internet

**[docs/GOING-LIVE.md](docs/GOING-LIVE.md)** walks you through every step: domain, server, HTTPS, email, backups and updates. In short:

```bash
# on an Ubuntu server with Docker, DNS pointing at it, and AXIOM_DOMAIN=... in a .env file
docker compose up -d --build
docker compose logs axiom    # shows the owner setup code for @marigold
```

## Configuration

| Flag | Environment variable | Default | Meaning |
|---|---|---|---|
| `--port` | `AXIOM_PORT` | `8080` | Port to listen on |
| `--host` | `AXIOM_HOST` | `0.0.0.0` | Address to bind |
| `--data` | `AXIOM_DATA_DIR` | `data` | Database and uploaded videos |
| `--web` | `AXIOM_WEB_DIR` | `web` | Website files |
| `--secure-cookies` | `AXIOM_SECURE_COOKIES=1` | off | Turn on for HTTPS: Secure cookies and HSTS |
| `--trust-proxy` | `AXIOM_TRUST_PROXY=1` | off | Use `X-Forwarded-For` from a reverse proxy |
| `--max-upload-mb` | `AXIOM_MAX_UPLOAD_MB` | `2048` | Largest video allowed (2 GB) |
| `--owner` | `AXIOM_OWNER` | `marigold` | The permanent admin account |
| | `AXIOM_PUBLIC_URL` | from the request | Your site's address, used in email links and previews |
| | `AXIOM_SMTP_URL` | none | Email server, e.g. `smtps://smtp.resend.com:465`. Without it, emails print in the terminal |
| | `AXIOM_SMTP_USER` / `AXIOM_SMTP_PASS` | none | Email server login |
| | `AXIOM_MAIL_FROM` | `Axiom <no-reply@localhost>` | Sender shown on emails |

## Tests

```bash
make test     # starts throwaway servers and runs all 299 checks
```

GitHub Actions runs the build, these tests and a Docker build on every push and pull request.

## Project layout

```
server/src/      C++ server
  main.cpp         start-up, config, database upgrades
  app.cpp          sign-up, sign-in, sessions, shared helpers
  api.cpp          feed ranking, videos, likes, saves, comments, follows, profiles, search
  create.cpp       streaming uploads, background processing queue, drafts, scheduling, sounds, duets, link previews
  social.cpp       private accounts, follow requests, blocking, muting, word filter, playlists
  messages.cpp     direct messages and message requests
  security.cpp     email verification, password reset, two-factor sign-in
  insights.cpp     creator and admin analytics, announcement banner
  posts.cpp        channel posts with images and polls
  extra.cpp        watch history, Up next, reposts, stories, comments on posts, custom thumbnails
  account.cpp      notifications, channel customization, devices, account deletion
  admin.cpp        admin panel API
  media.cpp        ffmpeg video processing, image metadata stripping
  mail.cpp         sending email over SMTP
  crypto.cpp       scrypt, SHA-256, TOTP, secure random
server/sql/      Database schema (built into the binary)
web/             index.html, style.css, logo and checkmark images, fonts/, vendor/ (QR codes)
  js/              core.js, player.js (Shorts), longform.js (Home, watch page, history, stories),
                   pages.js, studio.js, posts.js, admin.js, app.js (router)
tests/           API, security and feature tests, sample videos
docs/            GOING-LIVE.md, screenshots
scripts/         dev.sh (build and run), seed_demo.py (demo content)
deploy/          Caddyfile for HTTPS
third_party/     cpp-httplib and nlohmann/json headers
```

## API overview

All endpoints are under `/api` and speak JSON. Anything that changes data needs the session cookie and the `X-CSRF-Token` header (from `GET /api/auth/me`).

- **Auth:** `POST /auth/signup`, `/auth/login`, `/auth/2fa`, `/auth/logout`, `/auth/password`, `/auth/forgot`, `/auth/reset`, `/auth/verify`, `/auth/verify/send`; `GET /auth/me`
- **Feed & videos:**
  - `GET /feed?mode=foryou|following&kind=short|video&limit=&cursor=`, `GET /videos/:id`, `PUT /videos/:id` (`title`, `caption`, `comments_mode`, `pinned`), `DELETE /videos/:id`
  - `POST /videos` (multipart: `title`, `caption`, `duration`, `status`, `publish_at`, `overlays`, `comments_mode`, `thumb_at`, `sound_id`, `duet_of`, then `file`). Returns `processing: true` while it converts; poll `GET /videos/:id` until `processing` is `0` (`2` means it failed)
  - `POST /videos/:id/like`, `/save`, `/view`, `/watch`, `/report`, `/publish`, `/thumbnail`, `/thumbnail-image`, `/repost`, `/progress`
  - `GET /videos/:id/next` (Up next)
- **Presence:** `POST /me/heartbeat` (`idle`, `offline`), `PUT /me/presence` (`mode`: `auto`, `idle`, `invisible`); profiles include `presence`
- **History:** `GET`/`DELETE /me/history`, `DELETE /me/history/:id`, `PUT /me/history/pause`
- **Stories:** `GET`/`POST /stories`, `POST /stories/:id/view`, `GET /stories/:id/viewers`, `DELETE /stories/:id`
  - `GET /sounds/:id`
- **Comments:** `GET`/`POST /videos/:id/comments`, `POST /comments/:id/like`, `DELETE /comments/:id`
- **People:**
  - `GET /users/:username`
  - `POST /users/:username/follow`, `/block`, `/mute`
  - `GET /me/requests`, `POST /me/requests/:username`, `PUT /me/privacy`, `GET /me/blocked`
- **Posts:** `GET /users/:username/posts`, `GET /feed/posts?before=`, `GET /posts/:id`, `POST /posts` (multipart: `body`, `image0`–`image3`, `poll` as a JSON list), `POST /posts/:id/like`, `/vote`, `/repost`, `DELETE /posts/:id`
  - Comments: `GET`/`POST /posts/:id/comments`, `POST /post-comments/:id/like`, `DELETE /post-comments/:id`
- **Reposts:** `GET /users/:username/reposts`
- **Collections:** `GET /me/liked`, `/me/saved`, `/me/playlists`, `/users/:username/playlists`; `POST`/`GET`/`PUT`/`DELETE /playlists[/:id]`, `POST /playlists/:id/items`
- **Messages:** `GET /messages`, `GET`/`POST`/`DELETE /messages/:username`, `POST /messages/:username/accept`
- **Channel & account:**
  - `GET /me/profile`, `PUT /me`
  - `POST`/`DELETE /me/avatar`, `POST`/`DELETE /me/banner`, `POST`/`DELETE /me/verification`
  - `POST /me/2fa/setup`, `/me/2fa/enable`, `/me/2fa/disable`
  - `GET /me/sessions`, `POST /me/sessions/revoke`, `POST /me/delete`
  - `GET /notifications`, `POST /notifications/seen`, `GET /me/analytics`
- **Discover:** `GET /search?q=`, `GET /trending`, `GET /announcement`
- **Admin:** `GET /admin/stats`, `/admin/analytics`, `/admin/users`, `/admin/reports`, `/admin/videos`, `/admin/verifications`, `/admin/audit`; `POST /admin/users/:id/ban`, `/role`, `/verified`, `/admin/reports/:id`, `/admin/verifications/:id`; `PUT /admin/announcement`
- **Share pages (not under /api):** `GET /v/:id`, `GET /@:username` serve link-preview tags and send people to the app.

## Not built yet

- Live streaming and video editing (trimming, filters)
- Push notifications on phones (there's no mobile app)
- Running more than one server, which needs shared rate limits and object storage for videos

## License

MIT. See [LICENSE](LICENSE).
