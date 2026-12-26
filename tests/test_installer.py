"""The real installer on simulated screens: installing, refusing, losing power, and going back.
    .venv/Scripts/python tests/test_installer.py [install refuse cuts slot1 back sent freeze layouts rehearsal ways_back setup pulls page browser]
Each part has its own simulated screens, so parts can run side by side. With no names, all of them run, four screens at a time.
Whenever a different program takes over, the simulator is switched off and on in place of the chip's own restart (see firmware/installer/README.md)."""
import hashlib, os, random, re, socket, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor
from check import check, run, together
from virtual import ADDRESS
from virtual_installer import (CHOSEN_RUNS, FACTORY, FACTORY_RUNS, FACTORY_SLOT_2, HERE, INSTALLER_RUNS, NEW, PROJECT, SLOT_1, SLOT_2, Box, choice,
                               example, firmware, installer, seal, site, storage)

sha = lambda b: hashlib.sha256(b).hexdigest()


def untouched(v, photos=False):
    """Is everything except the small settings areas (and perhaps the factory program's files) as it was?
    `photos`: those files too. Without them the real factory program is as good as gone, so nothing may start it."""
    now = v.flash()
    return now[:0x9000] == v.first[:0x9000] and now[SLOT_1:SLOT_2] == v.first[SLOT_1:SLOT_2] and (not photos or now[SLOT_2:] == v.first[SLOT_2:])


def install():
    """The whole way: uploaded on the factory's page, a version chosen and installed, then another one uploaded to that."""
    v = Box("install", None, once=True)
    try:
        check("the stand-in for the factory program runs", v.ready() and v.started(FACTORY_RUNS))
        status, got = v.json("/api/v1/update", installer())
        check("it takes the installer", status == 200, got)
        v.again(1.5)
        check("the installer starts, from the second slot", v.started(r"START installer slot=app1 .*storage=0"), v.lines[-10:])
        check("it finds the Wi-Fi details already there", v.wait(r"SAVED Home/right password", 10))
        check("it joins by itself", v.online(), v.state())
        time.sleep(0.5)
        check("the screen shows its address", ADDRESS in v.screen() and "setup" not in v.screen().lower(), v.screen())
        status, page = v.request("GET", "/")
        import gzip
        check("its page is whole", status == 200 and gzip.decompress(page) == (PROJECT / "firmware/installer/page.html").read_bytes().replace(b"\r\n", b"\n"))
        status, saved = v.request("GET", "/api/backup", timeout=60)
        check("the backup is the whole storage", status == 200 and saved == v.flash(), (status, len(saved)))
        chosen, before = firmware("chosen", 1_000_000), v.flash()
        status, got = v.send(chosen, sha(chosen))
        check("a file bigger than the factory's slot is taken and checked", status == 200 and got["file"]["sha256"] == sha(chosen) and got["phase"] == "ready", got)
        after = v.flash()
        check("so far only the factory program's files have changed", after[:SLOT_2] == before[:SLOT_2] and after[SLOT_2:SLOT_2 + len(chosen)] == chosen)
        check("the screen asks for a yes", v.wait("SCREEN Ready to install", 5), v.screen())  # it is drawn just after the page gets its answer
        check("a yes for another file is refused", v.install(b"something else")[0] == 400)
        h = v.json("/api/state")[1]["health"]
        check("it says how the chip is doing", h["free"] >= h["lowest"] > 0 and h["free"] >= h["piece"] > 0 and h["start"], h)
        check("the right yes is accepted", v.install(chosen)[0] == 200)
        check("the table is changed", v.wait(r"STEP changed", 15), v.lines[-10:])
        check("the screen said not to unplug it", v.find("DON'T UNPLUG"))
        time.sleep(0.5)
        end = v.flash()
        check("it is the new table, byte for byte", end[0x8000:0x9000] == NEW.ljust(0x1000, b"\xff"))
        check("nothing else moved", end[:0x8000] == before[:0x8000] and end[0xE000:SLOT_2 + len(chosen)] == after[0xE000:SLOT_2 + len(chosen)])
        v.again()
        check("the chosen firmware runs from the new second slot", v.started(CHOSEN_RUNS) and v.ready(), v.lines[-10:])
        second = firmware("second", 1_400_000)
        status, got = v.json("/api/v1/update", second)
        check("it takes another firmware, of 1.4 MB", status == 200, got)
        v.again(1.5)
        check("which runs from the first slot", v.started(r"START slot=app0 .*fault=second") and v.ready(), v.lines[-10:])
        third = firmware("third")
        check("and that takes another", v.json("/api/v1/update", third)[0] == 200)
        v.again(1.5)
        check("which runs from the second", v.started(r"START slot=app1 .*fault=third") and v.ready(), v.lines[-10:])
    finally:
        v.off()


