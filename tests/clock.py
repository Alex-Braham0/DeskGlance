"""A pretend clock that runs the real clock code on this PC.
    .venv/Scripts/python tests/clock.py             open http://127.0.0.1:8097
    .venv/Scripts/python tests/clock.py --port 8096 --id b00002     a second clock
    .venv/Scripts/python tests/clock.py --look glass    its page in a design's look: neutral, glass or desktop
What it saves goes in tests/data, and survives a restart as on a real clock."""
import argparse, ctypes, glob, json, os, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

HERE = Path(__file__).resolve().parent
FIRMWARE = HERE.parent / "firmware"
OUT = HERE / "build"
SOURCES = [HERE / "bridge.cpp", *(FIRMWARE / "lib/ms_core/src").glob("*.cpp"), *(FIRMWARE / "lib/ms_claude/src").glob("*.cpp")]


def build():
    subprocess.run([sys.executable, str(FIRMWARE / "tools/make_assets.py")], check=True)
    headers = [*(FIRMWARE / "lib").glob("ms_*/src/*.h")]
    newest = max(f.stat().st_mtime for f in [*SOURCES, *headers, Path(__file__)])
    made = sorted(OUT.glob("clock-*.dll"), key=os.path.getmtime)
    if made and made[-1].stat().st_mtime > newest:
        return made[-1]
    arduino_json = FIRMWARE / "libraries/ArduinoJson"
    if not arduino_json.is_dir():
        sys.exit("ArduinoJson not found. Fetch it once: .venv/Scripts/python firmware/tools/get_libraries.py")
    OUT.mkdir(exist_ok=True)
    for old in [*made, *(f for f in OUT.glob("clock-*.pdb") if not f.with_suffix(".dll").exists())]:
        try: old.unlink()
        except OSError: pass  # another clock is using it
    cxx = [sys.executable, "-m", "ziglang", "c++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-fno-exceptions", "-fsanitize=undefined",
           "-DARDUINOJSON_USE_DOUBLE=0", "-DARDUINOJSON_ENABLE_STD_STRING=1",
           *(f"-I{FIRMWARE / 'lib' / lib / 'src'}" for lib in ("ms_core", "ms_claude", "ms_glass", "ms_desktop")), "-isystem", str(arduino_json)]
    newest_header = max(f.stat().st_mtime for f in [*headers, Path(__file__)])

    def one(source):
        obj = OUT / (source.stem + ".o")
        if not obj.exists() or obj.stat().st_mtime <= max(newest_header, source.stat().st_mtime):
            r = subprocess.run([*cxx, "-c", str(source), "-o", str(obj)], capture_output=True, text=True, encoding="utf-8")
            print(r.stderr[:6000], end="")
            if r.returncode:
                obj.unlink(missing_ok=True)
                return None
        return str(obj)

    with ThreadPoolExecutor(4) as pool:
        objects = list(pool.map(one, SOURCES))
    if None in objects:
        sys.exit("compile failed")
    dll = OUT / f"clock-{time.time_ns() // 1000000}.dll"
    r = subprocess.run([*cxx, "-shared", *objects, "-o", str(dll)])
    if r.returncode:
        sys.exit("compile failed")
    return dll


def load(dll):
    lib = ctypes.CDLL(str(dll))
    p, s, i, n = ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_int64
    lib.clock_new.restype, lib.clock_new.argtypes = p, [s, s, s, s]
    lib.clock_free.argtypes, lib.clock_set.argtypes = [p], [p, i, i]
    lib.clock_saved.restype, lib.clock_saved.argtypes = s, [p]
    lib.clock_step.restype, lib.clock_step.argtypes = s, [p, n]
    lib.clock_handle.restype = ctypes.POINTER(ctypes.c_char)
    lib.clock_handle.argtypes = [p, n, s, s, s, s, s, s, s, i, ctypes.POINTER(i), ctypes.POINTER(i), s]
    return lib


