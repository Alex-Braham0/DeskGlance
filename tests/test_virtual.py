"""The real firmware on simulated clocks: starting, connecting, updating, crashing and recovering.
    .venv/Scripts/python tests/test_virtual.py [desktop] [new] [story helper refuse updates page quick second strangers factory crowd setup starts soak]
"desktop" tests the Y2K Desktop instead of Liquid Glass, "new" the 1,536 KB layout instead of the factory's.
Each part uses its own clocks, so parts can run side by side."""
import hashlib, json, os, random, shutil, subprocess, sys, tempfile, time
from pathlib import Path
from check import check, run, together
import virtual
from virtual import ADDRESS, HERE, Virtual, patched, program

NO_UNDO_BOOTLOADER = HERE.parent / "firmware/device/.pio/build/virtual_plain/bootloader.bin"  # start-up code that doesn't do trials, as the factory's may not


def post(v, path, body=b"", **headers):
    status, out = v.request("POST", path, body, **headers)
    return status, json.loads(out or b"{}")


def connect(v, name="Laptop", machine="m1"):
    code = post(v, "/api/v1/code")[1]["code"]
    return post(v, "/api/v1/pair", {"code": code, "computer": name, "machine": machine})[1]["key"]


def send(v, key, event, session="s1", **more):
    m = {"event": event, "at": int(time.time() * 1000), "session": session, "turn": "t1", "project": "demo", **more}
    return post(v, "/api/v1/event", m, Authorization="Bearer " + key)[0]


def shows(v, words, seconds=5):
    end = time.time() + seconds
    while time.time() < end:
        if words.lower() in v.screen().lower():
            return True
        time.sleep(0.05)
    return False


def name_of(v):
    return json.loads(v.request("GET", "/api/v1/status")[1])["settings"]["brightness"]


def update(v, data, how=""):
    began = time.time()
    try:
        status, out = v.request("POST", "/api/v1/update" + how, data, timeout=60)  # a browser waits too
        if status == 200:
            print(f"  update took {time.time() - began:.1f} s", flush=True)
        return status, json.loads(out)
    except OSError as e:
        return 0, {"message": repr(e)}


def settled(v, seconds=60):
    """Waits until a new version has proved itself."""
    end = time.time() + seconds
    while time.time() < end:
        if not state(v)["trial"]: return True
        time.sleep(0.2)
    return False


def story():
    v = Virtual("story")
    try:
        check("it starts and its page answers", v.ready(), v.lines[-15:])
        s = v.starts()
        check("one clean start, from the first slot", len(s) == 1 and s[0][0] == "app0", s)
        status, page = v.request("GET", "/")
        check("the page is whole", status == 200 and page.rstrip().endswith((b"</html>", b"</script>")), (status, len(page), page[-60:]))
        check("so is the Wi-Fi and updates page", v.request("GET", "/wifi")[0] == 200)
        h = state(v)["health"]
        check("it says how the chip is doing", h["free"] >= h["lowest"] > 0 and h["free"] >= h["piece"] > 0 and 0 < h["frame"] <= h["slowest"] and h["start"], h)
        check("the idle screen shows its address", shows(v, ADDRESS), v.screen())
        check("another site's address is refused", v.request("GET", "/", host="evil.example")[0] == 403)
        key = connect(v)
        code = post(v, "/api/v1/code")[1]["code"]
        for kind in ("ps1", "sh"):
            status, helper = v.request("GET", f"/connect/{code}.{kind}")
            check(f"the {kind} helper downloads whole", status == 200 and len(helper) > 11000, (status, len(helper)))
        check("an event is accepted", send(v, key, "prompt") == 200)
        check("the screen says working", shows(v, "Working"), v.screen())
        for event, words in (("approval", "Needs you"), ("batch_done", "Working"), ("finished", "Finished")):
            send(v, key, event)
            check(f"the screen says {words}", shows(v, words), v.screen())
        check("a stranger's event is refused", send(v, "0" * 32, "prompt") == 401)
        check("settings save", post(v, "/api/v1/settings", {"brightness": 33})[0] == 200)
        check("the light changes", v.wait(r"LIGHT 33\b", 5))
        v.off(); v.on()
        check("it starts again after a power cut", v.ready(), v.lines[-15:])
        check("the settings are still there", name_of(v) == 33)
        check("the computer is still connected", send(v, key, "prompt", "s2") == 200 and shows(v, "Working"), v.screen())
        check("a password can be set", post(v, "/api/v1/settings", {"password": "long enough 1"})[0] == 200)
        check("then the page and updates need it", v.request("GET", "/")[0] == 401 and v.request("POST", "/api/v1/update", b"x" * 100)[0] == 401)
        check("events don't", send(v, key, "prompt", "s3") == 200)
    finally:
        v.off()


