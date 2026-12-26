"""A simulated clock: the real firmware starting on a simulated chip, in Espressif's QEMU.
    .venv/Scripts/python tests/virtual.py        start one and watch what it says
Build the firmware first, in PowerShell from firmware/device:  ..\\..\\.venv\\Scripts\\pio run -e virtual -e virtual_desktop
Add "desktop" for the Y2K Desktop design, and "new" for the 1,536 KB layout. Otherwise: Liquid Glass, and the factory's 768 KB.
The chip is an ESP32-C3, the closest one QEMU has. The screen and Wi-Fi are stand-ins (firmware/device/src/virtual.cpp)."""
import binascii, hashlib, http.client, json, re, shutil, socket, struct, subprocess, sys, threading, time
from functools import reduce
from pathlib import Path

HERE = Path(__file__).resolve().parent
FIRMWARE = HERE.parent / "firmware"
BUILDS = {"glass": FIRMWARE / "device/.pio/build/virtual", "desktop": FIRMWARE / "device/.pio/build/virtual_desktop"}
BUILT = BUILDS["glass"]
QEMU = HERE / "tools/qemu/qemu/bin/qemu-system-riscv32.exe"
OUT = HERE / "build/virtual"
ADDRESS = "10.0.2.15"  # what the simulated network gives the clock
SLOT = 0xC0000
SLOTS = {"factory": SLOT, "new": 0x180000}
DESIGN, LAYOUT = "glass", "factory"  # what a test gets unless it asks for something else
EFUSE = bytes(38) + bytes([12]) + bytes(985)  # chip revision 0.3, the same block Espressif's own tool uses


def choose(words):
    """Takes "desktop", "glass" and "new" out of a test's words, and uses them from then on."""
    global DESIGN, LAYOUT
    for w in words:
        DESIGN, LAYOUT = w if w in BUILDS else DESIGN, w if w == "new" else LAYOUT
    return [w for w in words if w not in BUILDS and w != "new"]


def patched(data, at, new):
    """A program with some of its bytes changed and its checksums put right, so it is still a valid program."""
    data = bytearray(data)
    old = data[at:at + len(new)]
    data[at:at + len(new)] = new
    data[-33] ^= reduce(lambda a, b: a ^ b, old + new)
    data[-32:] = hashlib.sha256(data[:-32]).digest()
    return bytes(data)


def program(fault="none", design=None):
    """The firmware, made to misbehave in a chosen way."""
    data = (BUILDS[design or DESIGN] / "firmware.bin").read_bytes()
    assert len(fault) <= 14
    return patched(data, data.index(b"DESKGLANCE-FAULT:") + 17, fault.encode().ljust(14, b"\0"))


def new_layout(folder):
    """The table of areas from firmware/partitions, made by Espressif's own tool."""
    tool = Path.home() / ".platformio/packages/framework-espidf/components/partition_table/gen_esp32part.py"
    subprocess.run([sys.executable, str(tool), "-q", str(FIRMWARE / "partitions/deskglance_4mb.csv"), str(folder / "partitions.bin")], check=True)
    return (folder / "partitions.bin").read_bytes()


