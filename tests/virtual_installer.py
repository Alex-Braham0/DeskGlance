"""A simulated screen as the factory leaves it, with the real installer on it.
    .venv/Scripts/python tests/virtual_installer.py [what it should do wrong]     start one, with a list to choose from
Build first: .venv/Scripts/python firmware/installer/make.py virtual virtual_rehearsal, and firmware/device's "virtual".
The factory program itself is not here: our own firmware stands in for it. The stand-in starts whatever happens to its files, and the
real one does not: without them it stops before Wi-Fi, and only a cable can save the screen. That broke a real one on 2026-12-26. So
Box checks, each time the stand-in has run, that every byte of those files is there."""
import binascii, functools, hashlib, http.server, json, re, shutil, struct, subprocess, sys, threading, time
from functools import reduce
from pathlib import Path
from check import check
from virtual import ADDRESS, EFUSE, HERE, Virtual

PROJECT = HERE.parent
sys.path.insert(0, str(PROJECT / "firmware/installer"))
from assets import table  # noqa: E402

BUILT = PROJECT / "firmware/installer/.pio/build"
CACHE = HERE / "build/installer"
CACHE.mkdir(parents=True, exist_ok=True)
FACTORY, NEW = table(PROJECT / "firmware/installer/partitions_factory.csv"), table(PROJECT / "firmware/partitions/deskglance_4mb.csv")
SLOT_1, FACTORY_SLOT_2, SLOT_2 = 0x10000, 0xD0000, 0x190000
crc = lambda b: binascii.crc32(b, 0xFFFFFFFF)


def seal(data):
    """Puts a program's checksums right after a change."""
    data, at, total = bytearray(data), 24, 0xEF
    for _ in range(data[1]):
        size = struct.unpack_from("<I", data, at + 4)[0]
        total = reduce(lambda a, b: a ^ b, data[at + 8:at + 8 + size], total)
        at += 8 + size
    end = (at + 16) // 16 * 16
    data[at:end] = bytes(end - at - 1) + bytes([total])
    return bytes(data[:end]) + hashlib.sha256(data[:end]).digest()


def marked(data, marker, words):
    at = data.index(marker) + len(marker)
    return seal(data[:at] + words.encode().ljust(14, b"\0") + data[at + 14:])


def installer(fault="none", build="virtual"):
    return marked((BUILT / build / "firmware.bin").read_bytes(), b"INSTALLER-FAULT:", fault)


@functools.lru_cache
def ordinary():
    """Our normal firmware for the simulated chip. A copy is kept, as another session may be building it at any moment."""
    kept = CACHE / "ordinary.bin"
    try:
        data = (PROJECT / "firmware/device/.pio/build/virtual/firmware.bin").read_bytes()
        if data[-32:] == hashlib.sha256(data[:-32]).digest() and (not kept.exists() or kept.read_bytes() != data):
            kept.write_bytes(data)
    except OSError:
        pass
    return kept.read_bytes()


