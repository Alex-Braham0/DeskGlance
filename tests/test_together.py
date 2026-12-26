"""The installer and the finished versions together, on simulated screens:
    .venv/Scripts/python tests/test_together.py [install crash always]
install: factory stand-in, installer, Claude with Y2K Desktop, Liquid Glass, and back.
crash:   the first version chosen crashes three times, then runs. There is nothing safe to go back to, so can it still be replaced?
always:  the same, but its design crashes at every start, so only rescue mode is left to replace it.
The simulator is switched off and on in place of each restart into a different program (see firmware/installer/README.md)."""
import hashlib, sys, time
from check import check, run
from test_virtual import connect, send, shows, state
from virtual import program
import virtual_installer
from virtual_installer import FACTORY_RUNS, NEW, Box, installer, seal

sha = lambda b: hashlib.sha256(b).hexdigest()


def factory(name="factory", made=virtual_installer.firmware):
    """The factory program has no DeskGlance mark, so take it off the stand-in. Otherwise undo would rightly go back to it."""
    data = made(name)
    assert data[288:303] == b"DESKGLANCE-APP\0"
    return seal(data[:288] + b"SOMEBODY-ELSES\0" + data[303:])


virtual_installer.firmware = factory  # what Box puts in the factory's slot


def through_installer(v, name, first, once=True):
    """`once` is for what comes after it: False if the version has to restart by itself."""
    check(f"{name}: the factory stand-in runs", v.ready() and v.started(FACTORY_RUNS))
    check(f"{name}: it takes the installer", v.json("/api/v1/update", installer())[0] == 200)
    v.again(1.5)
    check(f"{name}: the installer joins the saved Wi-Fi", v.started(r"START installer slot=app1") and v.online())
    status, got = v.send(first, sha(first))
    check(f"{name}: it takes the version and knows it is ours", status == 200 and got["file"]["ours"], got)
    check(f"{name}: installed", v.install(first)[0] == 200 and v.wait("STEP changed", 15))
    v.again(once=once)
    check(f"{name}: the new layout is there", v.flash(0x8000, 0x1000) == NEW.ljust(0x1000, b"\xff"))


def runs(v, name, slot, design, fault):
    check(f"{name}: {design} runs from slot {slot + 1}", v.started(rf"START slot=app{slot} .*fault={fault} ") and v.ready(), v.lines[-10:])
    s = state(v)
    check(f"{name}: the page names it, with a 1.5 MB slot", (s["integration"], s["design"], s["room"]) == ("Claude", design, 0x180000), s)


def install():
    v = Box("together", None, fast=True, once=True)
    try:
        through_installer(v, "install", program("first", "desktop"))
        runs(v, "install", 1, "Y2K Desktop", "first")
        key = connect(v, "Laptop", "m1")
        check("install: Claude's news shows", send(v, key, "prompt", "s1") == 200 and send(v, key, "approval", "s1") == 200 and shows(v, "Needs you"), v.screen())
        for slot, design, code in ((0, "Liquid Glass", "glass"), (1, "Y2K Desktop", "desktop")):
            v.up(31)  # four quick starts in a row would open Wi-Fi setup. 30 seconds ends the count
            status, got = v.json("/api/v1/update", program("next", code))
            check(f"install: it takes {design} over Wi-Fi", status == 200, got)
            v.again(1.5)
            runs(v, "install", slot, design, "next")
            check("install: the computer is still connected", send(v, key, "approval", "s2") == 200 and shows(v, "Needs you"), v.screen())
    finally:
        v.off()


def crash(name="crash", fault="crash-3-times"):
    v = Box("together-" + name, None, fast=True, once=True)
    try:
        through_installer(v, name, program(fault, "desktop"), once=False)
        end = time.time() + 40
        starts = []
        while time.time() < end and len(starts) < 4:
            time.sleep(0.5)
            starts = [l for _, l in v.lines[v.mark:] if "START " in l]
        v.up(10)  # past the moment it would crash again
        check(f"{name}: it crashes three times and starts again", len(starts) == 4, starts)
        check(f"{name}: it never starts the factory program", starts and all("slot=app1" in l for l in starts), starts)
        status, got = v.json("/api/v1/update", program("good", "desktop"))
        check(f"{name}: it still takes another version", status == 200, got)
        v.again(1.5)
        runs(v, name, 0, "Y2K Desktop", "good")
    finally:
        v.off()


def always():
    crash("always", "design-draw")


if __name__ == "__main__":
    parts = {"install": install, "crash": crash, "always": always}
    run(*(parts[a] for a in sys.argv[1:] or parts))
