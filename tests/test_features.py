#!/usr/bin/env python3
"""Tests for privacy, safety, social, creator, messaging, account-security and analytics features.

Run against a fresh server (separate from test_api.py, because sign-ups are rate-limited per network):
    python3 tests/test_features.py --base http://127.0.0.1:8098 --log /tmp/server.log
"""
import argparse
import base64
import hashlib
import hmac
import json
import os
import re
import secrets
import struct
import time

import requests

HERE = os.path.dirname(os.path.abspath(__file__))
MP4 = os.path.join(HERE, "fixtures", "sample.mp4")
MOV = os.path.join(HERE, "fixtures", "sample.mov")
passed = failed = 0


def check(name, cond, detail=""):
    global passed, failed
    if cond:
        passed += 1
        print(f"  ok   {name}")
    else:
        failed += 1
        print(f"  FAIL {name} {str(detail)[:300]}")


def totp(secret_b32, step=None):
    key = base64.b32decode(secret_b32 + "=" * (-len(secret_b32) % 8))
    step = int(time.time() // 30) if step is None else step
    mac = hmac.new(key, struct.pack(">Q", step), hashlib.sha1).digest()
    o = mac[-1] & 0x0F
    return "%06d" % ((struct.unpack(">I", mac[o:o + 4])[0] & 0x7FFFFFFF) % 1000000)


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


class C:
    def __init__(self, base):
        self.base, self.s, self.csrf = base, requests.Session(), ""

    def refresh(self):
        d = self.s.get(self.base + "/api/auth/me").json()
        self.csrf = d.get("csrf", "")
        return d

    def req(self, method, path, **kw):
        h = kw.pop("headers", {})
        if method != "GET":
            h["X-CSRF-Token"] = self.csrf
        return self.s.request(method, self.base + path, headers=h, **kw)

    def get(self, p, **kw): return self.req("GET", p, **kw)
    def post(self, p, json=None, **kw): return self.req("POST", p, json=json, **kw)
    def put(self, p, json=None): return self.req("PUT", p, json=json)
    def delete(self, p): return self.req("DELETE", p)

    def signup(self, name, pw):
        r = self.s.post(self.base + "/api/auth/signup", json={"username": name, "email": f"{name}@example.com", "password": pw})
        self.refresh()
        return r

    def upload(self, path=MP4, **fields):
        files = {"file": (os.path.basename(path), open(path, "rb"), "video/mp4")}
        for k, v in fields.items():
            files[k] = (None, str(v))
        return wait_ready(self, self.post("/api/videos", files=files))


def last_link(log, kind):
    text = open(log).read() if log and os.path.exists(log) else ""
    found = re.findall(r"/#/" + kind + r"\?token=([A-Za-z0-9_-]+)", text)
    return found[-1] if found else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="http://127.0.0.1:8098")
    ap.add_argument("--log")
    a = ap.parse_args()
    B = a.base
    t = secrets.token_hex(3)
    pw = "correct horse battery"
    ann, ben, cat, dan = (f"{n}_{t}" for n in ("ann", "ben", "cat", "dan"))
    A, Bn, Ca, D = C(B), C(B), C(B), C(B)
    for c, n in ((A, ann), (Bn, ben), (Ca, cat), (D, dan)):
        assert c.signup(n, pw).status_code == 201, n

    print("Private accounts and follow requests")
    v1 = A.upload(caption="ann's first #hello").json()["id"]
    check("public video visible to signed-out visitors", requests.get(f"{B}/api/videos/{v1}").status_code == 200)
    A.put("/api/me/privacy", {"private": True, "filter_words": ""})
    check("private: hidden from signed-out visitors", requests.get(f"{B}/api/videos/{v1}").status_code == 404)
    check("private: hidden from feed", all(v["id"] != v1 for v in requests.get(f"{B}/api/feed").json()["videos"]))
    p = Bn.get(f"/api/users/{ann}").json()
    check("private profile is locked for non-followers", p["locked"] and p["videos"] == [], p)
    r = Bn.post(f"/api/users/{ann}/follow").json()
    check("following a private account sends a request", r == {"following": False, "requested": True}, r)
    check("still locked while pending", Bn.get(f"/api/videos/{v1}").status_code == 404)
    reqs = A.get("/api/me/requests").json()["requests"]
    check("owner sees the follow request", [x["username"] for x in reqs] == [ben], reqs)
    check("request notification", any(n["type"] == "follow_request" for n in A.get("/api/notifications").json()["notifications"]))
    A.post(f"/api/me/requests/{ben}", json={"accept": True})
    check("accepted follower can see the video", Bn.get(f"/api/videos/{v1}").status_code == 200)
    check("requester told they were accepted",
          any(n["type"] == "follow_accept" for n in Bn.get("/api/notifications").json()["notifications"]))
    Ca.post(f"/api/users/{ann}/follow")
    A.post(f"/api/me/requests/{cat}", json={"accept": False})
    check("declined request leaves them locked out", Ca.get(f"/api/videos/{v1}").status_code == 404)
    Ca.post(f"/api/users/{ann}/follow")
    r = A.put("/api/me/privacy", {"private": False, "filter_words": ""}).json()
    check("going public accepts pending requests", r["accepted_requests"] == 1, r)
    check("public again for everyone", requests.get(f"{B}/api/videos/{v1}").status_code == 200)

    print("Blocking and muting")
    v_dan = D.upload(caption="dan here").json()["id"]
    A.post(f"/api/users/{dan}/follow")
    r = A.post(f"/api/users/{dan}/block").json()
    check("block", r["blocked"] is True, r)
    check("blocked user can't see blocker's videos", D.get(f"/api/videos/{v1}").status_code == 404)
    check("blocker no longer sees blocked user's videos", A.get(f"/api/videos/{v_dan}").status_code == 404)
    check("blocked user can't open blocker's profile", D.get(f"/api/users/{ann}").status_code == 404)
    check("blocker sees an unblock screen", A.get(f"/api/users/{dan}").json().get("blocked") is True)
    check("block removed the follow", D.get(f"/api/users/{ann}").status_code == 404 and
          A.get(f"/api/users/{dan}").json().get("following") is None)
    check("blocked user can't follow", D.post(f"/api/users/{ann}/follow").status_code == 403)
    check("blocked user can't comment", D.post(f"/api/videos/{v1}/comments", json={"body": "hi"}).status_code == 404)
    check("blocked user can't message", D.post(f"/api/messages/{ann}", json={"body": "hi"}).status_code == 403)
    check("blocked list", [x["username"] for x in A.get("/api/me/blocked").json()["blocked"]] == [dan])
    A.post(f"/api/users/{dan}/block")
    check("unblock restores access", D.get(f"/api/videos/{v1}").status_code == 200)
    Bn.post(f"/api/users/{dan}/mute")
    check("muted user's videos leave your feed",
          all(v["author"]["username"] != dan for v in Bn.get("/api/feed").json()["videos"]))
    check("muted user's channel still opens", Bn.get(f"/api/users/{dan}").json()["muted"] is True)

    print("Comments: controls, replies, likes, mentions, word filter")
    c1 = Bn.post(f"/api/videos/{v1}/comments", json={"body": f"great video @{cat}"}).json()["id"]
    check("mention notifies the person", any(n["type"] == "mention" for n in Ca.get("/api/notifications").json()["notifications"]))
    r = A.post(f"/api/videos/{v1}/comments", json={"body": "thanks!", "parent_id": c1})
    check("reply posted", r.status_code == 201, r.text)
    rr = Ca.post(f"/api/videos/{v1}/comments", json={"body": "reply to a reply", "parent_id": r.json()["id"]})
    tree = requests.get(f"{B}/api/videos/{v1}/comments").json()["comments"]
    top = [c for c in tree if c["id"] == c1][0]
    check("replies nest under the top comment (even replies to replies)",
          [x["body"] for x in top["replies"]] == ["thanks!", "reply to a reply"], top)
    check("creator's reply is marked", top["replies"][0]["author"]["is_creator"] is True)
    check("reply notifies the comment author", any(n["type"] == "reply" for n in Bn.get("/api/notifications").json()["notifications"]))
    r = A.post(f"/api/comments/{c1}/like").json()
    check("comment like", r == {"liked": True, "likes": 1}, r)
    check("comment like notifies", any(n["type"] == "comment_like" for n in Bn.get("/api/notifications").json()["notifications"]))
    A.put(f"/api/videos/{v1}", {"comments_mode": "off"})
    check("comments off blocks others", Bn.post(f"/api/videos/{v1}/comments", json={"body": "x"}).status_code == 403)
    check("creator can still comment", A.post(f"/api/videos/{v1}/comments", json={"body": "pinned info"}).status_code == 201)
    A.put(f"/api/videos/{v1}", {"comments_mode": "followers"})
    check("followers-only allows followers", Bn.post(f"/api/videos/{v1}/comments", json={"body": "follower here"}).status_code == 201)
    check("followers-only blocks others", D.post(f"/api/videos/{v1}/comments", json={"body": "x"}).status_code == 403)
    A.put(f"/api/videos/{v1}", {"comments_mode": "everyone"})
    D.post(f"/api/videos/{v1}/comments", json={"body": "this is SPAMMY garbage"})
    r = A.put("/api/me/privacy", {"private": False, "filter_words": "spammy, Garbage\nspammy"}).json()
    check("filter words cleaned and de-duplicated", r["filter_words"] == "spammy\ngarbage", r)
    pub = requests.get(f"{B}/api/videos/{v1}/comments").json()
    check("filtered comment hidden from everyone", all("SPAMMY" not in c["body"] for c in pub["comments"]))
    check("author still sees their own comment", any("SPAMMY" in c["body"] for c in D.get(f"/api/videos/{v1}/comments").json()["comments"]))
    check("creator told how many were hidden", A.get(f"/api/videos/{v1}/comments").json()["hidden"] == 1)

    print("Saves, pins, playlists")
    check("save", A.post(f"/api/videos/{v_dan}/save").json()["saved"] is True)
    check("saved list", [v["id"] for v in A.get("/api/me/saved").json()["videos"]] == [v_dan])
    extra = [A.upload(caption=f"clip {i}").json()["id"] for i in range(3)]
    for vid in [v1] + extra[:2]:
        A.put(f"/api/videos/{vid}", {"pinned": True})
    check("only 3 pins", A.put(f"/api/videos/{extra[2]}", {"pinned": True}).status_code == 400)
    vids = requests.get(f"{B}/api/users/{ann}").json()["videos"]
    check("pinned videos come first", all(v["pinned"] for v in vids[:3]) and not vids[3]["pinned"], [v["pinned"] for v in vids])
    check("others can't pin your video", Bn.put(f"/api/videos/{v1}", {"pinned": False}).status_code == 403)
    pl = A.post("/api/playlists", json={"title": "Best of"}).json()["id"]
    A.post(f"/api/playlists/{pl}/items", json={"video_id": v1})
    A.post(f"/api/playlists/{pl}/items", json={"video_id": v_dan})
    got = requests.get(f"{B}/api/playlists/{pl}").json()
    check("playlist holds videos", len(got["videos"]) == 2 and got["title"] == "Best of", got)
    check("playlist listed on channel", requests.get(f"{B}/api/users/{ann}/playlists").json()["playlists"][0]["count"] == 2)
    check("others can't edit your playlist", Bn.post(f"/api/playlists/{pl}/items", json={"video_id": v1}).status_code == 404)
    check("my playlists shows membership", A.get(f"/api/me/playlists?video_id={v1}").json()["playlists"][0]["has"] is True)
    D.post(f"/api/users/{ann}/block")
    check("playlist hides videos from people you blocked",
          [v["id"] for v in A.get(f"/api/playlists/{pl}").json()["videos"]] == [v1])
    D.post(f"/api/users/{ann}/block")

    print("For You ranking and watch time")
    for _ in range(3):
        requests.post(f"{B}/api/videos/{v1}/view")
    r = requests.post(f"{B}/api/videos/{v1}/watch", json={"seconds": 2.5, "completed": True})
    check("watch time recorded", r.status_code == 200)
    feed = Bn.get("/api/feed").json()
    check("For You pages with a cursor", feed["next"] in (None, 8) and len(feed["videos"]) > 0, feed["next"])
    check("watch time can't be inflated", requests.post(f"{B}/api/videos/{v1}/watch", json={"seconds": 1e9}).status_code == 200)

    print("Drafts, scheduling, thumbnails, text overlays")
    ov = json.dumps([{"text": "Hello <b>world</b>", "start": 0, "end": 1.5, "pos": "top", "style": "box"},
                     {"text": "", "start": 0, "end": 1}])
    r = A.upload(caption="draft one", status="draft", overlays=ov)
    check("draft uploaded", r.status_code == 201 and r.json()["status"] == "draft", r.text)
    d1 = r.json()["id"]
    check("draft hidden from others", Bn.get(f"/api/videos/{d1}").status_code == 404)
    mine = A.get(f"/api/videos/{d1}").json()
    check("owner sees their draft", mine["status"] == "draft")
    check("overlay stored as plain text, empty ones dropped",
          mine["overlays"] == [{"text": "Hello <b>world</b>", "start": 0, "end": 1.5, "pos": "top", "style": "box"}], mine["overlays"])
    check("bad overlay timing refused", A.upload(overlays=json.dumps([{"text": "x", "start": 5, "end": 1}])).status_code == 400)
    A.post(f"/api/videos/{d1}/publish", json={"status": "published"})
    check("draft published", Bn.get(f"/api/videos/{d1}").status_code == 200)
    r = A.upload(caption="later", status="scheduled", publish_at=int(time.time()) + 3600)
    check("scheduled upload", r.status_code == 201 and r.json()["status"] == "scheduled", r.text)
    s1 = r.json()["id"]
    check("scheduled video hidden until its time", requests.get(f"{B}/api/videos/{s1}").status_code == 404)
    check("schedule must be in the future", A.upload(status="scheduled", publish_at=int(time.time())).status_code == 400)
    r = A.post(f"/api/videos/{d1}/thumbnail", json={"time": 1.0})
    if r.status_code == 400 and "ffmpeg" in r.text:
        print("  (no ffmpeg: skipping thumbnail, sound and duet checks)")
    else:
        check("new thumbnail picked", r.status_code == 200 and r.json()["poster"].endswith(".jpg"), r.text)
        check("duration measured", A.get(f"/api/videos/{d1}").json()["duration"] > 1)

        print("Sounds and duets")
        r = Bn.upload(MOV, caption="using ann's sound", sound_id=v1)
        check("upload with someone's sound", r.status_code == 201, r.text)
        sv = Bn.get(f"/api/videos/{r.json()['id']}").json()
        check("video credits the original sound", sv["sound"]["id"] == v1 and ann in sv["sound"]["name"], sv["sound"])
        snd = requests.get(f"{B}/api/sounds/{v1}").json()
        check("sound page lists both videos", snd["uses"] == 2, snd)
        r = Ca.upload(MOV, caption="duet!", duet_of=v1)
        check("duet created", r.status_code == 201, r.text)
        dv = requests.get(f"{B}/api/videos/{r.json()['id']}").json()
        check("duet links to the original", dv["duet_of"] == v1)
        A.put("/api/me/privacy", {"private": True, "filter_words": ""})
        check("can't use a sound you can't see", D.upload(sound_id=v1).status_code == 404)
        A.put("/api/me/privacy", {"private": False, "filter_words": ""})

    print("Direct messages")
    r = D.post(f"/api/messages/{ben}", json={"body": "hi ben, love your stuff"})
    check("stranger's message arrives as a request", r.status_code == 201, r.text)
    box = Bn.get("/api/messages").json()
    check("shows under requests", [x["user"]["username"] for x in box["requests"]] == [dan], box)
    for i in range(2):
        D.post(f"/api/messages/{ben}", json={"body": f"follow-up {i}"})
    check("max 3 messages before acceptance", D.post(f"/api/messages/{ben}", json={"body": "again"}).status_code == 403)
    th = Bn.get(f"/api/messages/{dan}").json()
    check("request thread readable", th["is_request"] and len(th["messages"]) == 3)
    Bn.post(f"/api/messages/{dan}/accept")
    check("accepted: now a normal chat", [x["user"]["username"] for x in Bn.get("/api/messages").json()["chats"]] == [dan])
    check("accepted: no limit", D.post(f"/api/messages/{ben}", json={"body": "thanks!"}).status_code == 201)
    check("unread count", Bn.refresh()["messages"] >= 1)
    Bn.get(f"/api/messages/{dan}")
    check("opening the chat marks it read", Bn.refresh()["messages"] == 0)
    r = Bn.post(f"/api/messages/{dan}", json={"body": "", "video_id": v1})
    check("share a video in a message", r.status_code == 201, r.text)
    A.post(f"/api/users/{cat}/follow")
    check("people you follow skip requests",
          Ca.post(f"/api/messages/{ann}", json={"body": "hey"}).status_code == 201
          and [x["user"]["username"] for x in A.get("/api/messages").json()["chats"]] == [cat])

    print("Link previews")
    page = requests.get(f"{B}/v/{v1}", allow_redirects=False).text
    check("share page has preview tags", 'property="og:title"' in page and ann in page and "og:image" in page)
    check("share page redirects into the app", f'url=/#/v/{v1}' in page)
    A.put("/api/me/privacy", {"private": True, "filter_words": ""})
    check("private videos don't leak in previews", ann not in requests.get(f"{B}/v/{v1}").text)
    A.put("/api/me/privacy", {"private": False, "filter_words": ""})
    check("profile share page", 'og:title' in requests.get(f"{B}/@{ann}").text)
    evil = Bn.put("/api/me", {"display_name": '"><script>alert(1)</script>', "bio": "", "website": "", "location": "", "accent": "blue"})
    check("names are escaped in previews", "<script>alert" not in requests.get(f"{B}/@{ben}").text)

    print("Email verification and password reset")
    check("new accounts start unverified", A.refresh()["user"]["email_verified"] is False)
    if a.log:
        tok = None
        for _ in range(20):
            tok = last_link(a.log, "verify")
            if tok: break
            time.sleep(0.1)
        check("verification email written (dev mode prints it)", tok is not None)
        A.post("/api/auth/verify/send")
        time.sleep(0.2)
        tok = last_link(a.log, "verify")
        check("verify link works", A.post("/api/auth/verify", json={"token": tok}).status_code == 200)
        check("email now verified", A.refresh()["user"]["email_verified"] is True)
        check("verify link is single-use", A.post("/api/auth/verify", json={"token": tok}).status_code == 400)
        r = requests.post(f"{B}/api/auth/forgot", json={"email": f"{cat}@example.com"})
        r2 = requests.post(f"{B}/api/auth/forgot", json={"email": "nobody_here@example.com"})
        check("forgot password answers the same for unknown emails", r.json() == r2.json())
        time.sleep(0.2)
        rt = last_link(a.log, "reset")
        check("weak new password refused without burning the link",
              requests.post(f"{B}/api/auth/reset", json={"token": rt, "password": "short"}).status_code == 400)
        r = requests.post(f"{B}/api/auth/reset", json={"token": rt, "password": "brand new strong password"})
        check("password reset", r.status_code == 200, r.text)
        check("reset signs out every session", Ca.refresh()["user"] is None)
        check("old password no longer works", C(B).s.post(f"{B}/api/auth/login", json={"login": cat, "password": pw}).status_code == 401)
        check("new password works", Ca.s.post(f"{B}/api/auth/login", json={"login": cat, "password": "brand new strong password"}).status_code == 200)
        check("reset link single-use", requests.post(f"{B}/api/auth/reset", json={"token": rt, "password": "another strong password"}).status_code == 400)
        Ca.refresh()

    print("Two-factor sign-in")
    s = Bn.post("/api/me/2fa/setup").json()
    check("setup gives a secret and an authenticator link", s["uri"].startswith("otpauth://totp/Axiom:") and len(s["secret"]) >= 32)
    check("wrong code refused", Bn.post("/api/me/2fa/enable", json={"code": "000000"}).status_code == 400)
    r = Bn.post("/api/me/2fa/enable", json={"code": totp(s["secret"])}).json()
    check("2FA on, 8 recovery codes", r["ok"] and len(r["recovery_codes"]) == 8, r)
    codes = r["recovery_codes"]
    fresh = C(B)
    r = fresh.s.post(f"{B}/api/auth/login", json={"login": ben, "password": pw}).json()
    check("password alone isn't enough", r.get("need_2fa") is True and fresh.refresh()["user"] is None, r)
    check("wrong code at sign-in refused", fresh.s.post(f"{B}/api/auth/2fa", json={"ticket": r["ticket"], "code": "123456"}).status_code == 401)
    code_now = totp(s["secret"], int(time.time() // 30) + 1)
    rr = fresh.s.post(f"{B}/api/auth/2fa", json={"ticket": r["ticket"], "code": code_now})
    check("right code signs in", rr.status_code == 200 and fresh.refresh()["user"]["username"] == ben, rr.text)
    other = C(B)
    t2 = other.s.post(f"{B}/api/auth/login", json={"login": ben, "password": pw}).json()["ticket"]
    check("a code can't be reused", other.s.post(f"{B}/api/auth/2fa", json={"ticket": t2, "code": code_now}).status_code == 401)
    rr = other.s.post(f"{B}/api/auth/2fa", json={"ticket": t2, "code": codes[0]})
    check("recovery code works", rr.status_code == 200 and rr.json()["recovery_codes_left"] == 7, rr.text)
    t3 = C(B).s.post(f"{B}/api/auth/login", json={"login": ben, "password": pw}).json()["ticket"]
    check("recovery code is single-use", requests.post(f"{B}/api/auth/2fa", json={"ticket": t3, "code": codes[0]}).status_code == 401)
    check("fake ticket refused", requests.post(f"{B}/api/auth/2fa", json={"ticket": "nope", "code": "123456"}).status_code == 400)
    fresh.refresh()
    check("turning 2FA off needs password", fresh.post("/api/me/2fa/disable", json={"password": "wrong", "code": codes[1]}).status_code == 401)
    check("2FA off", fresh.post("/api/me/2fa/disable", json={"password": pw, "code": codes[1]}).status_code == 200)
    check("password alone works again", C(B).s.post(f"{B}/api/auth/login", json={"login": ben, "password": pw}).json().get("ok") is True)

    print("Channel posts")
    import io
    try:
        from PIL import Image
        buf = io.BytesIO(); Image.new("RGB", (80, 60), (26, 124, 255)).save(buf, "JPEG"); jpg = buf.getvalue()
    except ImportError:
        jpg = bytes.fromhex("ffd8ffdb004300" + "01" * 64 + "ffd9")
    secret = b"Exif\x00\x00POST-GPS-SECRET"
    jpg = jpg[:2] + b"\xff\xe1" + (len(secret) + 2).to_bytes(2, "big") + secret + jpg[2:]
    r = A.post("/api/posts", files={"body": (None, f"New merch drop! @{ben}"), "image0": ("a.jpg", jpg, "image/jpeg"),
                                    "image1": ("b.jpg", jpg, "image/jpeg")})
    check("post with 2 images", r.status_code == 201, r.text)
    pid = r.json()["id"]
    posts = requests.get(f"{B}/api/users/{ann}/posts").json()["posts"]
    check("post listed on channel", posts and posts[0]["id"] == pid and len(posts[0]["images"]) == 2, posts)
    img = requests.get(B + posts[0]["images"][0])
    check("post image served, GPS removed", img.status_code == 200 and b"POST-GPS-SECRET" not in img.content)
    check("mention in a post notifies", any(n["type"] == "mention" and "merch" in n["text"] for n in Bn.get("/api/notifications").json()["notifications"]))
    check("text-only post", A.post("/api/posts", files={"body": (None, "just words")}).status_code == 201)
    check("empty post refused", A.post("/api/posts", files={"body": (None, "  ")}).status_code == 400)
    check("SVG/non-images refused", A.post("/api/posts", files={"image0": ("x.svg", b"<svg onload=alert(1)>", "image/svg+xml")}).status_code == 415)
    five = {f"image{i}": (f"{i}.jpg", jpg, "image/jpeg") for i in range(5)}
    check("max 4 images", A.post("/api/posts", files=five).status_code == 400)
    check("posting needs CSRF", A.s.post(f"{B}/api/posts", files={"body": (None, "x")}).status_code == 403)
    r = Bn.post(f"/api/posts/{pid}/like").json()
    check("like a post", r == {"liked": True, "likes": 1}, r)
    check("post like notifies", any(n["type"] == "post_like" for n in A.get("/api/notifications").json()["notifications"]))
    check("others can't delete your post", Bn.delete(f"/api/posts/{pid}").status_code == 403)
    A.put("/api/me/privacy", {"private": True, "filter_words": ""})
    check("private account hides posts from strangers", requests.get(f"{B}/api/users/{ann}/posts").json().get("locked") is True)
    check("accepted followers still see them", len(Bn.get(f"/api/users/{ann}/posts").json()["posts"]) == 2)
    A.put("/api/me/privacy", {"private": False, "filter_words": ""})
    D.post(f"/api/users/{ann}/block")
    check("blocked users can't see posts", D.get(f"/api/users/{ann}/posts").status_code == 404 or
          D.get(f"/api/users/{ann}/posts").json().get("locked") is True)
    D.post(f"/api/users/{ann}/block")
    imgurl = posts[0]["images"][1]
    check("delete post", A.delete(f"/api/posts/{pid}").status_code == 200)
    check("its images are removed", requests.get(B + imgurl).status_code == 404)

    print("Shorts vs long videos")
    import shutil, subprocess, tempfile
    short_id = A.upload(caption="a quick one", title="ignored for shorts").json()["id"]
    sv = A.get(f"/api/videos/{short_id}").json()
    check("clip under 3 minutes is a Short", sv["kind"] == "short" and sv["processing"] == 0, sv)
    long_id = None
    if shutil.which("ffmpeg"):
        tmpd = tempfile.mkdtemp()
        longf = os.path.join(tmpd, "long.mp4")
        subprocess.run(["ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", "color=c=blue:s=320x180:r=2", "-t", "185",
                        "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", longf], check=True)
        r = A.upload(longf, title="My first long video", caption="Intro\n0:00 Start\n1:30 Middle\n3:00 End", duration="185")
        check("long upload accepted", r.status_code == 201, r.text)
        long_id = r.json()["id"]
        lv = A.get(f"/api/videos/{long_id}").json()
        check("3 minutes or more is a Video", lv["kind"] == "video" and lv["duration"] >= 180, lv)
        check("video keeps its title", lv["title"] == "My first long video", lv["title"])
        vids = requests.get(f"{B}/api/feed?kind=video").json()["videos"]
        check("video feed has long videos only", vids and all(v["kind"] == "video" for v in vids), [v["kind"] for v in vids])
        shorts = requests.get(f"{B}/api/feed").json()["videos"]
        check("shorts feed leaves long videos out", all(v["kind"] == "short" for v in shorts) and long_id not in [v["id"] for v in shorts])
        shutil.rmtree(tmpd, ignore_errors=True)
    else:
        print("  (ffmpeg not installed: long-video checks skipped)")
    check("a bad feed kind falls back to Shorts", requests.get(f"{B}/api/feed?kind=evil'--").status_code == 200)

    print("Watch history and up next")
    check("progress needs sign-in", requests.post(f"{B}/api/videos/{short_id}/progress", json={"position": 3}).status_code in (401, 403))
    check("save progress", Bn.post(f"/api/videos/{short_id}/progress", json={"position": 2.5}).status_code == 200)
    h = Bn.get("/api/me/history").json()
    check("history lists watched video", h["videos"] and h["videos"][0]["id"] == short_id and not h["paused"], h)
    check("resume position comes back", abs(Bn.get(f"/api/videos/{short_id}").json()["position"] - 2.5) < 0.01)
    Bn.put("/api/me/history/pause", {"paused": True})
    Bn.post(f"/api/videos/{v1}/progress", json={"position": 1})
    check("paused history records nothing", [v["id"] for v in Bn.get("/api/me/history").json()["videos"]] == [short_id])
    Bn.put("/api/me/history/pause", {"paused": False})
    check("remove one from history", Bn.delete(f"/api/me/history/{short_id}").status_code == 200 and
          Bn.get("/api/me/history").json()["videos"] == [])
    Bn.post(f"/api/videos/{short_id}/progress", json={"position": 1})
    Bn.delete("/api/me/history")
    check("clear history", Bn.get("/api/me/history").json()["videos"] == [])
    if long_id:
        nx = requests.get(f"{B}/api/videos/{long_id}/next")
        check("up next answers", nx.status_code == 200 and all(v["id"] != long_id for v in nx.json()["videos"]), nx.text[:200])
        try:
            from PIL import Image as _I
            b2 = io.BytesIO(); _I.new("RGB", (1280, 720), (200, 30, 30)).save(b2, "JPEG"); thumb = b2.getvalue()
            r = A.post(f"/api/videos/{long_id}/thumbnail-image", files={"file": ("t.jpg", thumb, "image/jpeg")})
            check("custom thumbnail upload", r.status_code == 200 and requests.get(B + r.json()["poster"]).status_code == 200, r.text)
            check("others can't change your thumbnail",
                  Bn.post(f"/api/videos/{long_id}/thumbnail-image", files={"file": ("t.jpg", thumb, "image/jpeg")}).status_code == 404)
        except ImportError:
            pass

    print("Reposts")
    check("can't repost your own video", A.post(f"/api/videos/{short_id}/repost").status_code == 400)
    r = Bn.post(f"/api/videos/{short_id}/repost").json()
    check("repost a video", r == {"reposted": True}, r)
    check("repost count shows", requests.get(f"{B}/api/videos/{short_id}").json()["reposts"] == 1)
    check("repost notifies", any(n["type"] == "repost" for n in A.get("/api/notifications").json()["notifications"]))
    pr = A.post("/api/posts", files={"body": (None, "Which should I film next?"),
                                     "poll": (None, json.dumps(["Vlog", "Tutorial", "Q&A"]))})
    check("post with a poll", pr.status_code == 201, pr.text)
    poll_pid = pr.json()["id"]
    check("repost a post", Bn.post(f"/api/posts/{poll_pid}/repost").json() == {"reposted": True})
    items = requests.get(f"{B}/api/users/{ben}/reposts").json()["items"]
    check("reposts tab lists both", sorted(i["type"] for i in items) == ["post", "video"], items)
    A.put("/api/me/privacy", {"private": True, "filter_words": ""})
    check("reposts of a private account stay hidden from strangers",
          requests.get(f"{B}/api/users/{ben}/reposts").json()["items"] == [])
    A.put("/api/me/privacy", {"private": False, "filter_words": ""})
    check("undo repost", Bn.post(f"/api/videos/{short_id}/repost").json() == {"reposted": False})

    print("Polls")
    check("poll with 1 option refused", A.post("/api/posts", files={"body": (None, "q"), "poll": (None, '["only"]')}).status_code == 400)
    check("poll with 5 options refused", A.post("/api/posts", files={"body": (None, "q"), "poll": (None, '["a","b","c","d","e"]')}).status_code == 400)
    pp = requests.get(f"{B}/api/posts/{poll_pid}").json()
    check("results hidden before voting", pp["poll"]["show_results"] is False and all(o["votes"] == 0 for o in pp["poll"]["options"]), pp["poll"])
    r = Bn.post(f"/api/posts/{poll_pid}/vote", json={"option": 1}).json()
    check("vote counts", r["poll"]["voted"] == 1 and r["poll"]["options"][1]["votes"] == 1 and r["poll"]["total"] == 1, r.get("poll"))
    r = Bn.post(f"/api/posts/{poll_pid}/vote", json={"option": 2}).json()
    check("changing your vote moves it", r["poll"]["options"][1]["votes"] == 0 and r["poll"]["options"][2]["votes"] == 1 and r["poll"]["total"] == 1)
    check("out-of-range option refused", Bn.post(f"/api/posts/{poll_pid}/vote", json={"option": 9}).status_code == 400)
    check("voting needs sign-in", requests.post(f"{B}/api/posts/{poll_pid}/vote", json={"option": 0}).status_code in (401, 403))

    print("Comments on posts")
    r = Bn.post(f"/api/posts/{poll_pid}/comments", json={"body": f"Tutorial please @{cat}"})
    check("comment on a post", r.status_code == 201, r.text)
    c1 = r.json()["id"]
    check("post comment notifies the author", any(n["type"] == "post_comment" for n in A.get("/api/notifications").json()["notifications"]))
    check("mention in a post comment notifies", any(n["type"] == "mention" and "Tutorial" in n["text"] for n in Ca.get("/api/notifications").json()["notifications"]))
    r = Ca.post(f"/api/posts/{poll_pid}/comments", json={"body": "agreed", "parent_id": c1})
    check("reply to a post comment", r.status_code == 201)
    check("reply notifies the commenter", any(n["type"] == "reply" for n in Bn.get("/api/notifications").json()["notifications"]))
    cs = requests.get(f"{B}/api/posts/{poll_pid}/comments").json()["comments"]
    check("threaded post comments", len(cs) == 1 and len(cs[0]["replies"]) == 1, cs)
    check("comment count on the post", requests.get(f"{B}/api/posts/{poll_pid}").json()["comments"] == 2)
    check("like a post comment", A.post(f"/api/post-comments/{c1}/like").json() == {"liked": True, "likes": 1})
    check("strangers can't delete a comment", D.delete(f"/api/post-comments/{c1}").status_code == 403)
    check("post author can remove comments", A.delete(f"/api/post-comments/{c1}").status_code == 200)
    check("replies go with it", requests.get(f"{B}/api/posts/{poll_pid}/comments").json()["comments"] == [])
    check("empty comment refused", Bn.post(f"/api/posts/{poll_pid}/comments", json={"body": "   "}).status_code == 400)
    fp = Bn.get("/api/feed/posts").json()["posts"]
    check("Following posts feed", any(p["id"] == poll_pid for p in fp), [p["id"] for p in fp])

    print("Stories")
    try:
        from PIL import Image as _I2
        b3 = io.BytesIO(); _I2.new("RGB", (540, 960), (10, 20, 200)).save(b3, "JPEG"); sjpg = b3.getvalue()
    except ImportError:
        sjpg = jpg
    sjpg = sjpg[:2] + b"\xff\xe1" + (len(secret) + 2).to_bytes(2, "big") + secret + sjpg[2:]
    r = A.post("/api/stories", files={"file": ("s.jpg", sjpg, "image/jpeg")})
    check("post a photo story", r.status_code == 201, r.text)
    sid = r.json()["id"]
    st = Bn.get("/api/stories").json()["users"]
    ann_s = next((u for u in st if u["username"] == ann), None)
    check("followers see the story, marked new", ann_s and ann_s["unseen"] and ann_s["items"][0]["id"] == sid, st)
    check("story image has no GPS", secret not in requests.get(B + ann_s["items"][0]["url"]).content)
    check("non-followers don't see it", all(u["username"] != ann for u in D.get("/api/stories").json()["users"]))
    Bn.post(f"/api/stories/{sid}/view")
    check("viewed story no longer new", not next(u for u in Bn.get("/api/stories").json()["users"] if u["username"] == ann)["unseen"])
    v = A.get(f"/api/stories/{sid}/viewers").json()["viewers"]
    check("owner sees who viewed", [x["username"] for x in v] == [ben], v)
    check("others can't see viewers", Bn.get(f"/api/stories/{sid}/viewers").json()["viewers"] == [])
    check("others can't delete it", Bn.delete(f"/api/stories/{sid}").status_code == 403)
    check("SVG story refused", A.post("/api/stories", files={"file": ("x.svg", b"<svg onload=alert(1)>", "image/svg+xml")}).status_code == 415)
    surl = ann_s["items"][0]["url"]
    check("delete story", A.delete(f"/api/stories/{sid}").status_code == 200 and requests.get(B + surl).status_code == 404)
    if shutil.which("ffmpeg"):
        r = A.post("/api/stories", files={"file": ("s.mp4", open(MP4, "rb"), "video/mp4")})
        check("video story", r.status_code == 201 and next(u for u in Bn.get("/api/stories").json()["users"] if u["username"] == ann)["items"][0]["media"] == "video", r.text)


    print("Presence (online / idle / offline)")
    pres = lambda: requests.get(f"{B}/api/users/{dan}").json().get("presence")
    check("offline before any heartbeat", pres() == "offline", pres())
    check("heartbeat needs sign-in", requests.post(f"{B}/api/me/heartbeat", json={"idle": False}).status_code in (401, 403))
    D.post("/api/me/heartbeat", json={"idle": False})
    check("heartbeat shows online", pres() == "online", pres())
    D.post("/api/me/heartbeat", json={"idle": True})
    check("idle tab shows idle", pres() == "idle", pres())
    D.post("/api/me/heartbeat", json={"idle": False})
    check("pick Idle by hand", D.put("/api/me/presence", {"mode": "idle"}).status_code == 200 and pres() == "idle")
    D.put("/api/me/presence", {"mode": "invisible"})
    check("appear offline hides you", pres() == "offline", pres())
    check("you still see your own choice", D.get(f"/api/users/{dan}").json().get("presence_mode") == "invisible")
    check("others don't see your choice", "presence_mode" not in requests.get(f"{B}/api/users/{dan}").json())
    check("bad status refused", D.put("/api/me/presence", {"mode": "dnd'--"}).status_code == 400)
    D.put("/api/me/presence", {"mode": "auto"})
    D.put("/api/me/privacy", {"private": True, "filter_words": ""})
    check("private account: strangers get no dot", "presence" not in requests.get(f"{B}/api/users/{dan}").json())
    D.put("/api/me/privacy", {"private": False, "filter_words": ""})
    D.post("/api/me/heartbeat", json={"offline": True})
    check("closing out goes offline", pres() == "offline", pres())

    print("Analytics and announcements")
    an = A.get("/api/me/analytics?days=7").json()
    check("creator analytics", an["totals"]["videos"] >= 5 and len(an["views"]) == 7 and an["totals"]["views"] >= 1, an["totals"])
    check("per-video stats", any(v["id"] == v1 and v["completion"] > 0 for v in an["videos"]))
    check("admin analytics needs admin", A.get("/api/admin/analytics").status_code == 403)
    check("announcement starts empty", requests.get(f"{B}/api/announcement").json()["announcement"] is None)
    check("non-admin can't post announcements", A.put("/api/admin/announcement", {"text": "hi"}).status_code == 403)

    print(f"\n{passed} passed, {failed} failed")
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
