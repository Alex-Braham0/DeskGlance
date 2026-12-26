"""Swaps one design for the other and back through the update page, on the simulated chip:
    .venv/Scripts/python tests/test_swap.py          about 75 seconds
    .venv/Scripts/python tests/test_swap.py undo     a new design whose page doesn't answer. About 3 minutes, as the screen gives it 2
Both designs, both ways, with the factory's 768 KB slots and the new 1,536 KB ones.

QEMU can't restart into a different program: it goes on running leftovers of the old one, though its memory is right. So it
is switched off and on straight after each upload, in place of the chip's own restart, which only a real screen can prove."""
import json, sys, time
from concurrent.futures import ThreadPoolExecutor
from check import check, run
from test_virtual import connect, post, send, shows, state, update
from virtual import SLOTS, Virtual, program

NAMES = {"glass": "Liquid Glass", "desktop": "Y2K Desktop"}
SETTINGS = {"name": "Desk", "brightness": 44, "timezone": "CET-1CEST,M3.5.0,M10.5.0/3", "flash": "gentle", "quiet": True, "quiet_from": "21:30", "quiet_to": "06:15", "keep_minutes": 15}


def kept(v):
    s = json.loads(v.request("GET", "/api/v1/status")[1])
    return {k: s["settings"][k] for k in SETTINGS}, [(c["id"], c["name"]) for c in s["computers"]]


def begin(label, first, layout):
    v = Virtual(label.replace(" ", "-"), design=first, layout=layout)
    check(f"{label}: it starts", v.ready(), v.lines[-15:])
    check(f"{label}: the settings are taken", post(v, "/api/v1/settings", SETTINGS)[0] == 200)
    return v, [connect(v, "Laptop", "m1"), connect(v, "Studio PC", "m2")]


def restarted(v, slot, fault):
    """Off and on, in place of the chip's own restart. Then: is it running the right program?"""
    v.off()
    n = len(v.lines)
    v.on()
    return v.wait(rf"START slot=app{slot} .*fault={fault} ", 30, n)


def works(v, label, design, keys, before):
    s = state(v)
    check(f"{label}: the page says what is running", (s["integration"], s["design"], s["version"], s["room"]) == ("Claude", NAMES[design], "0.1.0", v.slot), s)
    check(f"{label}: settings and connected computers are kept", kept(v) == before, kept(v))
    for i, key in enumerate(keys):
        session = f"{label}{i}"[-30:]
        check(f"{label}: computer {i + 1} still gets through", send(v, key, "prompt", session) == 200 and send(v, key, "approval", session) == 200 and shows(v, "Needs you"), v.screen())
        send(v, key, "ended", session)


def approved(v, label):
    end = time.time() + 60
    while time.time() < end and state(v)["trial"]:
        time.sleep(1)
    check(f"{label}: it is approved", not state(v)["trial"])


def journey(first, second, layout):
    trip = f"{first} to {second}, {layout}"
    v, keys = begin(trip, first, layout)
    try:
        before = kept(v)
        works(v, trip + ", before", first, keys, before)
        slot = 0
        for design in (second, first):
            label, old, new = f"{trip}, now {design}", v.stored(slot), program("swapped", design)
            status, got = update(v, new)
            v.off()  # before the chip restarts by itself, 0.8 seconds later
            check(f"{label}: the update is accepted", status == 200, (status, got))
            check(f"{label}: it was saved whole in the spare slot", v.stored(1 - slot, len(new)) == new)
            check(f"{label}: the running one wasn't touched", v.stored(slot) == old)
            slot = 1 - slot
            check(f"{label}: it runs", restarted(v, slot, "swapped") and v.ready(), v.lines[-10:])
            works(v, label, design, keys, before)
            if design == second:
                n = len(v.lines)
                approved(v, label)
                v.wait(r"HEALTH up=(3[1-9]|[4-9]\d)", 40, n)  # four quick starts in a row would open Wi-Fi setup. 30 seconds ends the count
                check(f"{label}: it stays after a power cut", restarted(v, slot, "swapped") and v.ready(), v.lines[-10:])
        check(f"{trip}: 'go back' is accepted", post(v, "/api/v1/previous")[0] == 200)
        check(f"{trip}: 'go back' works", restarted(v, 1 - slot, "swapped") and v.ready(), v.lines[-10:])
        works(v, trip + ", gone back", second, keys, before)
    finally:
        v.off()


def undone(first, second, layout):
    label = f"undo {first} to {second}, {layout}"
    v, keys = begin(label, first, layout)
    try:
        before = kept(v)
        check(f"{label}: the update is accepted", update(v, program("no-page", second))[0] == 200)
        check(f"{label}: it starts", restarted(v, 1, "no-page"), v.lines[-10:])
        n = len(v.lines)
        check(f"{label}: it gives up by itself", v.wait(r"^ESP-ROM", 200, n), v.lines[-10:])
        check(f"{label}: the old design is back", restarted(v, 0, "none") and v.ready(), v.lines[-10:])
        check(f"{label}: the screen and page say so", shows(v, "undone") and state(v)["undone"], v.screen())
        works(v, label, first, keys, before)
        check(f"{label}: it stays after a power cut", restarted(v, 0, "none") and v.ready(), v.lines[-10:])
    finally:
        v.off()


def every(what):
    with ThreadPoolExecutor(4) as pool:
        for f in [pool.submit(what, *pair, layout) for pair in (("glass", "desktop"), ("desktop", "glass")) for layout in SLOTS]:
            f.result()


def swap(): every(journey)
def undo(): every(undone)


if __name__ == "__main__":
    run(*({"swap": swap, "undo": undo}[a] for a in sys.argv[1:] or ["swap"]))
