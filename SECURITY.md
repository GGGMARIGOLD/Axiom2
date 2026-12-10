# Security

## What Axiom does to protect accounts and data

| Area | Protection |
|---|---|
| Passwords | Hashed with **scrypt** (N=2¹⁵, r=8, p=1, random 16-byte salt). Plain-text passwords are never stored or logged. Minimum 10 characters; common passwords, low-variety passwords and passwords containing your username or email are refused. |
| Sessions | 256-bit random token in an `HttpOnly`, `SameSite=Lax` cookie (`Secure` + `__Host-` prefix in production). Only its SHA-256 hash is stored, so a leaked database can't be used to log in. Sessions expire after 14 days. |
| CSRF | Every state-changing request needs a per-session token in the `X-CSRF-Token` header, compared in constant time, plus an `Origin` / `Sec-Fetch-Site` check. |
| Brute force | Sign-in is limited per IP (20 failures / 15 min) and per account (8 failures / 15 min). Sign-ups, uploads, comments and password changes are rate-limited too. |
| Account enumeration | Failed sign-ins take the same time whether or not the account exists (a dummy scrypt hash is checked). |
| SQL injection | Every query uses prepared statements with bound parameters. Search text is escaped for `LIKE`. |
| XSS | User text is escaped before it reaches the page, and a strict Content-Security-Policy allows only the site's own scripts and styles (no inline script). |
| Video uploads | File type is decided from the file's bytes, not its name. With ffmpeg, every video is re-encoded (run directly, never through a shell, with a time limit and at most 2 at once), which strips GPS location and camera metadata. Files get random names, are capped at 100 MB, and are served with `nosniff`. |
| Photo uploads | Avatars and banners are cropped and re-encoded in the browser, then checked again on the server: only real JPEG/PNG bytes are accepted (never SVG), EXIF/GPS and text metadata are stripped, size and dimensions are capped, and old files are deleted when replaced. |
| Profile links | Website links must be plain http(s) addresses (no `javascript:`), and open with `rel="nofollow noopener noreferrer ugc"`. |
| Checkmarks | Only admins can give, change or remove a checkmark; users can only *request* one. Every decision is in the audit log. |
| Owner account | `@marigold` (configurable) is always an admin and can't be demoted, suspended or deleted. The name can only be registered with a random one-time setup code printed in the server terminal, so nobody can claim it first on a public site. |
| Devices | You can see every signed-in device and sign any of them out. Changing your password signs out every other device. Only a fragment of each session's *hash* is shown, never the token. |
| Account deletion | Needs your password; deletes your videos' files and everything else you own. |
| Two-factor sign-in | Standard authenticator-app codes (RFC 6238 TOTP). Each code works only once, sign-in tickets expire after 5 minutes and allow 5 tries, and 8 single-use recovery codes are stored hashed. Turning it off needs your password and a code. |
| Password reset | Reset and confirmation links carry a random token; only its hash is stored. Reset links expire after 1 hour and work once, and using one signs out every device. "Forgot password" gives the same answer whether or not an account exists. |
| Privacy | Private accounts, blocks, mutes and drafts are enforced in the database queries themselves, so hidden videos never leave the server — including in link previews, playlists, sounds, duets and search. |
| Messages | Blocked people can't message you. Strangers' messages wait as requests (max 3) until you accept. |
| Admin | Roles are checked on the server for every admin route. Admins can't demote or suspend themselves. Every admin action is written to an audit log. Suspending a user signs them out everywhere. |
| Headers | CSP, `X-Frame-Options: DENY`, `X-Content-Type-Options: nosniff`, `Referrer-Policy`, `Permissions-Policy`, COOP/CORP, and HSTS in production. |
| Errors | Internal errors are logged on the server; users only see a generic message. |
| Container | Runs as a non-root user with no compiler in the image; the app port isn't exposed, only Caddy's 80/443. |

`tests/test_api.py` checks most of the above on every push.

## Before you go live

These are not done for you yet and matter for a public site:

- **Always run behind HTTPS** (the included Caddy setup does this) with `AXIOM_SECURE_COOKIES=1`.
- **Back up `/data`** (database and videos) regularly.
- **Set up an email service** (see [docs/GOING-LIVE.md](docs/GOING-LIVE.md)) so password-reset and confirmation emails are delivered instead of printed in the server log.
- **Content moderation** relies on reports and admins. There's no automatic nudity / violence / copyright scanning.
- **Rate limits live in memory**, so they reset when the server restarts and aren't shared across several servers.
- **Keep ffmpeg installed on the server** (`make deps` and the Docker image both include it). Without it, MP4/WebM uploads are stored as-is, with their metadata.
- Have someone experienced review the code before you handle real users' data. No software can promise to be perfectly secure.

## Reporting a vulnerability

Please don't open a public issue. Email the maintainer or use GitHub's private vulnerability reporting on this repository.