def refuse():
    v = Virtual("refuse")
    try:
        check("it starts", v.ready())
        good = program("v2")
        bad = bytearray(good); bad[200000] ^= 1
        chip = bytearray(good); chip[12] = 12  # says it is for the ESP32-C2, with its checksum put right
        chip[-32:] = hashlib.sha256(chip[:-32]).digest()
        foreign, elsewhere = patched(good, 288, b"SOMEBODY-ELSES\0"), patched(good, 304, b"OTHERBOX\0")
        cases = {"random bytes": random.Random(1).randbytes(300000), "a program for another chip": bytes(chip), "the cable version of the file": (virtual.BUILDS[virtual.DESIGN] / "firmware.factory.bin").read_bytes(),
                 "something tiny": b"hello", "something one byte too big": good + bytes(v.slot + 1 - len(good)), "another project's program": foreign, "a DeskGlance program for another box": elsewhere,
                 "a damaged program": bytes(bad), "half a program": good[:300000]}
        for what, data in cases.items():
            status, got = update(v, data)
            check(f"{what} is refused, and the page hears why", status == 400 and got.get("message"), (status, got))
            check(f"{what}: only another project's file may be insisted on", bool(got.get("foreign")) == (data in (foreign, elsewhere)), got)
            check(f"the page still works after {what}", v.ready(15))
            if what not in ("a damaged program", "half a program"):  # these are only found out by saving them
                check(f"{what} is refused before anything is written", v.stored(1) == b"\xff" * v.slot)
        for what in ("random bytes", "a program for another chip", "something one byte too big"):
            check(f"insisting doesn't help {what}", update(v, cases[what], "?anyway=1")[0] == 400)
        import socket
        with socket.create_connection(("127.0.0.1", v.port)) as s:  # the browser closes half way
            s.sendall(f"POST /api/v1/update HTTP/1.1\r\nHost: {ADDRESS}\r\nContent-Length: {len(good)}\r\n\r\n".encode() + good[:250000])
        check("a cut-off upload changes nothing", v.ready(40))
        check("it never restarted", len(v.starts()) == 1, v.starts())
        v.off(); v.on()
        check("and still starts the old program", v.ready() and v.starts()[-1][0] == "app0", v.starts())
        n = len(v.lines)
        check("another project's program is accepted when insisted on", update(v, foreign, "?anyway=1")[0] == 200 and v.wait(r"START slot=app1 .*fault=v2 ", 30, n) and v.ready(), v.lines[-10:])
        n = len(v.lines)
        check("a good update is still accepted", update(v, good)[0] == 200 and v.wait(r"START slot=app0 .*fault=v2 ", 30, n) and v.ready(), v.lines[-10:])
    finally:
        v.off()


def updated(name, fault, bootloader=None):
    """A clock with settings, just sent an update."""
    v = Virtual(name, bootloader=bootloader)
    ok = v.ready()
    if ok:
        post(v, "/api/v1/settings", {"brightness": 44})
        ok = settled(v) if fault == "v2" else ok
        status, got = update(v, program(fault))
        ok = status == 200
        check(f"{name}: the update is accepted", ok, (status, got))
    else:
        check(f"{name}: it starts", False, v.lines[-15:])
    return v