def refuse():
    v = Box("refuse")
    try:
        check("refuse: it starts", v.online(), v.lines[-10:])
        good = firmware("chosen")
        bad = bytearray(good); bad[200000] ^= 1
        chip = bytearray(good); chip[12] = 12
        early = {"random bytes": random.Random(1).randbytes(300000), "a program for another chip": seal(bytes(chip)), "something too big": good + bytes(0x180001 - len(good)),
                 "a cable file": (PROJECT / "firmware/installer/.pio/build/virtual/firmware.factory.bin").read_bytes(), "something tiny": b"hello", "an empty file": b""}
        for what, data in early.items():
            status, got = v.send(data) if data else v.json("/api/firmware", b"", X_Sha256="")
            if not data: status, got = v.request("POST", "/api/firmware", b"")[0], {"message": "-"}
            check(f"{what} is refused, and the page hears why", status == 400 and got.get("message"), (status, got))
            check(f"not a byte is written for {what}", untouched(v, photos=True))
        late = {"a damaged program": (bytes(bad), ""), "half a program": (good[:300000], ""), "a program with more after it": (good + bytes(5000), ""), "a file unlike the list's": (good, sha(b"x"))}
        for what, (data, want) in late.items():
            status, got = v.send(data, want)
            check(f"{what} is refused", status == 400 and "hasn't been installed" in got.get("message", ""), (status, got))
            check(f"nothing waits to be installed after {what}", v.state().get("file", 0) is None and v.install(data)[0] == 400)
        with socket.create_connection(("127.0.0.1", v.port)) as s:  # the browser closes half way
            s.sendall(f"POST /api/firmware HTTP/1.1\r\nHost: {ADDRESS}\r\nContent-Length: {len(good)}\r\n\r\n".encode() + good[:250000])
            time.sleep(1)
        check("an upload cut off half way changes nothing", v.wait(r"UPLOAD The upload stopped", 40) and v.state()["phase"] == "idle", v.state())
        check("another website can't send files", v.request("POST", "/api/firmware", good[:2000], Origin="http://evil.example")[0] == 403)
        check("nor reach it under another name", v.request("GET", "/api/state", host="evil.example")[0] == 403)
        check("the table and both programs are untouched", untouched(v))
        other = seal(good[:288] + b"SOMEBODY-ELSES\0" + good[303:])
        check("another project's file can be sent", v.send(other)[0] == 200)
        check("but not installed without insisting", v.install(other)[0] == 400)
        check("a good file, known to be ours, is still accepted afterwards", v.send(good, sha(good))[1]["file"]["ours"])
        check("it never restarted", len(v.find(INSTALLER_RUNS)) == 1)
        check("and it installs", v.install(good)[0] == 200 and v.wait("STEP changed", 15))
        v.again()
        check("the good file runs", v.started(CHOSEN_RUNS))
    finally:
        v.off()


