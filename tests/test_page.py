"""The screen's own pages in a real, hidden browser:  .venv/Scripts/python tests/test_page.py [settings updates]
settings: against the pretend screen, which runs the real code behind the page.
updates:  the Wi-Fi and updates page, against stand-in answers, as only the chip has the real ones (test_virtual.py checks those).
Needs Node, and Edge or Chrome."""
import json, re, shutil, subprocess, sys, tempfile, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import clock as sandbox
from check import check, run

HERE = Path(__file__).resolve().parent
FIRMWARE = HERE.parent / "firmware"
BROWSERS = [Path(p) for p in ("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "C:/Program Files/Google/Chrome/Application/chrome.exe")]


def browse(part, address, count, words={}):
    folder = tempfile.mkdtemp(prefix="deskglance-page-")
    try:
        p = subprocess.Popen(["node", str(HERE / "browse_page.mjs"), part, address, folder], stdout=subprocess.PIPE, text=True, encoding="utf-8")
        n = 0
        for line in p.stdout:
            m = re.match(r"(ok|FAILED) (.*)", line)
            if m: check(f"{part}: {m[2]}", m[1] == "ok"); n += 1
            elif line.strip() in words: words[line.strip()]()
            else: print("  " + line.rstrip(), flush=True)
        p.wait(20)
        check(f"{part}: it got to the end", n == count, n)
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def settings():
    clock = sandbox.Served(sandbox.load(sandbox.build()), id="e00001")
    browse("settings", f"http://{clock.address}/", 25, {"FULL": lambda: setattr(clock, "full", True), "ROOM": lambda: setattr(clock, "full", False), "GONE": clock.stop})


class Chip(BaseHTTPRequestHandler):
    """What the chip's web server answers, for a few made-up files and passwords."""
    now = {"online": True, "address": "10.0.0.7", "trying": False, "problem": "", "integration": "Claude", "design": "Liquid Glass", "version": "0.1.0", "room": 786432, "trial": False, "undone": False,
           "rescue": False, "health": {"up": 9, "start": "switched on", "free": 61440, "lowest": 51200, "piece": 40960, "frame": 60, "slowest": 80}}

    def answer(self, status, body, kind="application/json"):
        body = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/api/v1/wifi/state": return self.answer(200, self.now)
        if self.path == "/api/v1/wifi": return self.answer(200, [{"name": "Home", "signal": -40, "open": False}, {"name": "Cafe", "signal": -70, "open": True}])
        style = "".join((FIRMWARE / f).read_text(encoding="utf-8") for f in ("lib/ms_core/page.css", "lib/ms_glass/glass_page.css"))
        self.answer(200, (FIRMWARE / "device/wifi_page.html").read_text(encoding="utf-8").replace("<!--style-->", style).encode(), "text/html; charset=utf-8")

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"] or 0))
        if self.path == "/api/v1/wifi":
            password = json.loads(body)["password"]
            if password == "short": return self.answer(400, {"message": "Wi-Fi passwords have 8 to 63 characters. Leave it empty if the network has none."})
            wrong = password == "wrong password"
            self.now.update(online=not wrong, problem="Wrong password" if wrong else "")
        elif self.path == "/api/v1/previous": return self.answer(400, {"message": "There is no previous DeskGlance version to go back to."})
        elif len(body) == 1000: return self.answer(400, {"message": "That file is damaged. The screen still runs the same version."})
        elif len(body) == 2000 and "anyway" not in self.path: return self.answer(400, {"foreign": True, "message": "That file isn't a DeskGlance version for this screen."})
        else: self.now.update(undone=len(body) == 3000, rescue=len(body) == 4000)
        self.answer(200, {"ok": True})

    def log_message(self, *_): pass


def updates():
    server = ThreadingHTTPServer(("127.0.0.1", 0), Chip)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    browse("updates", f"http://127.0.0.1:{server.server_port}/", 15)
    server.shutdown()


if __name__ == "__main__":
    if not any(b.exists() for b in BROWSERS):
        sys.exit("Needs Edge or Chrome")
    parts = dict(settings=settings, updates=updates)
    run(*(parts[a] for a in sys.argv[1:] or parts))