def returns(name, fault, seconds, bootloader=None):
    v = updated(name, fault, bootloader)
    try:
        check(f"{name}: the new program did start", v.wait(rf"START slot=app1 .*fault={fault} ", 30), v.lines[-10:])
        back = v.wait(r"START slot=app0 .*undone=1", seconds)
        check(f"{name}: the old one comes back, and says so", back, v.starts())
        check(f"{name}: its page works, with the settings kept", v.ready() and name_of(v) == 44)
        check(f"{name}: the screen says the update was undone", shows(v, "undone"), v.screen())
        n = len(v.starts())
        v.off(); v.on()
        check(f"{name}: it stays on the old one", v.ready() and len(v.starts()) == n + 1 and v.starts()[-1][0] == "app0", v.starts())
        print(f"  {name}: starts {[(s[0], s[1], s[2]) for s in v.starts()]}", flush=True)
    finally:
        v.off()


def good(name, bootloader=None):
    v = updated(name, "v2", bootloader)
    try:
        check(f"{name}: the new program runs", v.wait(r"START slot=app1 .*fault=v2 ", 30) and v.ready(), v.lines[-10:])
        check(f"{name}: it proves itself", settled(v), state(v))
        v.off(); v.on()
        check(f"{name}: it is kept after a power cut", v.ready() and v.starts()[-1][0] == "app1", v.starts())
        check(f"{name}: with the settings", name_of(v) == 44)
        for what, bad in (("random bytes", random.Random(2).randbytes(300000)), ("the cable version", (virtual.BUILDS[virtual.DESIGN] / "firmware.factory.bin").read_bytes())):
            check(f"{name}: {what} refused", update(v, bad)[0] in (0, 400) and v.ready(15))
        n = len(v.lines)  # a wrong file must not have destroyed the version to go back to
        check(f"{name}: 'go back' is accepted", post(v, "/api/v1/previous")[0] == 200)
        check(f"{name}: 'go back' works", v.wait(r"START slot=app0", 30, n) and v.ready())
    finally:
        v.off()


def updates():
    together((good, "good"), (returns, "crash-at-start", "crash-at-start", 60), (returns, "crash", "crash", 90), (returns, "freeze", "freeze", 150))


def page():
    together((returns, "no-page", "no-page", 200), (returns, "no-network", "no-network", 200))


def state(v):
    return json.loads(v.request("GET", "/api/v1/wifi/state")[1])


def helper():
    """The real Windows helper against the real web server, which keeps a connection open after answering. The pretend screen doesn't."""
    if os.name != "nt": return
    v = Virtual("helper")
    folder = Path(tempfile.mkdtemp(prefix="deskglance-"))
    env = {**{k: x for k, x in os.environ.items() if not k.startswith("CLAUDE")}, "CLAUDE_CONFIG_DIR": str(folder)}
    def powershell(file, *more, stdin=b""):
        began = time.time()
        p = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(file), *more], input=stdin, capture_output=True, env=env, timeout=60)
        return (p.stdout + p.stderr).decode("utf-8", "replace"), time.time() - began
    try:
        check("helper: the screen starts", v.ready(), v.lines[-10:])
        code = post(v, "/api/v1/code")[1]["code"]
        file = folder / "connect.ps1"  # as a browser saves it, but with the address that leads to the simulated screen
        file.write_bytes(v.request("GET", f"/connect/{code}.ps1")[1].replace(f" connect {ADDRESS} ".encode(), f" connect 127.0.0.1:{v.port} ".encode()))
        said, took = powershell(file)
        check("helper: it connects, and says so", "Connected to DeskGlance" in said, said)
        check("helper: without waiting for the screen to hang up", took < 8, took)
        check("helper: Claude Code's settings now use it", "deskglance.ps1" in (folder / "settings.json").read_text() if (folder / "settings.json").exists() else False)
        script = folder / "deskglance/deskglance.ps1"
        event = {"session_id": "s1", "prompt_id": "t1", "cwd": "/x/demo", "hook_event_name": "UserPromptSubmit"}
        powershell(script, stdin=json.dumps(event).encode())
        check("helper: an event shows on the screen", shows(v, "Working"), v.screen())
        check("helper: and the screen isn't taken for switched off", not list(folder.glob("deskglance/clocks/*.off")))
        said, _ = powershell(script, "disconnect")
        check("helper: it disconnects", "Disconnected" in said and not json.loads(v.request("GET", "/api/v1/status")[1])["computers"], said)
    finally:
        v.off()
        shutil.rmtree(folder, ignore_errors=True)


