"""The trial version on simulated screens: it runs once beside the factory's program, and however it ends, that program starts next.
    .venv/Scripts/python tests/test_trial.py [desktop] [use refuse pulls crash freeze alone wifi]
"desktop" tests the Y2K Desktop instead of Liquid Glass. Each part has its own simulated screens, so two parts can run side by side.
Build first, in firmware/device: pio run -e virtual -e virtual_trial -e virtual_trial_desktop, and the installer's "virtual" (see test_installer.py).
Our own firmware stands in for the factory's. The simulator can't restart into a different program: see tests/README.md."""
import random, re, struct, sys, time
from concurrent.futures import ThreadPoolExecutor
from check import check, run
from test_virtual import connect, post, send, shows, state
from virtual import ADDRESS
from virtual_installer import FACTORY_RUNS, FACTORY_SLOT_2, NEW, PROJECT, SLOT_1, SLOT_2, Box, crc, firmware, marked, seal, storage

DESIGN = "desktop" if "desktop" in sys.argv else "glass"
BUILT = PROJECT / "firmware/device/.pio/build" / ("virtual_trial_desktop" if DESIGN == "desktop" else "virtual_trial")
TRIAL_RUNS = r"START slot=app\d .*fault=(?!factory)"
SETTINGS, CHOICE = 0x9000, 0xE000  # the shared settings area, then the choice of program


def trial(name, fault="none", **more):
    app = marked((BUILT / "firmware.bin").read_bytes(), b"DESKGLANCE-FAULT:", fault)
    return Box(f"trial-{DESIGN}-{name}", app=app, **more)


def changes(v):
    """Which parts of the storage differ from before the trial. The choice of program should, and nothing else."""
    now = v.flash()
    parts = {"start-up code": (0, 0x8000), "table": (0x8000, SETTINGS), "settings and Wi-Fi": (SETTINGS, CHOICE), "original program": (SLOT_1, FACTORY_SLOT_2),
             "trial program": (FACTORY_SLOT_2, SLOT_2), "photos": (SLOT_2, 0x400000)}
    return [name for name, (a, b) in parts.items() if now[a:b] != v.first[a:b]]


def ends(v, name):
    """The plug is pulled, or the simulator stopped at a crash. Not a byte may have changed, and the original program is next."""
    v.off()
    check(f"{name}: not a byte changed", not changes(v), changes(v))
    v.mark = len(v.lines)
    v.on()
    check(f"{name}: the original program starts next", v.started(FACTORY_RUNS) and v.ready() and not v.find(TRIAL_RUNS, v.mark), v.lines[-10:])
    v.off()


def use():
    v = trial("use")
    try:
        check("use: it starts from the second slot, with the way back set", v.ready() and v.started(r"START slot=app1 ") and v.find("HOME 0"), v.lines[-10:])
        check("use: it finds the factory's Wi-Fi details", v.find("SAVED Home/right password"))
        check("use: the screen looks as usual", shows(v, ADDRESS) and "way back" not in v.screen(), v.screen())
        for path, end in (("/", b"</script>"), ("/wifi", b"</script>")):
            status, page = v.request("GET", path)
            check(f"use: the page {path} is whole and says it is a trial", status == 200 and b"This is a trial version" in page and page.rstrip().endswith(end), (status, page[-60:]))
        s = state(v)
        check("use: so does its version, and it isn't proving itself", s["version"].endswith("-trial") and not s["trial"] and not s["rescue"], s)
        key = connect(v)
        send(v, key, "prompt")
        check("use: a connected computer shows on the screen", shows(v, "Working"), v.screen())
        check("use: settings can be tried", post(v, "/api/v1/settings", {"brightness": 33, "name": "Mine", "password": ""})[0] == 200
              and v.json("/api/v1/status")[1]["settings"]["brightness"] == 33)
        check("use: so can another Wi-Fi", post(v, "/api/v1/wifi", {"name": "Cafe", "password": "another password"})[0] == 200)
        time.sleep(3)
        send(v, key, "approval")
        check("use: and it still works after that", shows(v, "Needs you"), v.screen())
        time.sleep(33)  # past the times when the normal version saves something
        check("use: one start, no restarts", len(v.find(TRIAL_RUNS)) == 1)
        ends(v, "use")
    finally:
        v.off()


