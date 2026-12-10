#!/usr/bin/env python3
"""End-to-end and security tests for the Axiom server.

Start a fresh server first, then run:
    python3 tests/test_api.py --base http://127.0.0.1:8080 --bin build/axiom-server --data DATA_DIR
The --bin/--data pair is used to promote a test account to admin with --make-admin.
"""
import argparse
import os
import re
import secrets
import sqlite3
import subprocess
import sys

import requests

HERE = os.path.dirname(os.path.abspath(__file__))
MP4 = os.path.join(HERE, "fixtures", "sample.mp4")
WEBM = os.path.join(HERE, "fixtures", "sample.webm")
MOV = os.path.join(HERE, "fixtures", "sample.mov")


def jpeg_with_gps():
    """A tiny valid JPEG with a fake EXIF/GPS block that must be stripped."""
    import io
    try:
        from PIL import Image
        buf = io.BytesIO()
        Image.new("RGB", (64, 64), (20, 120, 255)).save(buf, "JPEG")
        data = buf.getvalue()
    except ImportError:
        data = bytes.fromhex("ffd8ffdb004300" + "01" * 64 + "ffd9")
    secret = b"Exif\x00\x00GPS-SECRET-33.44-112.07"
    app1 = b"\xff\xe1" + (len(secret) + 2).to_bytes(2, "big") + secret
    return data[:2] + app1 + data[2:]


def png_with_text():
    import struct
    import zlib
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    raw = b"".join(b"\x00" + b"\x1a\x7c\xff" * 8 for _ in range(8))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 8, 8, 8, 2, 0, 0, 0))
            + chunk(b"tEXt", b"Comment\x00PNG-SECRET-HOME-ADDRESS") + chunk(b"IDAT", zlib.compress(raw))
            + chunk(b"IEND", b""))

passed = 0
failed = 0


def check(name, cond, detail=""):
    global passed, failed
    if cond:
        passed += 1
        print(f"  ok   {name}")
    else:
        failed += 1
        print(f"  FAIL {name} {detail}")


def wait_ready(client, r, timeout=120):
    """Uploads are processed in the background; wait until the video is ready."""
    import time
    if r.status_code != 201:
        return r
    vid = r.json().get("id")
    end = time.time() + timeout
    while time.time() < end:
        v = client.get(f"/api/videos/{vid}")
        if v.status_code == 200 and v.json().get("processing", 0) != 1:
            break
        time.sleep(0.2)
    return r


