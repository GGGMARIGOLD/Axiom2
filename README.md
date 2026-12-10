# Axiom

A short-video website in the style of TikTok, built for desktop browsers. People sign up, upload vertical videos, scroll a full-height feed, like, comment, follow creators, message each other, and remix videos with sounds and duets. Creators get a studio with analytics. Admins moderate everything from a built-in admin panel.

![A video playing with its colours glowing around it, and threaded comments beside it](docs/feed.png)

| Your Channel | Discover |
|---|---|
| ![Your Channel page with banner, photo and checkmark](docs/channel.png) | ![Discover page with trending tags](docs/discover.png) |
| **Studio** | **Admin** |
| ![Creator analytics with charts](docs/studio.png) | ![Admin user management](docs/admin.png) |

## Features

**Watching**
- **Feeds:** a For You feed ranked by likes, comments, watch time, freshness and who you follow, plus a Following feed.
- **Player:** volume, full screen and a seek bar. Click to pause, double-click to like, and use the arrow keys to move between videos.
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
- **Inbox:** likes, comments, replies, mentions, comment likes, new followers and follow requests.
- **Link previews:** links to videos and channels (`/v/123`, `/@name`) show a thumbnail preview in Discord, iMessage and similar apps.
- **Your Channel:** profile photo and banner (cropped in the browser), bio, website, location and a channel colour.
- **Posts:** a Posts tab on every channel for text updates with up to 4 images. Images open full size, and posts can be liked. Photos are resized in the browser and stripped of location data.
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
| `--max-upload-mb` | `AXIOM_MAX_UPLOAD_MB` | `100` | Largest video allowed |
| `--owner` | `AXIOM_OWNER` | `marigold` | The permanent admin account |
| | `AXIOM_PUBLIC_URL` | from the request | Your site's address, used in email links and previews |
| | `AXIOM_SMTP_URL` | none | Email server, e.g. `smtps://smtp.resend.com:465`. Without it, emails print in the terminal |
| | `AXIOM_SMTP_USER` / `AXIOM_SMTP_PASS` | none | Email server login |
| | `AXIOM_MAIL_FROM` | `Axiom <no-reply@localhost>` | Sender shown on emails |

## Tests

```bash
make test     # starts throwaway servers and runs all 231 checks
```

GitHub Actions runs the build, these tests and a Docker build on every push and pull request.

## Project layout

```
server/src/      C++ server
  main.cpp         start-up, config, database upgrades
  app.cpp          sign-up, sign-in, sessions, shared helpers
  api.cpp          feed ranking, videos, likes, saves, comments, follows, profiles, search
  create.cpp       uploads (drafts, scheduling, overlays, sounds, duets, thumbnails), link previews
  social.cpp       private accounts, follow requests, blocking, muting, word filter, playlists
  messages.cpp     direct messages and message requests
  security.cpp     email verification, password reset, two-factor sign-in
  insights.cpp     creator and admin analytics, announcement banner
  posts.cpp        channel posts with images
  account.cpp      notifications, channel customization, devices, account deletion
  admin.cpp        admin panel API
  media.cpp        ffmpeg video processing, image metadata stripping
  mail.cpp         sending email over SMTP
  crypto.cpp       scrypt, SHA-256, TOTP, secure random
server/sql/      Database schema (built into the binary)
web/             index.html, style.css, logo and checkmark images, fonts/, vendor/ (QR codes)
  js/              core.js, player.js, pages.js, studio.js, posts.js, admin.js, app.js (router)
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
  - `GET /feed?mode=foryou|following&cursor=`, `GET /videos/:id`, `PUT /videos/:id`, `DELETE /videos/:id`
  - `POST /videos` (multipart: `file`, `caption`, `status`, `publish_at`, `overlays`, `comments_mode`, `thumb_at`, `sound_id`, `duet_of`)
  - `POST /videos/:id/like`, `/save`, `/view`, `/watch`, `/report`, `/publish`, `/thumbnail`
  - `GET /sounds/:id`
- **Comments:** `GET`/`POST /videos/:id/comments`, `POST /comments/:id/like`, `DELETE /comments/:id`
- **People:**
  - `GET /users/:username`
  - `POST /users/:username/follow`, `/block`, `/mute`
  - `GET /me/requests`, `POST /me/requests/:username`, `PUT /me/privacy`, `GET /me/blocked`
- **Posts:** `GET /users/:username/posts`, `GET /posts/:id`, `POST /posts` (multipart: `body`, `image0`–`image3`), `POST /posts/:id/like`, `DELETE /posts/:id`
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
