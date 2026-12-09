# Axiom

A short-video website in the style of TikTok, built for desktop browsers. People sign up, upload vertical videos, scroll a full-height feed, like, comment, follow creators and search by hashtag. Admins moderate users, videos and reports from a built-in admin panel.

![The Axiom feed with comments open](docs/feed.png)

| Your Channel | Admin panel |
|---|---|
| ![Your Channel page with banner and owner badge](docs/channel.png) | ![Admin user management table](docs/admin.png) |

## Features

- **Feed:** For You and Following feeds. Scroll with the mouse wheel or arrow keys. Click to pause, double-click to like.
- **Your Channel:** profile photo and banner (cropped in the browser), display name, bio, website, location and a channel colour.
- **Verification:** blue checkmark = verified personal account, gold checkmark = verified business account. It shows next to the display name on channels and next to the @username on videos and comments. Users request it in Settings; admins approve it.
- **Accounts:** sign up, sign in, sign out, change your password (with a strength meter), see every device you're signed in on and sign them out, and delete your account.
- **Inbox:** notifications when people like or comment on your videos or follow you, with an unread badge.
- **Videos:** upload MP4, MOV (phone videos), M4V, WebM or MKV up to 100 MB with a progress bar. With ffmpeg installed, every upload is converted to a web-friendly MP4, cleaned of location/camera metadata, and given a poster image. Each video gets its own share link. You can delete your own videos.
- **Social:** likes, comments (you can delete your own, and comments on your videos), follows, profiles and a liked-videos tab.
- **Discover:** search creators, captions and `#tags`; trending hashtags.
- **Moderation:** anyone signed in can report a video.
- **Site owner:** `@marigold` is always an admin. Nobody can demote, suspend or delete it (see below).
- **Admin panel:**
  - Overview stats
  - User management (promote, demote, suspend, restore)
  - A report queue
  - All videos
  - An audit log of every admin action
- **Security:** scrypt passwords, hashed session tokens, CSRF protection, rate limits, strict CSP. Details are in [SECURITY.md](SECURITY.md).

## Tech stack

| Part | Language / tool |
|---|---|
| Server | **C++17**, using [cpp-httplib](https://github.com/yhirose/cpp-httplib) and [nlohmann/json](https://github.com/nlohmann/json) (vendored in `third_party/`) |
| Database | **SQLite** (schema in `server/sql/schema.sql`) |
| Crypto | **OpenSSL** (scrypt, SHA-256, secure random) |
| Website | **HTML, CSS, JavaScript**, with no framework and no build step |
| Tests | **Python** (`tests/test_api.py`, 98 checks) |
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

## Run in production (HTTPS)

On a server with Docker, with your domain's DNS pointing at it:

```bash
AXIOM_DOMAIN=axiom.example.com docker compose up -d --build
# then sign up as marigold on https://axiom.example.com with the setup code from:
docker compose logs axiom    # shows the owner setup code for @marigold
```

Caddy gets and renews the HTTPS certificate automatically. Videos and the database live in the `axiom-data` Docker volume, so back it up. Read the "Before you go live" list in [SECURITY.md](SECURITY.md) first.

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

## Tests

```bash
make test     # starts a throwaway server on port 8099 and runs 98 checks
```

GitHub Actions runs the build, these tests and a Docker build on every push and pull request.

## Project layout

```
server/src/      C++ server: main.cpp, app.cpp (auth), api.cpp, admin.cpp, account.cpp, media.cpp, crypto.cpp, db.cpp
server/sql/      Database schema (built into the binary)
web/             index.html, style.css, app.js, logo.png, favicon.png
tests/           API and security tests, sample videos
scripts/         dev.sh (build and run), seed_demo.py (demo content)
deploy/          Caddyfile for HTTPS
third_party/     cpp-httplib and nlohmann/json headers
```

## API overview

All endpoints are under `/api` and speak JSON. Anything that changes data needs the session cookie and the `X-CSRF-Token` header (from `GET /api/auth/me`).

- **Auth:** `POST /auth/signup`, `POST /auth/login`, `POST /auth/logout`, `GET /auth/me`, `POST /auth/password`
- **Videos:**
  - `GET /feed?mode=foryou|following&before=ID`
  - `GET /videos/:id`
  - `POST /videos` (multipart: `file`, `caption`)
  - `DELETE /videos/:id`
  - `POST /videos/:id/like`, `/view`, `/report`
- **Comments:** `GET` / `POST /videos/:id/comments`, `DELETE /comments/:id`
- **People:** `GET /users/:username`, `POST /users/:username/follow`, `PUT /me`, `GET /me/liked`
- **Channel:** `GET /me/profile`, `POST`/`DELETE /me/avatar`, `POST`/`DELETE /me/banner`, `POST`/`DELETE /me/verification`
- **Account:** `GET /notifications`, `POST /notifications/seen`, `GET /me/sessions`, `POST /me/sessions/revoke`, `POST /me/delete`
- **Discover:** `GET /search?q=`, `GET /trending`
- **Admin:**
  - `GET /admin/stats`, `/admin/users`, `/admin/reports`, `/admin/videos`, `/admin/audit`
  - `GET /admin/verifications`, `POST /admin/verifications/:id`, `POST /admin/users/:id/verified`
  - `POST /admin/users/:id/ban`, `/admin/users/:id/role`, `/admin/reports/:id`

## Not built yet

- Email verification and password reset by email
- Direct messages
- A recommendation algorithm (For You is newest first)
- Running more than one server, which needs shared rate limits and object storage for videos

## License

MIT. See [LICENSE](LICENSE).
