"""Rescue mode on simulated screens: a version that keeps crashing, with none to go back to, must still take another one over Wi-Fi.
    .venv/Scripts/python tests/test_rescue.py [desktop] [each two storage password screen undo]
Runs with the 1,536 KB layout. All of it takes about 6 minutes, "each" the longest. The faults sit in the design and in the integration (firmware/device/src/faulty.h)."""
import base64, random, re, subprocess, sys, time
from pathlib import Path
from check import check, run
import virtual
from virtual import ADDRESS, FIRMWARE, Virtual, patched, program
from test_virtual import NO_UNDO_BOOTLOADER, name_of, post, shows, state, together, update, updated

virtual.LAYOUT = "new"
WORDS = "keeps crashing"


def strange():
    return patched(program("factory"), 288, b"SOMEBODY-ELSES\0")  # the factory's program, which must never start


def starts(v, since=0):
    """Each start: slot, why, and which kind of rescue, or 0."""
    got = []
    for _, l in v.lines[since:]:
        if m := re.search(r"START slot=(\S+) why=(\d+)", l):
            got.append([m[1], int(m[2]), 0])
        elif m := re.search(r"^RESCUE (\d)", l):
            got[-1][2] = int(m[1])
    return got


def rescued(v, name, slot="app1", since=0, crashes=3, seconds=60):
    ok = v.wait(rf"^RESCUE {1 if crashes == 3 else 2}", seconds, since) and v.wait(r"^HEALTH", 20, len(v.lines))
    time.sleep(7)  # past the moment it would crash again
    s = starts(v, since)
    check(f"{name}: it crashes {crashes} times, then only rescue mode runs", ok and len(s) == crashes + 1 and [x[2] for x in s[:3]] == [0, 0, 0] and s[-1][2], s)
    check(f"{name}: always the same program", {x[0] for x in s} == {slot}, s)


def replaced(v, name, slot="app0", fault="good", **headers):
    n = len(v.lines)
    status, got = v.request("POST", "/api/v1/update", program(fault), timeout=60, **headers)
    check(f"{name}: it takes another version", status == 200, (status, got))
    check(f"{name}: which starts", v.wait(rf"START slot={slot} why=3 fault={fault} undone=0", 30, n), v.lines[-10:])
    return n


def normal(v, name, n):
    check(f"{name}: normally", v.ready() and [x[2] for x in starts(v, n)] == [0], starts(v, n))


def one(fault, bootloader=None):
    name = fault + (", plain start-up" if bootloader else "")
    v = Virtual("rescue-" + name.replace(", ", "-").replace(" ", "-"), fault, bootloader, other=strange())
    keep = v.stored(0)
    try:
        rescued(v, name)
        check(f"{name}: the screen says so, with its address", WORDS in v.screen() and ADDRESS in v.screen(), v.screen())
        s = state(v)
        check(f"{name}: the page knows", s["rescue"] and s["online"] and not s["trial"] and s["integration"] == "Claude", s)
        check(f"{name}: the updates page is whole", v.request("GET", "/wifi")[1].rstrip().endswith(b"</script>"))
        check(f"{name}: other pages lead there", v.request("GET", "/")[0] == 302 and v.request("GET", "/", host="evil.example")[0] in (302, 403))
        check(f"{name}: a computer's news is turned away, without losing its connection", v.request("POST", "/api/v1/event", b"{}")[0] == 503)
        check(f"{name}: another site can't send a version", v.request("POST", "/api/v1/update", b"x" * 200000, host="evil.example")[0] == 403)
        check(f"{name}: a wrong file is refused", update(v, random.Random(1).randbytes(300000))[0] == 400)
        n = len(v.lines)
        v.off(); v.on()
        rescued(v, f"{name}, off and on: a normal start is tried", since=n)
        check(f"{name}: the factory's program is untouched", v.stored(0) == keep)
        n = replaced(v, name)
        normal(v, name, n)
        end = time.time() + 45
        while state(v)["trial"] and time.time() < end:
            time.sleep(1)
        check(f"{name}: and is approved", not state(v)["trial"], state(v))
        v.off(); v.on()
        check(f"{name}: it stays after a power cut", v.ready() and starts(v)[-1] == ["app0", 1, 0], starts(v))
    finally:
        v.off()


def each():
    together((one, "design-made"), (one, "design-draw"), (one, "claude-made"), (one, "claude-work"), (one, "design-draw", NO_UNDO_BOOTLOADER))


def pair(name, bootloader=None):
    """The replacement keeps crashing too. The two must not take turns for ever."""
    v = Virtual("rescue-" + name.replace(" ", "-"), "design-draw", bootloader, other=strange())
    try:
        rescued(v, name)
        n = replaced(v, name, fault="claude-work")
        rescued(v, f"{name}, the second", "app0", since=n)
        n = replaced(v, name, "app1")
        normal(v, name, n)
    finally:
        v.off()


