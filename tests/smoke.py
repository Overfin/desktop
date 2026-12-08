#!/usr/bin/env python3
"""The app, started in a virtual screen, plays a test file.

A local server serves a test page and a short video made by ffmpeg. The app
opens the page (--smoke URL); the page calls OverfinNative, and the app
prints what the page said and what its player reported (Site::smoke_log).
The test passes when the page's calls arrived and the video played.

Usage: tests/smoke.py path/to/overfin-desktop
Needs xvfb-run, ffmpeg, dbus-run-session.
"""

import http.server
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

TIMEOUT = 60

PAGE = """<!doctype html>
<html><head><meta charset="utf-8"><meta name="overfin-titlebar"><title>smoke</title></head>
<body style="background:transparent">
<script>
  const n = window.OverfinNative;
  if (n) {
    const bar = getComputedStyle(document.documentElement).getPropertyValue('--overfin-titlebar-height').trim();
    n.metadata(JSON.stringify({ title: 'canPlay ' + n.canPlay('video/x-matroska; codecs="avc1.64001f, mp4a.40.2"') + ' hdr ' + (window.OverfinApp ? OverfinApp.hdr() : 'none') + ' bar ' + bar }));
    n.controls(false);
    n.load(location.origin + '/test.mkv', true, 0);
    // Full screen, then Esc leaves it (the app's, as the page sees it).
    document.addEventListener('fullscreenchange', () => {
      if (document.fullscreenElement) window.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape' }));
    });
    document.documentElement.requestFullscreen();
  }
</script>
</body></html>
"""


def make_video(path):
    subprocess.run(
        ["ffmpeg", "-loglevel", "error", "-y",
         "-f", "lavfi", "-i", "testsrc=size=320x240:rate=25",
         "-f", "lavfi", "-i", "sine=frequency=440",
         "-t", "8", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", path],
        check=True, timeout=120)


def serve(root):
    class Quiet(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=root, **kw)

        def log_message(self, *a):
            pass

    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Quiet)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    return httpd


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    app = os.path.abspath(sys.argv[1])
    for tool in ("xvfb-run", "ffmpeg", "dbus-run-session"):
        if shutil.which(tool) is None:
            print(f"smoke: {tool} missing")
            return 1

    with tempfile.TemporaryDirectory() as tmp:
        site = os.path.join(tmp, "site")
        home = os.path.join(tmp, "home")
        os.makedirs(site)
        os.makedirs(home)
        with open(os.path.join(site, "index.html"), "w") as f:
            f.write(PAGE)
        make_video(os.path.join(site, "test.mkv"))
        httpd = serve(site)
        url = f"http://127.0.0.1:{httpd.server_address[1]}/"

        # The person's own settings and data stay untouched.
        env = dict(os.environ,
                   HOME=home,
                   XDG_CONFIG_HOME=os.path.join(home, "config"),
                   XDG_DATA_HOME=os.path.join(home, "data"),
                   XDG_CACHE_HOME=os.path.join(home, "cache"),
                   XDG_STATE_HOME=os.path.join(home, "state"),
                   GDK_BACKEND="x11",
                   LIBGL_ALWAYS_SOFTWARE="1",
                   WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS="1")
        env.pop("WAYLAND_DISPLAY", None)
        # With a window manager (openbox), the window goes full screen for
        # real; without one, the full screen check is skipped.
        wm = shutil.which("openbox")
        inner = ["dbus-run-session", "--", app, "--smoke", url]
        if wm:
            inner = ["sh", "-c", 'openbox --sm-disable >/dev/null 2>&1 & sleep 1; exec "$@"', "sh"] + inner
        proc = subprocess.Popen(
            ["xvfb-run", "-a", "-s", "-screen 0 1280x720x24"] + inner,
            env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
            start_new_session=True)

        seen = {"titlebar": False, "controls": False, "metadata": None, "load": False,
                "playing": False, "time": 0, "width": 0, "fullscreen": []}
        lines = []

        def read():
            for line in proc.stdout:
                lines.append(line.rstrip())
                if line.startswith("smoke message "):
                    msg = json.loads(line[len("smoke message "):])
                    fn, args = msg.get("fn"), msg.get("args", [])
                    if fn == "titlebar":
                        seen["titlebar"] = args == [True]
                    elif fn == "controls":
                        seen["controls"] = args == [False]
                    elif fn == "metadata":
                        seen["metadata"] = json.loads(args[0]).get("title")
                    elif fn == "fullscreen":
                        seen["fullscreen"].append(args == [True])
                    elif fn == "load":
                        seen["load"] = True
                elif line.startswith("smoke report "):
                    rep = json.loads(line[len("smoke report "):])
                    if "playing" in rep["events"]:
                        seen["playing"] = True
                    seen["time"] = max(seen["time"], rep["state"]["time"])
                    seen["width"] = max(seen["width"], rep["state"]["width"])

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        done = lambda: (not wm or len(seen["fullscreen"]) >= 2) and seen["playing"] and seen["time"] >= 2000 and seen["titlebar"] and seen["controls"] and seen["metadata"]
        end = time.monotonic() + TIMEOUT
        while time.monotonic() < end and proc.poll() is None and not done():
            time.sleep(0.2)
        ended_early = proc.poll() is not None
        try:
            os.killpg(proc.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid, signal.SIGKILL)
            proc.wait()
        reader.join(timeout=5)
        httpd.shutdown()

    checks = [
        ("the page's marker arrived", seen["titlebar"]),
        ("controls(false) arrived", seen["controls"]),
        ("canPlay answered 'probably'", (seen["metadata"] or "").startswith("canPlay probably ")),
        ("the app shows HDR10 and HLG", ' hdr ["hdr10","hlg"] ' in (seen["metadata"] or "")),
        ("the page has the bar's height", re.search(r" bar [1-9][0-9]*px$", seen["metadata"] or "") is not None),
        ("load arrived", seen["load"]),
        ("the player reported playing", seen["playing"]),
        ("the video played 2 s", seen["time"] >= 2000),
        ("the picture has its size", seen["width"] == 320),
    ]
    if wm:
        checks.append(("full screen, then Esc left it", seen["fullscreen"] == [True, False]))
    else:
        print("smoke: skip full screen and Esc (no window manager: openbox)")
    ok = all(passed for _, passed in checks)
    for name, passed in checks:
        print(f"smoke: {'ok  ' if passed else 'FAIL'} {name}")
    if not ok:
        if ended_early:
            print("smoke: the app ended by itself")
        print("smoke: the app's output:")
        for line in lines[-60:]:
            print("  " + line)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