def quick():
    """A second update straight after the first, before it has finished proving itself."""
    v = updated("quick", "v2")
    try:
        check("quick: the first runs", v.wait(r"START slot=app1 .*fault=v2 ", 30) and v.ready(), v.lines[-10:])
        s = state(v)
        check("quick: it says it is on trial, and its version", s["trial"] and s["version"] == "0.1.0" and s["integration"] == "Claude" and s["design"] == {"glass": "Liquid Glass", "desktop": "Y2K Desktop"}[virtual.DESIGN], s)
        status, got = update(v, program("v3"))
        check("quick: another update is accepted at once", status == 200, (status, got))
        check("quick: and runs", v.wait(r"START slot=app0 .*fault=v3 ", 30) and v.ready(), v.lines[-10:])
        check("quick: and is approved", settled(v), state(v))
    finally:
        v.off()


def second():
    """A bad update when the good version is in the second slot, where a first install puts it. Then the power goes."""
    v = Virtual("second")
    try:
        ok = v.ready() and post(v, "/api/v1/settings", {"brightness": 44})[0] == 200 and update(v, program("v2"))[0] == 200
        check("second: a good version runs from the second slot", ok and v.wait(r"START slot=app1 .*fault=v2 ", 30) and v.ready(), v.lines[-10:])
        check("second: a bad one goes in the first", update(v, program("no-network"))[0] == 200 and v.wait(r"START slot=app0 .*fault=no-network ", 30), v.lines[-10:])
        check("second: the good one comes back", v.wait(r"START slot=app1 .*fault=v2 undone=1", 120) and v.ready(), v.starts())
        for i in (1, 2):
            v.off(); v.on()
            check(f"second: and stays after power cut {i}", v.ready() and v.starts()[-1][0] == "app1" and v.starts()[-1][2] == "v2", v.starts())
        check("second: with the settings", name_of(v) == 44)
        print(f"  second: starts {v.starts()}", flush=True)
    finally:
        v.off()


def stranger(name, other, fault, bootloader=None):
    """The state after a first install: a program we must never start in the first slot, and a version that fails in the second."""
    v = Virtual(name, fault, bootloader, layout="new", other=other)
    keep = v.stored(0)
    crashes = fault == "crash-3-times"

    def works():  # after 3 crashes only rescue mode runs, even for a version that would now have worked
        return state(v)["rescue"] if crashes else v.ready() and not state(v)["rescue"]
    try:
        # It says "Update undone" only if it did switch. Both faults are over their trial by now, with nowhere to go
        if crashes:
            check(f"{name}: it crashes 3 times and rescue mode takes over", v.wait("^RESCUE", 90) and v.up(10) and len(v.starts()) == 4, v.starts())
        else:
            check(f"{name}: it is up, without Wi-Fi", v.up(65), v.lines[-5:])
        check(f"{name}: its page works", works())
        status, got = post(v, "/api/v1/previous")
        check(f"{name}: 'go back' says there is nothing", status == 400 and "no previous" in got["message"], (status, got))
        check(f"{name}: the setup network is open", state(v)["online"] or "setup" in v.screen().lower(), v.screen())
        n = len(v.starts())
        v.off(); v.on()
        if crashes:  # it crashes afresh each time it is switched on
            v.wait("^RESCUE", 90, len(v.lines)); v.up(10)
        check(f"{name}: a power cut doesn't switch either", works(), v.starts())
        check(f"{name}: it only ever ran from its own slot", {s[0] for s in v.starts()} == {"app1"} and len(v.starts()) == n + (4 if crashes else 1), v.starts())
        check(f"{name}: the other program is untouched", v.stored(0) == keep)
        m = len(v.lines)
        check(f"{name}: an upload is still accepted, and runs", update(v, program("v2"))[0] == 200 and v.wait(r"START slot=app0 .*fault=v2 ", 30, m) and v.ready(), v.lines[-5:])
        print(f"  {name}: starts {[(s[0], s[1], s[2]) for s in v.starts()]}", flush=True)
    finally:
        v.off()