def cut(where, then, slot=2):
    """Power lost at one exact point."""
    name = f"cut-{where}" + ("-slot1" if slot == 1 else "")
    v = Box(name, f"cut-{where}", slot=slot)
    try:
        good = firmware("chosen")
        check(f"{name}: it starts", v.online(), v.lines[-10:])
        if where == "receiving":
            with socket.create_connection(("127.0.0.1", v.port)) as s:
                s.sendall(f"POST /api/firmware HTTP/1.1\r\nHost: {ADDRESS}\r\nContent-Length: {len(good)}\r\n\r\n".encode() + good[:50000])
                hit = v.wait("STOPPED", 20)
        else:
            with ThreadPoolExecutor(1) as pool:
                sent = pool.submit(v.json, "/api/firmware", good, 8 if where == "ready" else 60)
                if where != "ready":
                    check(f"{name}: the file is taken", sent.result()[0] == 200, sent.result())
                    v.install(good)
                if where == "finishing": v.wait("STEP changed", 20)
                hit = v.wait("STOPPED", 20)
        check(f"{name}: it gets that far", hit, v.lines[-10:])
        v.again()
        if then == "dark":
            check(f"{name}: nothing starts, the one accepted risk", not v.started("START", 10), v.lines[-10:])
        elif then == "chosen":
            check(f"{name}: the chosen firmware runs", v.started(CHOSEN_RUNS) and v.ready(), v.lines[-10:])
        elif then == "finishes":
            check(f"{name}: the installer comes back and finishes the job", v.started("STEP finishing"), v.lines[-10:])
            v.again()
            check(f"{name}: then the chosen firmware runs", v.started(CHOSEN_RUNS) and v.ready(), v.lines[-10:])
        else:
            check(f"{name}: the installer is back", v.started(INSTALLER_RUNS) and v.online(), v.lines[-10:])
            check(f"{name}: the table and both programs are as they were", untouched(v))
            early = where == "receiving"  # that is just before the first byte is written
            check(f"{name}: going back is offered only if the factory program's files are whole", v.state()["canLeave"] == early == untouched(v, photos=True), v.state())
    finally:
        v.off()


def cuts():
    together(*((cut, w, "installer") for w in ("receiving", "ready", "confirmed", "noted")), (cut, "erased", "dark"), (cut, "half", "dark"), (cut, "changed", "chosen"))


def slot1():
    """The factory program happened to run from slot 2, so the installer landed in slot 1."""
    v = Box("slot1", slot=1)
    try:
        good = firmware("chosen")
        check("slot1: it starts there", v.online() and v.started(r"START installer slot=app0 .*storage=0"), v.lines[-10:])
        check("slot1: a file is taken and confirmed", v.send(good)[0] == 200 and v.install(good)[0] == 200)
        check("slot1: after the table, it starts once more and points the box at slot 2", v.wait("STEP finishing", 30), v.lines[-10:])
        v.again()
        check("slot1: the chosen firmware runs", v.started(CHOSEN_RUNS) and v.ready(), v.lines[-10:])
    finally:
        v.off()
    together((cut, "changed", "finishes", 1), (cut, "finishing", "chosen", 1))


def leaves(name, fault, seconds, button=False, **more):
    v = Box(name, fault, fast=True, **more)
    try:
        check(f"{name}: it starts", v.started(INSTALLER_RUNS))
        if button:
            v.online()
            check(f"{name}: the button is accepted", v.json("/api/leave", b" ")[0] == 200)
        check(f"{name}: it goes back by itself", v.wait("STEP leaving", seconds), v.lines[-10:])
        n = len(v.find(INSTALLER_RUNS))
        if "crash" in fault or fault == "freeze": check(f"{name}: after 3 crashes, not sooner", n == 3, n)  # the third crash is counted at the fourth start, before START is said
        v.again()
        check(f"{name}: the factory program runs", v.started(FACTORY_RUNS) and v.ready(), v.lines[-10:])
        check(f"{name}: with its table, program and files as they were", untouched(v, photos=True))
        check(f"{name}: and its Wi-Fi details", storage()[64:64 + 9 * 32] == v.flash(0x9040, 9 * 32))
        check(f"{name}: it can take the installer again", v.json("/api/v1/update", installer())[0] == 200)
    finally:
        v.off()