class Client:
    def __init__(self, base):
        self.base = base
        self.s = requests.Session()
        self.csrf = ""

    def url(self, p):
        return self.base + p

    def refresh(self):
        d = self.s.get(self.url("/api/auth/me")).json()
        self.csrf = d.get("csrf", "")
        return d

    def get(self, p, **kw):
        return self.s.get(self.url(p), **kw)

    def post(self, p, json=None, csrf=True, headers=None, **kw):
        h = dict(headers or {})
        if csrf:
            h["X-CSRF-Token"] = self.csrf
        r = self.s.post(self.url(p), json=json, headers=h, **kw)
        return wait_ready(self, r) if p == "/api/videos" else r

    def delete(self, p):
        return self.s.delete(self.url(p), headers={"X-CSRF-Token": self.csrf})

    def put(self, p, json):
        return self.s.put(self.url(p), json=json, headers={"X-CSRF-Token": self.csrf})

    def signup(self, username, password, email=None):
        r = self.post("/api/auth/signup", csrf=False,
                      json={"username": username, "email": email or f"{username}@example.com", "password": password})
        self.refresh()
        return r

    def login(self, login, password):
        r = self.post("/api/auth/login", csrf=False, json={"login": login, "password": password})
        self.refresh()
        return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="http://127.0.0.1:8080")
    ap.add_argument("--bin", default="build/axiom-server")
    ap.add_argument("--data", required=True)
    ap.add_argument("--log", help="server log file, used to read the owner setup code")
    a = ap.parse_args()
    tag = secrets.token_hex(3)
    alice_name, bob_name = f"alice_{tag}", f"bob_{tag}"
    pw = "correct horse battery"

    print("Sign up and sessions")
    alice = Client(a.base)
    r = alice.signup(alice_name, "short")
    check("weak password rejected", r.status_code == 400, r.text)
    r = alice.signup("No Spaces!", pw)
    check("bad username rejected", r.status_code == 400, r.text)
    r = alice.signup(alice_name, pw)
    check("signup succeeds", r.status_code == 201, r.text)
    cookie = r.headers.get("Set-Cookie", "")
    check("session cookie is HttpOnly + SameSite", "HttpOnly" in cookie and "SameSite=Lax" in cookie, cookie)
    check("me returns user and csrf", alice.refresh()["user"]["username"] == alice_name and len(alice.csrf) > 20)
    r = Client(a.base).signup(alice_name, pw)
    check("duplicate username rejected", r.status_code == 409, r.text)

    db = sqlite3.connect(os.path.join(a.data, "axiom.db"))
    stored = db.execute("SELECT pass_hash FROM users WHERE username = ?", (alice_name,)).fetchone()[0]
    check("password stored as scrypt hash, not plain text", stored.startswith("scrypt$") and pw not in stored)
    check("session token stored hashed", db.execute("SELECT COUNT(*) FROM sessions WHERE length(token_hash) = 64").fetchone()[0] >= 1)

    print("CSRF and origin protection")
    r = alice.put("/api/me", {"display_name": "Alice", "bio": "hi"})
    check("profile update with CSRF works", r.status_code == 200, r.text)
    r = alice.s.put(alice.url("/api/me"), json={"display_name": "Hacked", "bio": ""})
    check("request without CSRF token blocked", r.status_code == 403, r.text)
    r = alice.s.put(alice.url("/api/me"), json={"display_name": "Hacked", "bio": ""},
                    headers={"X-CSRF-Token": alice.csrf, "Origin": "https://evil.example"})
    check("cross-site Origin blocked", r.status_code == 403, r.text)
    r = alice.post("/api/auth/login", csrf=False, json={"login": alice_name, "password": pw},
                   headers={"Origin": "https://evil.example"})
    check("cross-site login blocked", r.status_code == 403, r.text)
    fwd = "demo-8080.app.github.dev"
    r = alice.s.put(alice.url("/api/me"), json={"display_name": "Alice", "bio": "hi"},
                    headers={"X-CSRF-Token": alice.csrf, "Origin": "https://" + fwd, "X-Forwarded-Host": fwd})
    check("same site through a forwarding proxy (Codespaces) allowed", r.status_code == 200, r.text)
    r = alice.s.put(alice.url("/api/me"), json={"display_name": "Hacked", "bio": ""},
                    headers={"X-CSRF-Token": alice.csrf, "Origin": "https://evil.example", "X-Forwarded-Host": fwd})
    check("other site still blocked behind a proxy", r.status_code == 403, r.text)

    print("Uploads")
    r = alice.post("/api/videos", files={"file": ("evil.mp4", b"<script>alert(1)</script>" * 10, "video/mp4")})
    check("non-video disguised as .mp4 rejected", r.status_code == 415, r.text)
    r = alice.s.post(alice.url("/api/videos"), files={"file": ("a.mp4", open(MP4, "rb"), "video/mp4")})
    check("upload without CSRF blocked", r.status_code == 403, r.text)
    xss = "<img src=x onerror=alert(1)> hello #test"
    r = alice.post("/api/videos", files={"file": ("a.mp4", open(MP4, "rb"), "video/mp4"), "caption": (None, xss)})
    check("mp4 upload succeeds", r.status_code == 201, r.text)
    vid = r.json().get("id")
    r = alice.post("/api/videos", files={"file": ("b.webm", open(WEBM, "rb"), "video/webm"), "caption": (None, "webm #test")})
    check("webm upload succeeds", r.status_code == 201, r.text)
    v = alice.get(f"/api/videos/{vid}").json()
    check("caption stored as plain text (rendered escaped by client)", v["caption"] == xss)
    m = alice.get(v["url"], headers={"Range": "bytes=0-99"})
    check("media served with range support", m.status_code == 206 and m.headers["Content-Type"] == "video/mp4", m.status_code)
    check("media has nosniff header", m.headers.get("X-Content-Type-Options") == "nosniff")
    r = requests.get(a.base + "/media/../axiom.db")
    check("path traversal blocked", r.status_code in (400, 404) and b"SQLite" not in r.content, r.status_code)
    r = requests.get(a.base + "/api/feed").json()
    check("feed lists uploads", len(r["videos"]) >= 2)

    print("Social")
    bob = Client(a.base)
    check("second user signs up", bob.signup(bob_name, pw).status_code == 201)
    r = bob.post(f"/api/videos/{vid}/like").json()
    check("like toggles on", r["liked"] is True and r["likes"] == 1, r)
    r = bob.post(f"/api/videos/{vid}/like").json()
    check("like toggles off", r["liked"] is False and r["likes"] == 0, r)
    r = bob.post(f"/api/videos/{vid}/comments", json={"body": "nice <b>video</b>"})
    check("comment posted", r.status_code == 201, r.text)
    cid = r.json()["id"]
    r = alice.delete(f"/api/comments/{cid}")
    check("video owner can delete a comment on their video", r.status_code == 200, r.text)
    r = bob.post(f"/api/users/{alice_name}/follow").json()
    check("follow works", r["following"] is True, r)
    f = bob.get("/api/feed?mode=following").json()
    check("following feed shows followed creator", any(x["author"]["username"] == alice_name for x in f["videos"]))
    r = bob.post(f"/api/users/{bob_name}/follow")
    check("can't follow yourself", r.status_code == 400, r.text)
    r = bob.delete(f"/api/videos/{vid}")
    check("can't delete someone else's video", r.status_code == 403, r.text)
    r = bob.post(f"/api/videos/{vid}/report", json={"reason": "Spam or misleading"})
    check("report filed", r.status_code == 200, r.text)
    r = requests.get(a.base + "/api/search", params={"q": "' OR 1=1; DROP TABLE users; --"})
    check("SQL injection in search is harmless", r.status_code == 200 and r.json()["videos"] == [], r.text)
    check("users table intact", db.execute("SELECT COUNT(*) FROM users").fetchone()[0] >= 2)

    print("Admin")
    r = bob.get("/api/admin/stats")
    check("non-admin can't open admin API", r.status_code == 403, r.status_code)
    r = requests.get(a.base + "/api/admin/users")
    check("anonymous can't open admin API", r.status_code == 401, r.status_code)
    out = subprocess.run([a.bin, "--make-admin", alice_name, "--data", a.data], capture_output=True, text=True)
    check("--make-admin promotes user", out.returncode == 0, out.stderr)
    alice.refresh()
    s = alice.get("/api/admin/stats").json()
    check("admin sees stats", s.get("users", 0) >= 2 and s.get("open_reports") == 1, s)
    reports = alice.get("/api/admin/reports").json()["reports"]
    check("admin sees report", len(reports) == 1 and reports[0]["reporter"] == bob_name)
    users = alice.get("/api/admin/users", params={"q": bob_name}).json()["users"]
    bob_id = users[0]["id"]
    r = alice.post(f"/api/admin/users/{bob_id}/ban", json={"banned": True})
    check("admin suspends user", r.status_code == 200, r.text)
    check("suspended user is signed out", bob.refresh()["user"] is None)
    r = bob.login(bob_name, pw)
    check("suspended user can't sign in", r.status_code == 403, r.text)
    me_id = alice.refresh()["user"]["id"]
    r = alice.post(f"/api/admin/users/{me_id}/role", json={"role": "user"})
    check("admin can't demote themself", r.status_code == 400, r.text)
    audit = alice.get("/api/admin/audit").json()["entries"]
    check("action recorded in audit log", any(e["action"] == "suspend_user" for e in audit))
    alice.post(f"/api/admin/users/{bob_id}/ban", json={"banned": False})
    check("restored user can sign in", bob.login(bob_name, pw).status_code == 200)

    print("Uploads: formats and privacy")
    r = alice.post("/api/videos", files={"file": ("phone.mov", open(MOV, "rb"), "video/quicktime"), "caption": (None, "from my phone")})
    check("MOV (phone) upload accepted", r.status_code == 201, r.text)
    if r.status_code == 201:
        mv = alice.get(f"/api/videos/{r.json()['id']}").json()
        body = requests.get(a.base + mv["url"]).content
        check("location and camera metadata removed from video",
              b"33.4484" not in body and b"SECRET-CAMERA" not in body)
        if "ffmpeg found" in (open(a.log).read() if a.log and os.path.exists(a.log) else ""):
            check("converted to MP4 with a poster frame", mv["url"].endswith(".mp4") and mv["poster"].endswith(".jpg"), mv)

    print("Channel customization")
    r = alice.post("/api/me/avatar", files={"file": ("me.jpg", jpeg_with_gps(), "image/jpeg")})
    check("avatar photo uploaded", r.status_code == 200, r.text)
    av = r.json().get("url", "")
    img = requests.get(a.base + av)
    check("avatar served as JPEG", img.status_code == 200 and img.headers["Content-Type"] == "image/jpeg")
    check("GPS/EXIF removed from avatar", b"GPS-SECRET" not in img.content and img.content[:2] == b"\xff\xd8")
    r = alice.post("/api/me/banner", files={"file": ("b.png", png_with_text(), "image/png")})
    check("banner photo uploaded", r.status_code == 200, r.text)
    check("text metadata removed from PNG banner", b"PNG-SECRET" not in requests.get(a.base + r.json()["url"]).content)
    r = alice.post("/api/me/avatar", files={"file": ("x.svg", b"<svg xmlns='http://www.w3.org/2000/svg'><script>alert(1)</script></svg>", "image/svg+xml")})
    check("SVG (script-capable) images refused", r.status_code == 415, r.text)
    r = alice.s.post(alice.url("/api/me/avatar"), files={"file": ("me.jpg", jpeg_with_gps(), "image/jpeg")})
    check("photo upload needs CSRF token", r.status_code == 403, r.text)
    r = alice.put("/api/me", {"display_name": "Alice A.", "bio": "Line one", "website": "alice.example.com",
                              "location": "Phoenix, AZ", "accent": "teal", "verified": "business", "role": "admin"})
    check("profile fields saved; website gets https://", r.status_code == 200 and r.json()["website"] == "https://alice.example.com", r.text)
    prof = requests.get(a.base + f"/api/users/{alice_name}").json()
    check("profile shows photos, website, location, colour",
          prof["avatar"] and prof["banner"] and prof["location"] == "Phoenix, AZ" and prof["accent"] == "teal", prof)
    check("users can't give themselves a checkmark", prof["verified"] == "", prof["verified"])
    r = alice.put("/api/me", {"display_name": "A", "bio": "", "website": "javascript:alert(1)"})
    check("dangerous website link refused", r.status_code == 400, r.text)
    old_av = av
    r = alice.delete("/api/me/avatar")
    check("avatar removed", r.status_code == 200 and requests.get(a.base + old_av).status_code == 404)

    print("Verification checkmarks")
    r = bob.post("/api/me/verification", json={"kind": "business", "note": "Bob's Bakery, Phoenix. Official account."})
    check("verification request sent", r.status_code == 200, r.text)
    r = bob.post("/api/admin/verifications/1", json={"decision": "approve"})
    check("non-admin can't approve requests", r.status_code == 403, r.text)
    reqs = alice.get("/api/admin/verifications").json()["requests"]
    mine = [x for x in reqs if x["user"]["username"] == bob_name]
    check("admin sees the request", len(mine) == 1 and mine[0]["kind"] == "business", reqs)
    r = alice.post(f"/api/admin/verifications/{mine[0]['id']}", json={"decision": "approve"})
    check("admin approves", r.status_code == 200, r.text)
    check("gold (business) checkmark on profile", requests.get(a.base + f"/api/users/{bob_name}").json()["verified"] == "business")
    r = alice.post(f"/api/admin/users/{bob_id}/verified", json={"verified": "personal"})
    check("admin switches to blue (personal)", r.status_code == 200, r.text)
    vids = requests.get(a.base + "/api/search", params={"q": alice_name}).json()
    bob.post(f"/api/videos/{vid}/comments", json={"body": "verified comment"})
    cm = requests.get(a.base + f"/api/videos/{vid}/comments").json()["comments"]
    check("checkmark shows on comments", any(c["author"]["username"] == bob_name and c["author"]["verified"] == "personal" for c in cm))
    r = alice.post(f"/api/admin/users/{bob_id}/verified", json={"verified": "gold-star"})
    check("unknown checkmark type refused", r.status_code == 400, r.text)

    print("Notifications")
    s = alice.refresh()
    check("unread count reported", s.get("unread", 0) >= 2, s.get("unread"))
    notes = alice.get("/api/notifications").json()["notifications"]
    kinds = {n["type"] for n in notes}
    check("follow and comment notifications delivered", {"follow", "comment"} <= kinds, kinds)
    bob.post(f"/api/videos/{vid}/like")
    notes = alice.get("/api/notifications").json()["notifications"]
    check("like notification delivered", any(n["type"] == "like" and n["actor"]["username"] == bob_name for n in notes))
    bob.post(f"/api/videos/{vid}/like")
    notes = alice.get("/api/notifications").json()["notifications"]
    check("unlike removes the notification", not any(n["type"] == "like" for n in notes))
    alice.post("/api/notifications/seen")
    check("mark all seen", alice.refresh()["unread"] == 0)

    print("Devices and passwords")
    alice2 = Client(a.base)
    alice2.login(alice_name, pw)
    sess = alice.get("/api/me/sessions").json()["sessions"]
    check("both devices listed", len(sess) >= 2 and sum(x["current"] for x in sess) == 1, sess)
    check("session list never exposes tokens", all(len(x["id"]) == 16 for x in sess))
    r = alice.post("/api/me/sessions/revoke", json={"id": "others"})
    check("sign out other devices", r.status_code == 200 and alice2.refresh()["user"] is None, r.text)
    check("this device stays signed in", alice.refresh()["user"] is not None)
    r = alice.post("/api/auth/password", json={"current": pw, "new": "password123"})
    check("common password rejected", r.status_code == 400 and "common" in r.text, r.text)
    r = alice.post("/api/auth/password", json={"current": pw, "new": "aaaaabbbbbaaaaa"})
    check("low-variety password rejected", r.status_code == 400, r.text)

    print("Delete account")
    carol_name = f"carol_{tag}"
    carol = Client(a.base)
    check("third user signs up", carol.signup(carol_name, pw).status_code == 201)
    r = carol.post("/api/videos", files={"file": ("c.mp4", open(MP4, "rb"), "video/mp4")})
    cvid = r.json()["id"]
    curl = carol.get(f"/api/videos/{cvid}").json()["url"]
    r = carol.post("/api/me/delete", json={"password": "not my password"})
    check("delete needs the right password", r.status_code == 401, r.text)
    r = carol.post("/api/me/delete", json={"password": pw})
    check("account deleted", r.status_code == 200, r.text)
    check("profile gone", requests.get(a.base + f"/api/users/{carol_name}").status_code == 404)
    check("their video file removed", requests.get(a.base + curl).status_code == 404)
    check("signed out after deleting", carol.refresh()["user"] is None)

    print("Owner account (@marigold)")
    owner = Client(a.base)
    r = owner.post("/api/auth/signup", csrf=False, json={"username": "marigold", "email": "m@example.com", "password": pw})
    taken = r.status_code == 409
    if taken:
        print("  (marigold already exists in this database; skipping claim tests)")
    else:
        check("owner name reserved without setup code", r.status_code == 403 and r.json().get("need_setup_code"), r.text)
        r = owner.post("/api/auth/signup", csrf=False,
                       json={"username": "marigold", "email": "m@example.com", "password": pw, "setup_code": "guess"})
        check("wrong setup code rejected", r.status_code == 403, r.text)
        code = None
        if a.log and os.path.exists(a.log):
            m = re.search(r"enter this setup code:\s+(\S+)", open(a.log).read())
            code = m and m.group(1)
        if code:
            r = owner.post("/api/auth/signup", csrf=False,
                           json={"username": "marigold", "email": "m@example.com", "password": pw, "setup_code": code})
            check("owner claims account with setup code", r.status_code == 201, r.text)
            me = owner.refresh()["user"]
            check("owner is admin from the start", me["role"] == "admin" and me["owner"] is True, me)
            oid = [u for u in alice.get("/api/admin/users", params={"q": "marigold"}).json()["users"] if u["username"] == "marigold"][0]["id"]
            r = alice.post(f"/api/admin/users/{oid}/role", json={"role": "user"})
            check("other admins can't demote the owner", r.status_code == 403, r.text)
            r = alice.post(f"/api/admin/users/{oid}/ban", json={"banned": True})
            check("other admins can't suspend the owner", r.status_code == 403, r.text)
            r = owner.post("/api/me/delete", json={"password": pw})
            check("owner account can't be deleted", r.status_code == 403, r.text)
        else:
            print("  (no --log given; skipping setup-code claim)")

    print("Sign-in protection")
    eve = Client(a.base)
    codes = [eve.login(alice_name, f"wrong-{i}").status_code for i in range(9)]
    check("wrong password returns 401", codes[0] == 401, codes)
    check("account locked after repeated failures", codes[-1] == 429, codes)
    r = alice.post("/api/auth/logout")
    check("logout works", r.status_code == 200 and alice.refresh()["user"] is None)

    print("Headers")
    h = requests.get(a.base + "/").headers
    check("CSP set", "default-src 'self'" in h.get("Content-Security-Policy", ""))
    check("clickjacking blocked", h.get("X-Frame-Options") == "DENY")

    print(f"\n{passed} passed, {failed} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