def refuse():
    v = trial("refuse")
    try:
        check("refuse: it starts", v.ready(), v.lines[-10:])
        file = firmware("chosen")
        for how in ("", "?anyway=1"):
            status, got = v.json("/api/v1/update" + how, file)
            check(f"refuse: an update{how} is refused, and the page hears why", status == 400 and "This is a trial" in got.get("message", ""), (status, got))
        status, got = v.json("/api/v1/previous", b" ")
        check("refuse: going back says to unplug it", status == 400 and "Unplug" in got.get("message", ""), (status, got))
        page = v.request("GET", "/wifi")[1]
        check("refuse: the page doesn't offer either", b"#file,#send,#back{display:none}" in page)
        check("refuse: it didn't restart", len(v.find(TRIAL_RUNS)) == 1)
        ends(v, "refuse")
    finally:
        v.off()


def pulls():
    """The plug pulled as it starts. Before the way back is set, the trial simply starts once more."""
    def one(i):
        v = trial(f"pull-{i}")
        try:
            if i:
                time.sleep(random.Random(i).random() * 1.5)
            else:
                v.wait("HOME", 20)
            v.off()
            said = v.find("HOME 0")
            check(f"pull-{i}: not a byte changed", not changes(v), changes(v))
            v.mark = len(v.lines)
            v.on()
            again = v.started(TRIAL_RUNS + "|" + FACTORY_RUNS) and v.find(TRIAL_RUNS, v.mark)
            check(f"pull-{i}: once the way back was set, the original program starts", not (said and again), v.lines[-10:])
            if again:
                check(f"pull-{i}: and sets it this time", v.wait("HOME 0", 20, v.mark), v.lines[-10:])
                ends(v, f"pull-{i}")
            return "trial once more" if again else "original"
        finally:
            v.off()
    with ThreadPoolExecutor(2) as pool:
        print("  pulled as it starts, next came:", list(pool.map(one, range(6))), flush=True)


def breaks(name, fault, seconds):
    v = trial(name, fault, more=["-no-reboot"])  # so the storage can be looked at as the crash left it
    try:
        check(f"{name}: the way back is set first", v.wait("HOME 0", 20), v.lines[-10:])
        end = time.time() + seconds
        while v.process.poll() is None and time.time() < end: time.sleep(0.1)
        check(f"{name}: the chip restarts", v.process.poll() is not None, v.lines[-10:])
        check(f"{name}: for the expected reason", v.find("STUCK" if fault == "freeze" else "Guru Meditation|abort"), v.lines[-10:])
        ends(v, name)
    finally:
        v.off()


def crash():
    with ThreadPoolExecutor(2) as pool:
        for f in [pool.submit(breaks, n, n, 40) for n in ("crash-at-start", "crash", "design-draw", "claude-made")]: f.result()


def freeze():
    breaks("freeze", "freeze", 60)


def alone():
    """With no original program to protect, or one that couldn't run any more, an update is the only way out."""
    data = firmware("factory")
    foreign = seal(data[:288] + b"SOMEBODY-ELSES\0" + data[303:])  # the factory's own program can't live in our layout
    for name, more in (("alone", dict(factory=False)), ("our-layout", dict(layout=NEW, factory=foreign))):
        v = trial(name, **more)
        try:
            check(f"{name}: it starts, and doesn't claim a way back", v.ready() and v.find("HOME 2"), v.lines[-10:])
            check(f"{name}: the screen says so", shows(v, "No way back"), v.screen())
            check(f"{name}: so does its page, which still offers updates", b"can't go back" in v.request("GET", "/wifi")[1] and b"#back{display:none}" not in v.request("GET", "/wifi")[1])
            before = v.flash(0x8000, 0x6000)
            status, got = v.json("/api/v1/update", firmware("chosen"))
            check(f"{name}: an update is taken", status == 200, got)
            check(f"{name}: the table and settings are as they were", v.flash(0x8000, 0x6000) == before == v.first[0x8000:0xE000])
            v.again(1.5)
            check(f"{name}: and runs", v.started(r"START slot=app0 .*fault=chosen") and v.ready(), v.lines[-10:])
        finally:
            v.off()