def back():
    together((leaves, "crash", "crash", 40), (leaves, "crash-later", "crash-later", 60), (leaves, "unused", "unused", 50), (leaves, "button", "none", 20, True))


def stays(name, fault="none", how=None, **more):
    """Once a file has been sent, the factory program can't run any more. Nothing may start it: no button, wait, crash or plug."""
    v = Box(name, fault, fast=fault.startswith("crash"), **more)
    try:
        if how:
            check(f"{name}: it starts, and could still go back", v.online() and v.state()["canLeave"], v.state())
            how(v)
            check(f"{name}: now it can't", not v.state()["canLeave"], v.state())
        if fault.startswith("crash"):
            check(f"{name}: it goes on trying", next((True for _ in range(400) if len(v.find(INSTALLER_RUNS)) >= 5 or time.sleep(0.2)), False), len(v.find(INSTALLER_RUNS)))
        else:
            check(f"{name}: it is online", v.online(), v.lines[-10:])
            check(f"{name}: the button is refused", v.json("/api/leave", b" ")[0] == 400)
            if fault == "unused": time.sleep(26)  # it would leave after 20 seconds
        check(f"{name}: it never leaves", not v.find("STEP leaving"), v.lines[-10:])
        v.again()
        check(f"{name}: the installer starts again", v.started(INSTALLER_RUNS), v.lines[-10:])
        if fault == "none":
            good = firmware("chosen")
            check(f"{name}: and a file can still be installed", v.online() and v.send(good)[0] == 200 and v.install(good)[0] == 200 and v.wait("STEP changed", 15), v.lines[-10:])
            v.again()
            check(f"{name}: which runs", v.started(CHOSEN_RUNS) and v.ready(), v.lines[-10:])
    finally:
        v.off()


def whole_file(v): v.send(firmware("chosen"))


def part_of_a_file(v):
    data = firmware("chosen")
    with socket.create_connection(("127.0.0.1", v.port), 10) as s:
        s.sendall(f"POST /api/firmware HTTP/1.1\r\nHost: {ADDRESS}\r\nContent-Length: {len(data)}\r\n\r\n".encode() + data[:20000])
        time.sleep(1)
    v.wait("UPLOAD", 40)


def sent():
    together((stays, "sent", "none", whole_file), (stays, "part-sent", "none", part_of_a_file), (stays, "sent-unused", "unused", whole_file))
    v = lambda *a: stays(*a, files=False)
    together((v, "sent-crash", "crash"), (v, "sent-crash-later", "crash-later"))


def freeze():
    leaves("freeze", "freeze", 110)


def strange(name, layout, **more):
    v = Box(name, layout=layout, **more)
    try:
        check(f"{name}: it starts", v.online() and v.started("storage=2"), v.lines[-10:])
        check(f"{name}: the screen says so", "Can't install" in v.screen(), v.screen())
        status, got = v.send(firmware("chosen"))
        check(f"{name}: a file is refused", status == 400 and "nothing was changed" in got["message"], got)
        check(f"{name}: not a byte is written", untouched(v, photos=True))
        check(f"{name}: it goes back when asked", v.json("/api/leave", b" ")[0] == 200 and v.wait("STEP leaving", 10))
        v.again()
        check(f"{name}: the factory program runs", v.started(FACTORY_RUNS), v.lines[-10:])
    finally:
        v.off()