def strangers():
    """With and without start-up code that undoes updates by itself. The factory's doesn't."""
    foreign = patched(program("factory"), 288, b"SOMEBODY-ELSES\0")
    installer = patched(program("factory"), 320, b"installer\0")
    together((stranger, "factory program, no Wi-Fi", foreign, "no-join", NO_UNDO_BOOTLOADER), (stranger, "factory program, crashes", foreign, "crash-3-times", NO_UNDO_BOOTLOADER),
             (stranger, "installer, crashes", installer, "crash-3-times", NO_UNDO_BOOTLOADER), (stranger, "factory program, no Wi-Fi, undoing start-up", foreign, "no-join"),
             (stranger, "factory program, crashes, undoing start-up", foreign, "crash-3-times"))


def factory():
    b = NO_UNDO_BOOTLOADER
    together((good, "good, plain start-up", b), (returns, "crash-at-start, plain start-up", "crash-at-start", 90, b),
             (returns, "crash, plain start-up", "crash", 120, b), (returns, "freeze, plain start-up", "freeze", 200, b))


def factory_page():
    returns("no-page, plain start-up", "no-page", 200, NO_UNDO_BOOTLOADER)


def crowd():
    v = Virtual("crowd")
    try:
        check("crowd: it starts", v.ready(), v.lines[-10:])
        for what, host in (("a visitor", ADDRESS), ("a phone on the setup network", "connectivitycheck.gstatic.com")):
            quiet = v.crowd()
            if what != "a visitor":
                post(v, "/api/v1/wifi", {"name": "Nowhere", "password": "long enough 1"})
                check("crowd: setup opens", shows(v, "Network not found", 10), v.screen())
            answers = []
            for _ in range(5):
                try: answers.append(v.request("GET", "/", host=host)[0])
                except OSError as e: answers.append(type(e).__name__)
            check(f"crowd: {what} still gets in past {len(quiet)} silent ones", answers == [200 if host == ADDRESS else 302] * 5, answers)
            for s in quiet: s.close()
        check("crowd: one start, no restarts", len(v.starts()) == 1, v.starts())
    finally:
        v.off()


def setup():
    v = Virtual("setup")
    try:
        for i in range(3):
            check(f"start {i + 1} is normal", v.wait(r"HEALTH", 20) and "setup" not in v.screen().lower(), v.screen())
            v.off(); v.lines.clear(); v.on()
        check("off and on 4 times quickly opens setup", shows(v, "Wi-Fi setup", 20), v.screen())
        status, _ = v.request("GET", "/generate_204", host="connectivitycheck.gstatic.com")
        check("a phone looking for the internet is sent to the setup page", status == 302, status)
        check("the page lists networks", b"Home" in v.request("GET", "/api/v1/wifi")[1])
        for name, password, about in (("", "long enough 1", "name"), ("Home", "short", "8 to 63")):
            status, got = post(v, "/api/v1/wifi", {"name": name, "password": password})
            check(f"details that can't be right are refused, saying which: {about}", status == 400 and about in str(got), (status, got))
        for name, password, wrong in (("Home", "wrong password", "Wrong password"), ("Nowhere", "long enough 1", "Network not found")):
            check(f"{wrong}: the details are taken", post(v, "/api/v1/wifi", {"name": name, "password": password})[0] == 200)
            check(f"{wrong}: the screen says so", shows(v, wrong, 10), v.screen())
            s = state(v)
            check(f"{wrong}: so does the page", s["problem"] == wrong and not s["online"] and not s["trying"], s)
        post(v, "/api/v1/wifi", {"name": "Home", "password": "right password"})
        check("then the right one joins", shows(v, "Open " + ADDRESS, 10) and state(v)["online"], v.screen())
        v.up(31)
        v.off(); v.lines.clear(); v.on()
        check("after 30 s that count starts again", shows(v, ADDRESS, 30) and "setup" not in v.screen().lower(), v.screen())
        post(v, "/api/v1/settings", {"password": "forgotten one"})
        check("a password locks the page", v.request("GET", "/wifi")[0] == 401)
        for _ in range(3):
            v.off(); v.lines.clear(); v.on()
            v.wait(r"HEALTH", 20)
        check("off and on 4 times also removes a forgotten password", shows(v, "Wi-Fi setup", 20) and v.request("GET", "/wifi")[0] == 200, v.screen())
    finally:
        v.off()