def firmware(name="chosen", size=0):
    """That firmware under another name, padded to at least `size`."""
    data = ordinary()
    if size > len(data):
        at = 24
        for _ in range(data[1]):
            at += 8 + struct.unpack_from("<I", data, at + 4)[0]
        extra = (size - len(data) + 3) // 4 * 4
        data = data[:1] + bytes([data[1] + 1]) + data[2:at] + struct.pack("<II", 0, extra) + hashlib.sha256(b"x").digest() * (extra // 32) + bytes(extra % 32) + data[at:]
    return marked(data, b"DESKGLANCE-FAULT:", name)


def storage(name="Home", password="right password"):
    """The small settings area as Espressif's Wi-Fi driver writes it (their documented format, version 2)."""
    entries = []
    def entry(space, kind, span, chunk, key, data):
        head, rest = bytes([space, kind, span, chunk]), key.encode().ljust(16, b"\0") + data.ljust(8, b"\xff")
        entries.append(head + struct.pack("<I", crc(head + rest)) + rest)
    def blob(key, data):
        padded = data.ljust((len(data) + 31) // 32 * 32, b"\xff")
        entry(1, 0x42, 1 + len(padded) // 32, 0, key, struct.pack("<HHI", len(data), 0xFFFF, crc(data)))
        entries.extend(padded[i:i + 32] for i in range(0, len(padded), 32))
        entry(1, 0x48, 1, 255, key, struct.pack("<IBBH", len(data), 1, 0, 0xFFFF))
    if name:
        entry(0, 1, 1, 255, "nvs.net80211", b"\x01")
        blob("sta.ssid", struct.pack("<I", len(name)) + name.encode().ljust(32, b"\0"))
        blob("sta.pswd", password.encode().ljust(65, b"\0"))
    head = struct.pack("<IB", 0, 0xFE) + b"\xff" * 19
    used = (1 << 256) - 1
    for i in range(len(entries)):
        used &= ~(1 << 2 * i)
    page = struct.pack("<I", 0xFFFFFFFE) + head + struct.pack("<I", crc(head)) + used.to_bytes(32, "little") + b"".join(entries)
    return page.ljust(0x5000, b"\xff")


def choice(slot):
    """The setting that says which slot starts."""
    if slot == 1:
        return b"\xff" * 0x2000
    return (struct.pack("<I", 2) + b"\xff" * 24 + struct.pack("<I", crc(struct.pack("<I", 2)))).ljust(0x2000, b"\xff")


class Box(Virtual):
    """As the factory leaves it, after the installer was uploaded: the factory's program in one slot and the installer in the other.
    `app`: another program instead of the installer. `factory`: False for none, or another program.
    `files`: False if an earlier upload has already gone over the factory program's own files."""
    def __init__(self, name, fault="none", build="virtual", layout=FACTORY, slot=2, wifi=None, factory=True, more=(), app=None, fast=False, once=False, files=True):
        self.fast, self.once = fast, once
        self.more, self.folder = more, CACHE / name
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.mkdir(parents=True)
        flash = bytearray(b"\xff" * 0x400000)
        second = SLOT_2 if layout == NEW else FACTORY_SLOT_2
        photos = bytearray(bytes(range(256)) * 0x2700)
        for block in (0, 0x1000): photos[block + 8:block + 16] = b"littlefs" if files else b"\xff" * 8  # how that file system starts, seen in a real one
        self.whole, self.layout = files, layout
        parts = [(0, (BUILT / build / "bootloader.bin").read_bytes()), (0x8000, layout), (0x9000, storage() if wifi is None else wifi), (0xE000, choice(1 if fault is None else slot))]
        if layout != NEW: parts.append((SLOT_2, photos))
        if factory: parts.append((second if slot == 1 else SLOT_1, factory if isinstance(factory, bytes) else firmware("factory")))
        if fault is not None: parts.append((SLOT_1 if slot == 1 else second, app or installer(fault, build)))
        for at, part in parts:
            flash[at:at + len(part)] = part
        (self.folder / "flash.bin").write_bytes(flash)
        (self.folder / "efuse.bin").write_bytes(EFUSE)
        self.first = bytes(flash)
        self.lines, self.process = [], None
        self.on()

    def off(self):
        ran = self.find(FACTORY_RUNS, getattr(self, "mark", 0)) and self.layout == FACTORY
        super().off()
        if ran: check(f"{self.folder.name}: the factory program was only started with all its files", self.whole and self.flash(SLOT_2) == self.first[SLOT_2:])
        check(f"{self.folder.name}: the words fit on the screen", not self.find("TOO WIDE"), self.find("TOO WIDE"))
        (self.folder / "log.txt").write_text("\n".join(f"{at % 1000:7.2f} {l}" for at, l in self.lines), encoding="utf-8")

    def flash(self, at=0, size=0x400000):
        with open(self.folder / "flash.bin", "rb") as f:
            f.seek(at)
            return f.read(size)

    def again(self, wait=0.5, once=None):
        """Off and on. Also used in place of the chip's own restart into a different program, which QEMU can't do."""
        if self.once and wait: self.left(10)
        else: time.sleep(wait)
        self.off()
        time.sleep(0.2)
        self.mark = len(self.lines)
        self.on(once)

    def json(self, path, body=None, timeout=60, **headers):
        try:
            status, out = self.request("GET" if body is None else "POST", path, body or b"", timeout=timeout, **headers)
            return status, json.loads(out or b"{}")
        except (OSError, ValueError, http.client.HTTPException) as e:
            return 0, {"message": repr(e)}

    def state(self):
        return self.json("/api/state", timeout=4)[1]

    def online(self, seconds=40):
        end = time.time() + seconds
        while time.time() < end:
            if self.state().get("online"):
                return True
            time.sleep(0.2)
        return False

    def send(self, data, sha256=""):
        return self.json("/api/firmware", data, X_Sha256=sha256)

    def install(self, data, anyway=False):
        return self.json("/api/install", (hashlib.sha256(data).hexdigest() + ("\nanyway" if anyway else "")).encode())

    def started(self, pattern, seconds=20):
        """Did this program start since the last time it was switched off and on?"""
        return bool(self.wait(pattern, seconds, getattr(self, "mark", 0)))


FACTORY_RUNS, INSTALLER_RUNS, CHOSEN_RUNS = r"START slot=app\d .*fault=factory", r"START installer", r"START slot=app1 .*fault=chosen"


def site(files, port=0):
    """What GitHub Pages would serve, with the header it sends that lets our page read it."""
    class Pages(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            data = files.get(self.path.split("?")[0])
            self.send_response(200 if data is not None else 404)
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Content-Length", str(len(data or b"")))
            self.end_headers()
            self.wfile.write(data or b"")
        def log_message(self, *a): pass
    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Pages)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def example():
    """A small site: a list, and files that really run on the simulated chip."""
    files, versions = {}, []
    def version(number, state, *pairs):
        rows = []
        for integration, design in pairs:
            data = firmware("chosen" if number == "0.2.0" else "other")
            name = f"files/{integration}-{design}-{number}.bin"
            files["/" + name] = data
            rows.append({"integration": integration, "design": design, "board": "SDC2", "layout": 1, "file": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
        versions.append({"number": number, "state": state, "files": rows})
    version("0.3.0", "test", ("claude", "liquid-glass"))
    version("0.2.0", "ready", ("claude", "liquid-glass"), ("claude", "y2k-desktop"), ("server", "any"))
    version("0.1.0", "ready", ("claude", "liquid-glass"))
    for name, script in (("liquid-glass", "glass_web.py"), ("y2k-desktop", "desktop_web.py")):
        built = PROJECT / f"tests/build/{name}.wasm"
        if not built.exists(): subprocess.run([sys.executable, str(PROJECT / "tests" / script)], check=True, stdout=subprocess.DEVNULL)
        files[f"/{name}.wasm"] = built.read_bytes()
    files["/list.json"] = json.dumps({"format": 1, "later": "something new", "integrations": [
        {"id": "claude", "name": "Claude", "about": "Your Claude Code sessions, and when one needs you", "needs": "Works by itself"},
        {"id": "spotify", "name": "Spotify", "about": "What's playing now", "needs": "Works by itself"},
        {"id": "server", "name": "My server", "about": "Whatever your DeskGlance server sends", "needs": "Needs a server at home"}],
        "designs": [{"id": "liquid-glass", "name": "Liquid Glass", "preview": "liquid-glass.wasm"}, {"id": "y2k-desktop", "name": "Y2K Desktop", "preview": "y2k-desktop.wasm"}],
        "versions": versions}).encode()
    return files


if __name__ == "__main__":
    site(example(), 8099)
    box = Box("watch", *sys.argv[1:2])
    print(f"Open http://127.0.0.1:{box.port} once it says it's online. Ctrl+C stops it.", flush=True)
    seen = 0
    try:
        while True:
            for _, line in box.lines[seen:]:
                print(line, flush=True)
                seen += 1
                if re.search(r"STEP (changed|leaving|switched)", line): threading.Thread(target=box.again).start()
            time.sleep(0.1)
    finally:
        box.off()