class Virtual:
    """`fast`: the chip's clock counts its own instructions, at about the real chip's speed, and skips the time it spends waiting. So
    two minutes of waiting pass in seconds, and a busy PC can't upset it. Without it, the clock follows the PC's.
    `once`: it switches itself off when it would restart. For restarts into a different program, which QEMU can't do."""
    fast, once = True, False

    def __init__(self, name, fault="none", bootloader=None, app=None, more=(), design=None, layout=None, other=None, fast=True, once=False):
        self.fast, self.once = fast, once
        design, layout = design or DESIGN, layout or LAYOUT
        built, self.slot = BUILDS[design], SLOTS[layout]
        self.more = more
        self.folder = OUT / "-".join([name, *([design] if design != "glass" else []), *([layout] if layout != "factory" else [])])
        shutil.rmtree(self.folder, ignore_errors=True)
        self.folder.mkdir(parents=True)
        flash = bytearray(b"\xff" * 0x400000)
        app = app or program(fault, design)
        assert len(app) <= self.slot, "too big for the slot"
        table = new_layout(self.folder) if layout == "new" else (built / "partitions.bin").read_bytes()
        for at, part in ((0, (bootloader or built / "bootloader.bin").read_bytes()), (0x8000, table),
                         (0xE000, (built / "ota_data_initial.bin").read_bytes()), (0x10000, app)):
            flash[at:at + len(part)] = part
        if other:  # as an installer leaves it: another program in the first slot, and ours running from the second
            flash[0x10000:0x10000 + self.slot] = other.ljust(self.slot, b"\xff")
            flash[0x10000 + self.slot:0x10000 + 2 * self.slot] = app.ljust(self.slot, b"\xff")
            flash[0xE000:0xE020] = struct.pack("<I20sII", 2, b"\xff" * 20, 0, binascii.crc32(struct.pack("<I", 2), 0xFFFFFFFF))
            flash[0xF000:0xF020] = b"\xff" * 32
        (self.folder / "flash.bin").write_bytes(flash)
        (self.folder / "efuse.bin").write_bytes(EFUSE)
        self.lines, self.process = [], None
        self.on()

    def on(self, once=None):
        self.once = self.once if once is None else once
        how = [*(["-icount", "shift=3,sleep=off"] if self.fast and "-icount" not in self.more else []), *(["-no-reboot"] if self.once else []), *self.more]
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.process = subprocess.Popen(
            [str(QEMU), "-M", "esp32c3", "-m", "4M", "-accel", "tcg,tb-size=128",  # it would take 1 GB of memory each otherwise
             "-nographic", "-monitor", "none", "-serial", "stdio",
             "-drive", "file=flash.bin,if=mtd,format=raw", "-drive", "file=efuse.bin,if=none,format=raw,id=efuse",
             "-global", "driver=nvram.esp32c3.efuse,property=drive,value=efuse",
             "-nic", f"user,model=open_eth,hostfwd=tcp:127.0.0.1:{self.port}-:80", *how],
            cwd=self.folder, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=self.read, args=(self.process,), daemon=True).start()

    def read(self, process):
        for line in process.stdout:
            self.lines.append((time.time(), line.decode("utf-8", "replace").rstrip()))

    def off(self):
        """Pulls the plug."""
        if self.process:
            self.process.kill()
            self.process.wait()
            self.process = None

    def left(self, seconds=30):
        """Waits for a screen that runs `once` to restart, which switches it off."""
        try:
            self.process.wait(seconds)
            return True
        except subprocess.TimeoutExpired:
            return False

    def up(self, seconds, within=90):
        """Waits until the program has run this long since it last started, by the chip's own clock."""
        end = time.time() + within
        while time.time() < end:
            for _, l in reversed(self.lines):
                if l.startswith("START"): break
                if (m := re.match(r"HEALTH up=(\d+)", l)) and int(m[1]) >= seconds: return True
            time.sleep(0.05)
        return False

    def stored(self, slot, size=None):
        """What is in a program slot now, 0 or 1."""
        with open(self.folder / "flash.bin", "rb") as f:
            f.seek(0x10000 + slot * self.slot)
            return f.read(size or self.slot)

    def find(self, pattern, since=0):
        return [(at, m) for at, l in self.lines[since:] if (m := re.search(pattern, l))]

    def wait(self, pattern, seconds=30, since=0):
        end = time.time() + seconds
        while time.time() < end:
            if hit := self.find(pattern, since):
                return hit[0]
            time.sleep(0.05)
        return None

    def starts(self):
        """Each start: which slot, why it started, how the program misbehaves, whether an update was undone."""
        return [(m[1], int(m[2]), m[3], int(m[4])) for _, m in self.find(r"START slot=(\S+) why=(\d+) fault=(\S*) undone=(\d)")]

    def screen(self):
        text = "\n".join(l for _, l in self.lines)
        shown = re.findall(r"^SCREEN (.*?)\n\.$", text, re.S | re.M)
        return shown[-1] if shown else ""

    def request(self, method, path, body=b"", timeout=10, host=ADDRESS, **headers):
        if isinstance(body, dict):
            body = json.dumps(body).encode()
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=timeout)
        try:
            c.request(method, path, body, {"Host": host, **{k.replace("_", "-"): v for k, v in headers.items()}})
            r = c.getresponse()
            return r.status, r.read()
        finally:
            c.close()

    def crowd(self, n=12):
        """Visitors who connect, then never say another word, like a laptop that fell asleep. Keep the list, or they hang up."""
        got = []
        for _ in range(n):
            got.append(socket.create_connection(("127.0.0.1", self.port), timeout=10))
            time.sleep(0.2)
        return got

    def ready(self, seconds=40):
        """Waits until the page answers."""
        end = time.time() + seconds
        while time.time() < end:
            try:
                if self.request("GET", "/api/v1/status", timeout=3)[0] == 200:
                    return True
            except OSError:
                pass
            except http.client.HTTPException:
                pass
            time.sleep(0.2)
        return False


if __name__ == "__main__":
    v = Virtual("watch", *choose(sys.argv[1:])[:1])
    print(f"Simulated clock starting on port {v.port}. Ctrl+C stops it.", flush=True)
    seen = 0
    try:
        while v.process.poll() is None:
            for _, line in v.lines[seen:]:
                print(line, flush=True)
                seen += 1
            time.sleep(0.1)
    finally:
        v.off()