def starts():
    """50 starts, on five clocks."""
    def ten(i):
        v = Virtual(f"starts-{i}")
        good, slowest = 0, 0
        try:
            for _ in range(10):
                n, t = len(v.starts()), time.time()
                if v.ready() and len(v.starts()) <= n + 1:
                    good += 1
                else:
                    print(f"  bad start on {i}:", *[f"{at - t:.1f} {l}" for at, l in v.lines if at >= t][-60:], sep="\n    ", flush=True)
                slowest = max(slowest, time.time() - t)
                v.off(); v.on()
        finally:
            v.off()
        return good, v.find(r"Guru|abort|panic"), slowest
    got = [("missing", [1], 0)] * 5
    def keep(i): got[i] = ten(i)
    together(*((keep, i) for i in range(5)))
    check("all 50 starts work", [g[0] for g in got] == [10] * 5, [g[0] for g in got])
    check("none crashed", not any(g[1] for g in got), got)
    print(f"  slowest start: page answering after {max(g[2] for g in got):.1f} s", flush=True)


def soak(seconds=0, events=1500):
    v = Virtual("soak")
    r = random.Random(5)
    try:
        check("it starts", v.ready())
        keys = [connect(v, f"PC{i}", f"m{i}") for i in range(8)]
        began, sent, bad = time.time(), 0, 0
        kinds = ["prompt", "tool", "batch_done", "question", "approval", "finished", "error", "stopped", "helper_done", "ended"]
        while time.time() < began + seconds or sent < events:
            for _ in range(20):
                s = send(v, r.choice(keys), r.choice(kinds), f"s{r.randrange(40)}", activity=r.choice(["command", "edit", "web"]), project="p" * r.randrange(1, 40))
                sent, bad = sent + 1, bad + (s != 200)
            v.request("GET", r.choice(["/", "/api/v1/status", "/wifi"]))
            post(v, "/api/v1/settings", {"brightness": r.randrange(20, 90)})
        v.wait(r"HEALTH", 10, len(v.lines))
        free = [(int(m[1]), int(m[2]), int(m[3]), int(m[4]), int(m[5])) for _, m in v.find(r"HEALTH up=(\d+) free=(\d+) lowest=(\d+) largest=(\d+) stack=(\d+)")]
        check("every event is accepted", bad == 0, (bad, sent))
        check("it never restarts", len(v.starts()) == 1, v.starts())
        third = len(free) // 3
        average = lambda x: sum(f[1] for f in x) / len(x)
        check("free memory doesn't keep falling", average(free[-third:]) > average(free[third:2 * third]) - 3000, free)
        print(f"  {sent} events in {time.time() - began:.0f} s; free memory {[f[1] for f in free]}, lowest ever {free[-1][2]}, main stack to spare {free[-1][4]}", flush=True)
    finally:
        v.off()


def long():
    soak(int(os.environ.get("SOAK_SECONDS", 1800)))


if __name__ == "__main__":
    parts = dict(story=story, helper=helper, refuse=refuse, updates=updates, page=page, crowd=crowd, setup=setup, quick=quick, second=second, strangers=strangers, starts=starts, soak=soak, factory=factory, factory_page=factory_page, long=long)
    run(*(parts[a] for a in virtual.choose(sys.argv[1:]) or ["story", "helper", "refuse", "updates", "page", "quick", "second", "strangers", "crowd", "setup", "starts", "soak"]))