def crowded():
    """A settings area so full that the normal version would clear it."""
    def page(entries, seq, state):
        head = struct.pack("<IB", seq, 0xFE) + b"\xff" * 19
        used = (1 << 256) - 1
        for i in range(len(entries)): used &= ~(1 << 2 * i)
        return (struct.pack("<I", state) + head + struct.pack("<I", crc(head)) + used.to_bytes(32, "little") + b"".join(entries)).ljust(0x1000, b"\xff")
    def number(n):
        head, rest = bytes([2, 0x14, 1, 255]), f"n{n}".encode().ljust(16, b"\0") + struct.pack("<I", n) + b"\xff" * 4
        return head + struct.pack("<I", crc(head + rest)) + rest
    wifi = storage()
    first = [wifi[64 + 32 * i:96 + 32 * i] for i in range(126) if wifi[64 + 32 * i:96 + 32 * i] != b"\xff" * 32]
    head, rest = bytes([0, 1, 1, 255]), b"factory".ljust(16, b"\0") + b"\x02" + b"\xff" * 7
    first.append(head + struct.pack("<I", crc(head + rest)) + rest)
    n = iter(range(1000))
    fill = lambda list_, size: list_ + [number(next(n)) for _ in range(size - len(list_))]
    return page(fill(first, 126), 0, 0xFFFFFFFC) + page(fill([], 126), 1, 0xFFFFFFFC) + page(fill([], 126), 2, 0xFFFFFFFC) + page(fill([], 100), 3, 0xFFFFFFFE) + b"\xff" * 0x1000


def wifi():
    """The shared settings: full, damaged, or with no Wi-Fi saved. The trial never clears or repairs them."""
    v = Box(f"trial-{DESIGN}-control", app=firmware("control"), wifi=crowded())
    try:
        check("control: the normal version does clear a full settings area", v.ready() and v.flash(SETTINGS, 0x5000).count(b"n1\0\0") == 0 and crowded().count(b"n1\0\0") == 1)
    finally:
        v.off()
    for name, settings in (("crowded", crowded()), ("damaged", random.Random(3).randbytes(0x5000)), ("no-wifi", storage(""))):
        v = trial(name, wifi=settings)
        try:
            check(f"{name}: it starts with the way back set", v.wait("HOME 0", 20), v.lines[-10:])
            if name == "crowded":
                check(f"{name}: it finds the Wi-Fi details", v.ready() and v.find("SAVED Home/right password"))
                check(f"{name}: a computer can connect", send(v, connect(v), "prompt") == 200)
            else:
                check(f"{name}: it offers setup", v.wait("SCREEN Wi-Fi setup", 20), v.screen())
                v.request("POST", "/api/v1/wifi", b'{"name":"Home","password":"right password"}', host="192.168.4.1")
                check(f"{name}: and joins what is typed in", v.ready(), v.lines[-10:])
            v.off()
            check(f"{name}: not a byte changed", not changes(v), changes(v))
            v.mark = len(v.lines)
            v.on()
            check(f"{name}: the original program starts next", v.started(FACTORY_RUNS), v.lines[-10:])
        finally:
            v.off()


if __name__ == "__main__":
    parts = dict(use=use, refuse=refuse, pulls=pulls, crash=crash, freeze=freeze, alone=alone, wifi=wifi)
    run(*(parts[a] for a in [a for a in sys.argv[1:] if a not in ("desktop", "glass")] or parts))