def two():
    together((pair, "two bad"), (pair, "two bad, plain start-up", NO_UNDO_BOOTLOADER))


def storage():
    """No storage at all: the crashes are counted in memory only."""
    v = Virtual("rescue-storage", "design-draw", other=strange())
    try:
        v.off()
        tool = Path.home() / ".platformio/packages/framework-espidf/components/partition_table/gen_esp32part.py"
        table = (FIRMWARE / "partitions/deskglance_4mb.csv").read_text()
        (v.folder / "lost.csv").write_text(re.sub(r"(?m)^nvs\b", "lost", table))
        subprocess.run([sys.executable, str(tool), "-q", str(v.folder / "lost.csv"), str(v.folder / "lost.bin")], check=True)
        with open(v.folder / "flash.bin", "r+b") as f:
            f.seek(0x8000)
            f.write((v.folder / "lost.bin").read_bytes())
        n = len(v.lines)
        v.on()
        rescued(v, "no storage", since=n)
        check("no storage: the screen says so", WORDS in v.screen(), v.screen())
        normal(v, "no storage", replaced(v, "no storage"))
        got = post(v, "/api/v1/settings", {"brightness": 33})
        check("no storage: it really can't save", got[0] != 200, got)
    finally:
        v.off()


def password():
    """The page's password still counts, and 4 times off and on still removes it, even when each start crashes at once."""
    v = Virtual("rescue-password", "good", other=strange())
    try:
        check("password: set", v.ready() and post(v, "/api/v1/settings", {"password": "long enough 1", "brightness": 44})[0] == 200)
        v.wait(r"HEALTH up=3[1-9]", 60)
        v.off()
        with open(v.folder / "flash.bin", "r+b") as f:  # the same screen, now with a version that crashes
            f.seek(0x10000 + v.slot)
            f.write(program("design-made"))
        n = len(v.lines)
        v.on()
        rescued(v, "password", since=n)
        key = {"Authorization": "Basic " + base64.b64encode(b"x:long enough 1").decode()}
        check("password: needed for the page and for updates", v.request("GET", "/wifi")[0] == 401 and v.request("POST", "/api/v1/update", b"x" * 100)[0] == 401)
        check("password: the right one opens it", v.request("GET", "/wifi", **key)[0] == 200)
        v.wait(r"HEALTH up=3[1-9]", 60, n)
        for _ in range(4):
            v.off(); n = len(v.lines); v.on()
            v.wait(r"^RESCUE 1", 20, n)
        check("password: off and on 4 times opens the setup network", shows(v, "Wi-Fi setup", 20) and "DeskGlance-TEST" in v.screen(), v.screen())
        check("password: and forgets the password", v.request("GET", "/wifi")[0] == 200)
        check("password: a wrong Wi-Fi password is explained", post(v, "/api/v1/wifi", {"name": "Home", "password": "wrong password"})[0] == 200 and shows(v, "Wrong password", 10), v.screen())
        check("password: the right one joins", post(v, "/api/v1/wifi", {"name": "Home", "password": "right password"})[0] == 200 and shows(v, WORDS, 10) and ADDRESS in v.screen(), v.screen())
        normal(v, "password", replaced(v, "password"))
        check("password: the other settings are kept", name_of(v) == 44)
    finally:
        v.off()


def screen():
    """The part that drives the screen crashes, so rescue mode crashes too. After 3 more it leaves the screen dark."""
    v = Virtual("rescue-screen", "crash-at-start", other=strange())
    try:
        rescued(v, "screen", crashes=6)
        check("screen: its page works", state(v)["rescue"] == True)
        normal(v, "screen", replaced(v, "screen"))
    finally:
        v.off()


def undo():
    """With a good version to go back to, a crashing design is undone as before, without rescue mode."""
    for fault in ("design-draw",):
        v = updated("rescue-undo", fault, NO_UNDO_BOOTLOADER)
        try:
            check(f"undo: {fault}: the old version comes back", v.wait(r"START slot=app0 .*undone=1", 60) and v.ready() and shows(v, "undone"), starts(v))
            check("undo: rescue mode never ran", not any(x[2] for x in starts(v)), starts(v))
            v.off(); v.on()
            check("undo: and it stays", v.ready() and starts(v)[-1] == ["app0", 1, 0], starts(v))
        finally:
            v.off()


if __name__ == "__main__":
    parts = dict(each=each, two=two, storage=storage, password=password, screen=screen, undo=undo)
    run(*(parts[a] for a in virtual.choose(sys.argv[1:]) or parts))
