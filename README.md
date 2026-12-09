# Axiom

A short-video website in the style of TikTok, built for desktop browsers. People sign up, upload vertical videos, scroll a full-height feed, like, comment, follow creators and search by hashtag. Admins moderate users, videos and reports from a built-in admin panel.

![The Axiom feed with comments open](docs/feed.png)

| Discover | Admin panel |
|---|---|
| ![Discover page with trending tags and a video grid](docs/discover.png) | ![Admin user management table](docs/admin.png) |

## Features

- **Feed:** For You and Following feeds. Scroll with the mouse wheel or arrow keys. Click to pause, double-click to like.
- **Accounts:** sign up, sign in, sign out, edit your profile and change your password.
- **Videos:** upload MP4 or WebM up to 100 MB with a progress bar. Each video gets its own share link. You can delete your own videos.
- **Social:** likes, comments (you can delete your own, and comments on your videos), follows, profiles and a liked-videos tab.
- **Discover:** search creators, captions and `#tags`; trending hashtags.
- **Moderation:** anyone signed in can report a video.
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
| Tests | **Python** (`tests/test_api.py`, 49 checks) |
| Build & deploy | **CMake**, **Docker**, **Caddy** (automatic HTTPS), **GitHub Actions** |

## Quick start (local)

You need a C++17 compiler, CMake, OpenSSL and SQLite development packages.

```bash
# Ubuntu / Debian
sudo apt install g++ cmake libssl-dev libsqlite3-dev
# macOS
brew install cmake openssl sqlite

./scripts/dev.sh            # builds and runs at http://localhost:8080
```

To make yourself an admin, open http://localhost:8080 and sign up. Then, in another terminal:

```bash
./build/axiom-server --make-admin YOUR_USERNAME --data data
```

Reload the page and the **Admin** item appears in the sidebar.

If you want sample content while developing, and you have ffmpeg installed, run `python3 scripts/seed_demo.py --base http://localhost:8080`. It creates six demo accounts with generated videos.

## Run in production (HTTPS)

On a server with Docker, with your domain's DNS pointing at it:

```bash
AXIOM_DOMAIN=axiom.example.com docker compose up -d --build
# sign up on https://axiom.example.com, then:
docker compose exec axiom axiom-server --make-admin YOUR_USERNAME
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

## Tests

```bash
mkdir -p /tmp/axiom-test
./build/axiom-server --port 8099 --data /tmp/axiom-test --web web &
pip install requests
python3 tests/test_api.py --base http://127.0.0.1:8099 --bin build/axiom-server --data /tmp/axiom-test
```

GitHub Actions runs the build, these tests and a Docker build on every push and pull request.

## Project layout

```
server/src/      C++ server: main.cpp, app.cpp (auth), api.cpp, admin.cpp, crypto.cpp, db.cpp
server/sql/      Database schema (built into the binary)
web/             index.html, style.css, app.js, favicon.svg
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
- **Discover:** `GET /search?q=`, `GET /trending`
- **Admin:**
  - `GET /admin/stats`, `/admin/users`, `/admin/reports`, `/admin/videos`, `/admin/audit`
  - `POST /admin/users/:id/ban`, `/admin/users/:id/role`, `/admin/reports/:id`

## Not built yet

- Email verification and password reset by email
- Video transcoding and thumbnails
- Notifications
- Direct messages
- A recommendation algorithm (For You is newest first)
- Running more than one server, which needs shared rate limits and object storage for videos

## License

MIT. See [LICENSE](LICENSE).