def stranded():
    """A layout we don't know, and nothing to go back to: refusing everything would trap the box."""
    v = Box("stranded", layout=changed(("app1", 0xD0000, 0xC0000), ("app1", 0xD0000, 0xB0000)), factory=False)
    try:
        good = firmware("chosen")
        check("stranded: it starts", v.online() and v.state()["storage"] == "other" and not v.state()["canLeave"], v.state())
        check("stranded: a file is taken", v.send(good)[0] == 200 and v.install(good)[0] == 200 and v.wait("STEP switched", 15), v.lines[-10:])
        check("stranded: the table is untouched", v.flash(0x8000, 0x1000) == v.first[0x8000:0x9000])
        v.again()
        check("stranded: and runs", v.started(r"START slot=app0 .*fault=chosen"), v.lines[-10:])
    finally:
        v.off()


def already(slot):
    """The box already has the new layout."""
    name, there = f"already-new-slot{slot}", "app1" if slot == 1 else "app0"
    v = Box(name, layout=NEW, slot=slot)
    try:
        good, table = firmware("chosen"), v.flash(0x8000, 0x1000)
        check(f"{name}: it knows", v.online() and v.started("storage=1"), v.lines[-10:])
        status, got = v.send(good, sha(good))
        check(f"{name}: a file is taken", status == 200, got)
        check(f"{name}: into the spare slot", v.flash(SLOT_2 if slot == 1 else SLOT_1, len(good)) == good)
        check(f"{name}: and confirmed", v.install(good)[0] == 200 and v.wait("STEP switched", 15), v.lines[-10:])
        time.sleep(0.5)
        check(f"{name}: the table was never written", v.flash(0x8000, 0x1000) == table and not v.find("STEP (erased|changed)"))
        v.again()
        check(f"{name}: the chosen firmware runs", v.started(rf"START slot={there} .*fault=chosen") and v.ready(), v.lines[-10:])
    finally:
        v.off()


def changed(*swaps):
    """The factory's table with something different, and its checksum put right."""
    import struct
    body = FACTORY[:-32]
    for (name, *old), (_, *new) in [swaps]:
        at = body.index(name.encode()) - 8
        assert struct.unpack_from("<II", body, at) == tuple(old)
        body = body[:at] + struct.pack("<II", *new) + body[at + 8:]
    return body + b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(body).digest()


def layouts():
    together((strange, "smaller-photos", changed(("storage", 0x190000, 0x270000), ("storage", 0x190000, 0x260000))),
             (strange, "moved-photos", changed(("storage", 0x190000, 0x270000), ("storage", 0x1A0000, 0x260000))),
             (strange, "no-photos", FACTORY[:128] + b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(FACTORY[:128]).digest()),
             (stranded,), (already, 1), (already, 2))


def rehearsal():
    """It takes no files: a file would go over the factory program's own, and then there is nothing to go back to."""
    v = Box("rehearsal", build="virtual_rehearsal")
    try:
        good = firmware("chosen")
        check("rehearsal: it starts, and says what it is", v.online() and v.state()["rehearsal"] and "Rehearsal" in v.screen(), v.screen())
        status, got = v.send(good, sha(good))
        check("rehearsal: a file is refused, and it says why", status == 400 and "rehearsal" in got.get("message", ""), (status, got))
        check("rehearsal: not a byte is written", untouched(v, photos=True) and not v.state()["canTake"])
        check("rehearsal: it goes back when asked", v.json("/api/leave", b" ")[0] == 200 and v.wait("STEP leaving", 10), v.lines[-10:])
        v.again()
        check("rehearsal: the factory program runs, with everything it had", v.started(FACTORY_RUNS) and v.ready() and untouched(v, photos=True), v.lines[-10:])
        code = (PROJECT / "firmware/installer/.pio/build/virtual_rehearsal/firmware.bin").read_bytes()
        check("rehearsal: the new table isn't even in it", NEW not in code and NEW in installer())
    finally:
        v.off()