class Clock:
    """The clock's code with nothing around it. Time only moves when you say so."""

    def __init__(self, lib, id="a00001", address="127.0.0.1:8097", saved=None, look="neutral"):
        self.lib, self.address, self.lock = lib, address, threading.Lock()
        self.p = lib.clock_new(id.encode(), address.encode(), json.dumps(saved or {}).encode(), look.encode())

    def close(self):
        self.lib.clock_free(self.p)

    def saved(self):
        with self.lock:
            return json.loads(self.lib.clock_saved(self.p))

    def set(self, minute=-1, storage_full=False):
        with self.lock:
            self.lib.clock_set(self.p, minute, storage_full)

    def step(self, now):
        with self.lock:
            return json.loads(self.lib.clock_step(self.p, now))

    def request(self, now, method, path, body=b"", authorization="", host=None, origin=""):
        if isinstance(body, dict):
            body = json.dumps(body).encode()
        u = urlsplit(path)
        argument = parse_qs(u.query).get("id", [""])[0]
        status, length, kind = ctypes.c_int(), ctypes.c_int(), ctypes.create_string_buffer(64)
        with self.lock:
            r = self.lib.clock_handle(self.p, now, method.encode(), u.path.encode(), argument.encode(), authorization.encode(),
                                      (host or self.address).encode(), origin.encode(), body, len(body), status, length, kind)
            return status.value, ctypes.string_at(r, length.value), kind.value.decode()


class Served(Clock):
    """A clock on the network, running in real time."""

    def __init__(self, lib, port=0, id="a00001", folder=None, look="neutral"):
        outer = self

        class Handler(BaseHTTPRequestHandler):
            def any(self):
                size = int(self.headers.get("Content-Length") or 0)
                body = self.rfile.read(min(size, 1_000_000))
                get = lambda name: (self.headers.get(name) or "").replace("localhost:", "127.0.0.1:")  # the same place on this PC
                status, out, kind = outer.request(outer.now(), self.command, self.path, body, get("Authorization"), get("Host") or "-", get("Origin"))
                outer.heard.append((time.time(), self.path, body))
                outer.keep()
                time.sleep(outer.slow)
                if outer.mute: return self.connection.close()
                self.send_response(status)
                if status == 401 and not get("Authorization").startswith("Bearer"):
                    self.send_header("WWW-Authenticate", 'Basic realm="DeskGlance"')
                self.send_header("Content-Type", kind)
                self.send_header("Content-Length", str(len(out)))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(out)

            do_GET = do_POST = do_DELETE = any

            def log_message(self, *_):
                pass

        self.file = Path(folder) / f"{id}.json" if folder else None
        self.kept = json.loads(self.file.read_text()) if self.file and self.file.exists() else {}
        self.server = ThreadingHTTPServer(("127.0.0.1", port), Handler)  # this PC only
        self.server.daemon_threads = True
        self.server.handle_error = lambda *_: None  # a sender hanging up early is normal
        self.started, self.heard, self.screens, self.running = time.monotonic(), [], [], True
        self.full = self.mute = False  # full: pretend it can save nothing. mute: it hears and does everything, but its answers get lost
        self.slow = 0  # seconds before each answer
        super().__init__(lib, id, f"127.0.0.1:{self.server.server_address[1]}", self.kept, look)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        threading.Thread(target=self.run, daemon=True).start()

    def now(self):
        return int((time.monotonic() - self.started) * 1000)

    def keep(self):
        saved = self.saved()
        if self.file and saved != self.kept:
            self.file.parent.mkdir(parents=True, exist_ok=True)
            self.file.write_text(json.dumps(saved))
        self.kept = saved

    def run(self):
        while self.running:
            t = datetime.now()
            self.set(t.hour * 60 + t.minute, self.full)
            s = self.step(self.now())
            key = (s["scene"], s["project"], s["detail"], s["waiting"])
            if not self.screens or self.screens[-1][1] != key:
                self.screens.append((time.time(), key))
            time.sleep(0.03)

    def stop(self):
        self.running = False
        self.server.shutdown()
        self.server.server_close()


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("--port", type=int, default=8097)
    a.add_argument("--id", default="a00001")
    a.add_argument("--look", choices=("neutral", "glass", "desktop"), default="neutral", help="how the page looks")
    a = a.parse_args()
    clock = Served(load(build()), a.port, a.id, HERE / "data", a.look)
    print(f"Pretend clock {a.id}: open http://{clock.address}", flush=True)
    shown = 0
    while True:
        time.sleep(0.1)
        for at, (scene, project, detail, waiting) in clock.screens[shown:]:
            print(datetime.fromtimestamp(at).strftime("%H:%M:%S"), scene, project, detail, f"({waiting} waiting)" if waiting > 1 else "", flush=True)
            shown += 1
