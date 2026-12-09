#!/usr/bin/env python3
"""Fill a local Axiom server with demo accounts and generated videos, for development.

Needs ffmpeg on PATH. Never run this against a production site.
    python3 scripts/seed_demo.py --base http://127.0.0.1:8080
"""
import argparse
import os
import secrets
import subprocess
import tempfile

import requests

CLIPS = [
    ("demo_nova", "Nova Reyes", "mandelbrot=size=540x960:rate=30", "zooming into infinity #math #art"),
    ("demo_kai", "Kai Okafor", "life=size=540x960:rate=12:mold=10:ratio=0.2:death_color=#101018:life_color=#3de0ff", "game of life, no players required #creativecoding"),
    ("demo_mira", "Mira Lund", "gradients=size=540x960:rate=30:speed=0.02:n=4", "colour study for my next mural #design #calm"),
    ("demo_theo", "Theo Park", "cellauto=size=540x960:rate=30:rule=110", "rule 110 is Turing complete. wild. #math #science"),
    ("demo_juno", "Juno Vale", "testsrc2=size=540x960:rate=30", "calibrating my camera before the shoot #behindthescenes"),
    ("demo_sol", "Sol Ibarra", "mandelbrot=size=540x960:rate=30:start_scale=1.5:end_scale=0.02:inner=convergence", "the drop at 0:03 #music #dance"),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="http://127.0.0.1:8080")
    ap.add_argument("--seconds", type=int, default=6)
    a = ap.parse_args()
    tmp = tempfile.mkdtemp()
    sessions = []
    for username, name, src, caption in CLIPS:
        out = os.path.join(tmp, username + ".mp4")
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", src, "-t", str(a.seconds),
                        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out], check=True)
        s = requests.Session()
        pw = secrets.token_urlsafe(16)
        r = s.post(a.base + "/api/auth/signup",
                   json={"username": username, "display_name": name, "email": username + "@example.com", "password": pw})
        if r.status_code == 409:
            print(f"{username} already exists, skipping")
            continue
        r.raise_for_status()
        csrf = s.get(a.base + "/api/auth/me").json()["csrf"]
        with open(out, "rb") as f:
            r = s.post(a.base + "/api/videos", headers={"X-CSRF-Token": csrf},
                       files={"file": (username + ".mp4", f, "video/mp4"), "caption": (None, caption)})
        r.raise_for_status()
        sessions.append((s, csrf))
        print(f"@{username} posted video {r.json()['id']}")
    # A few likes and follows so counts aren't all zero.
    feed = requests.get(a.base + "/api/feed").json()["videos"]
    for i, (s, csrf) in enumerate(sessions):
        for v in feed[: (i % 4) + 1]:
            s.post(f"{a.base}/api/videos/{v['id']}/like", headers={"X-CSRF-Token": csrf})
        if feed:
            s.post(f"{a.base}/api/users/{feed[0]['author']['username']}/follow", headers={"X-CSRF-Token": csrf})
    print("Done. Demo accounts have random passwords and are for display only.")


if __name__ == "__main__":
    main()