def rehearsal_ends(name, fault="none", how=None):
    """However a rehearsal ends, even in the middle of something, the next start is the factory program."""
    v = Box(name, fault, build="virtual_rehearsal", fast=fault != "none")
    try:
        check(f"{name}: the way back is set before anything else", v.wait("STEP home", 15), v.lines[-10:])
        if how: how(v)
        if fault != "none": check(f"{name}: it breaks", v.wait("register dump", 40), v.lines[-10:])
        v.again()
        check(f"{name}: the factory program runs", v.started(FACTORY_RUNS) and v.ready(), v.lines[-10:])
        check(f"{name}: with its table, program and files as they were", untouched(v, photos=True))
        check(f"{name}: and its Wi-Fi details", storage()[64:64 + 9 * 32] == v.flash(0x9040, 9 * 32))
    finally:
        v.off()


def half_sent(v):
    data = firmware("chosen")
    check("rehearsal-half-sent: it is online", v.online())
    s = socket.create_connection(("127.0.0.1", v.port), 10)
    s.sendall(f"POST /api/firmware HTTP/1.1\r\nHost: {ADDRESS}\r\nContent-Length: {len(data)}\r\n\r\n".encode() + data[:len(data) // 2])
    check("rehearsal-half-sent: it refuses", v.wait("UPLOAD This", 10), v.lines[-10:])
    time.sleep(1)
    s.close()


def no_way_back(name, **more):
    v = Box(name, build="virtual_rehearsal", **more)
    try:
        check(f"{name}: with nothing to go back to, the screen says so", v.online() and "No way back" in v.screen() and not v.state()["canLeave"], v.screen())
        check(f"{name}: and it never claims otherwise", not v.find("STEP home"))
    finally:
        v.off()


def ways_back():
    together((rehearsal_ends, "rehearsal-plug-pulled"), (rehearsal_ends, "rehearsal-crash", "crash"), (rehearsal_ends, "rehearsal-freeze", "freeze"))
    together((rehearsal_ends, "rehearsal-half-sent", "none", half_sent), (lambda: no_way_back("rehearsal-alone", factory=False),), (lambda: no_way_back("rehearsal-files-gone", files=False),))


def setup(name, wifi, words):
    v = Box(name, wifi=wifi, fast=True)
    try:
        check(f"{name}: it opens its own network", v.wait(r"SCREEN Wi-Fi setup", 70), v.lines[-10:])
        check(f"{name}: a phone looking for the internet is sent to the page", v.request("GET", "/generate_204", host="connectivitycheck.gstatic.com")[0] == 302)
        check(f"{name}: the page answers there", v.request("GET", "/", host="192.168.4.1")[0] == 200)
        quiet = v.crowd()
        check(f"{name}: and past {len(quiet)} silent visitors", all(v.request("GET", "/", host="192.168.4.1")[0] == 200 for _ in range(3)))
        for s in quiet: s.close()
        check(f"{name}: a backup isn't given to strangers", v.request("GET", "/api/backup", host="192.168.4.1")[0] == 400)
        check(f"{name}: a wrong password is noticed", v.json("/api/wifi", b"Home\nwrong password")[0] == 200 and v.wait("SCREEN Wrong password", 10), v.screen())
        check(f"{name}: a file by hand works even so", v.send(firmware("chosen"))[0] == 200)
        v.json("/api/wifi", b"Home\nright password")
        check(f"{name}: the right one joins", v.online(10), v.state())
        if words == "keeps": check(f"{name}: the factory's saved details are as they were", v.flash(0x9040, 9 * 32) == v.first[0x9040:0x9040 + 9 * 32])
    finally:
        v.off()


def setups():
    together((setup, "no-wifi", storage(""), ""), (setup, "old-password", storage("Home", "old password"), "keeps"), (setup, "damaged-settings", random.Random(3).randbytes(0x5000), ""))


def pulls():
    """The plug pulled at random moments, from the start of the upload to the restart."""
    good = firmware("chosen")
    def one(seed):
        r, tally = random.Random(seed), []
        for i in range(6):
            v = Box(f"pull-{seed}")
            try:
                if not v.online():
                    return [("bad start", v.lines[-5:])]
                with ThreadPoolExecutor(1) as pool:
                    def go(): v.send(good); v.install(good)
                    job = pool.submit(go)
                    v.wait("STEP receiving", 10)
                    if i % 2: v.wait("STEP confirmed", 20)
                    time.sleep(r.random() * (0.9 if i % 2 else 3))
                    v.off()
                    job.result()
                table = v.flash(0x8000, 0x1000)
                kind = "factory" if table == v.first[0x8000:0x9000] else "new" if table == NEW.ljust(0x1000, b"\xff") else "torn"
                v.again(0)
                ran = v.started(INSTALLER_RUNS if kind == "factory" else CHOSEN_RUNS, 6 if kind == "torn" else 20)
                tally.append((kind, ran))
            finally:
                v.off()
        return tally
    with ThreadPoolExecutor(4) as pool:
        got = [x for t in pool.map(one, range(4)) for x in t]
    check("whichever table was there, the right program starts", all(ran is True for kind, ran in got if kind != "torn"), got)
    print("  pulled at random:", {k: sum(x[0] == k for x in got) for k in {x[0] for x in got}}, flush=True)


def page():
    done = subprocess.run(["node", str(HERE / "test_installer_page.mjs")], capture_output=True, text=True, encoding="utf-8", timeout=30)
    for line in done.stdout.splitlines():
        m = re.match(r"(ok|FAILED) (.*)", line)
        if m: check(m[2], m[1] == "ok")
    check("the page's choosing logic runs", done.returncode == 0 and "ok" in done.stdout, done.stderr)
    tool = PROJECT / "firmware/device/.pio/build/claude/partitions.bin"
    if tool.exists():
        check("our table is what Espressif's tool makes", tool.read_bytes().rstrip(b"\xff") == NEW)


def door(box):
    """One address for the browser, although each start of the simulator gets another."""
    server = socket.create_server(("127.0.0.1", 0))
    def copy(a, b):
        try:
            while data := a.recv(65536): b.sendall(data)
            b.shutdown(socket.SHUT_WR)
        except OSError:
            a.close(); b.close()
    def serve():
        while True:
            a = server.accept()[0]
            try:
                b = socket.create_connection(("127.0.0.1", box.port), 5)
                b.settimeout(None)
            except OSError:
                a.close()
                continue
            for pair in ((a, b), (b, a)): threading.Thread(target=copy, args=pair, daemon=True).start()
    threading.Thread(target=serve, daemon=True).start()
    return server.getsockname()[1]


def browser():
    """A person's way through the page, in a real browser: no list at first, then a choice and an install."""
    files = example()
    v = Box("browser")
    try:
        check("browser: the installer starts", v.online(), v.lines[-10:])
        def swap():
            if v.wait("STEP changed", 100): v.again()
        threading.Thread(target=swap, daemon=True).start()
        run_ = subprocess.Popen(["node", str(HERE / "browse_installer.mjs"), f"http://127.0.0.1:{door(v)}/", str(v.folder)], stdout=subprocess.PIPE, text=True, encoding="utf-8")
        n = 0
        for line in run_.stdout:
            m = re.match(r"(ok|FAILED) (.*)", line)
            if m: check(m[2], m[1] == "ok"); n += 1
            elif line.startswith("SITE"): site(files, 8099)
            else: print("  " + line.rstrip())
        check("browser: it got to the end", n == 16, n)
        check("browser: the firmware that was chosen runs", v.started(CHOSEN_RUNS), v.lines[-10:])
    finally:
        v.off()


if __name__ == "__main__":
    parts = dict(install=install, refuse=refuse, cuts=cuts, slot1=slot1, back=back, sent=sent, freeze=freeze, layouts=layouts, rehearsal=rehearsal, ways_back=ways_back, setup=setups, pulls=pulls, page=page, browser=browser)
    run(*(parts[a] for a in sys.argv[1:] or parts))
