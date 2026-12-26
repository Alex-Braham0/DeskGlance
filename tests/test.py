"""Runs the tests, as many side by side as this PC has room for:
    .venv/Scripts/python tests/test.py               everything that needs no firmware build
    .venv/Scripts/python tests/test.py chip          the real firmware on simulated chips. Build it first: see README.md
    .venv/Scripts/python tests/test.py all           both
    .venv/Scripts/python tests/test.py rules virtual-story installer      only these. The start of a name will do
    --glass, --desktop    every simulated chip runs this design. Otherwise one run covers both: see EITHER below
    --new        and the 1,536 KB layout instead of the factory's
    --fresh      also draws the thousands of random pictures again, though the drawing code hasn't changed since they passed
    --list       only says what there is
What each part printed is kept in tests/build/results."""
import ctypes, json, os, subprocess, sys, time
from pathlib import Path
import claude_code, clock

HERE = Path(__file__).resolve().parent
RESULTS, LOCK = HERE / "build/results", HERE / "build/running.lock"
CORES = os.cpu_count() or 4
ROOM = max(4, CORES * 2 // 3)  # how much may run at once. Timing tests fail on a PC that is too busy
ALONE = ROOM
# Each part, and how many cores it keeps busy. For simulated chips that is how many it runs at a time
QUICK = {"rules": 1, "joining": 1, "site": 1, "glass": 5, "desktop": 4, "connect-ps1": 4, "connect-sh": 4, "page-settings": 1, "page-updates": 1,
         "real-whole_story": ALONE, "real-trouble": 2, "real-two_at_once": 3, "real-never_in_the_way": ALONE}  # ALONE: these measure how fast things are
CHIP = {**{f"virtual-{p}": n for p, n in dict(story=1, helper=1, refuse=1, updates=4, page=2, quick=1, second=1, strangers=5, crowd=1, setup=1, starts=5, soak=1, factory=4, factory_page=1).items()},
        **{f"rescue-{p}": n for p, n in dict(each=5, two=2, storage=1, password=1, screen=1, undo=1).items()}, "swap-swap": 4, "swap-undo": 4,
        **{f"together-{p}": 1 for p in ("install", "crash", "always")},
        **{f"trial-{p}": n for p, n in dict(use=1, refuse=1, pulls=2, crash=2, freeze=1, alone=1, wifi=1).items()},
        **{f"installer-{p}": n for p, n in dict(install=1, refuse=1, cuts=4, slot1=2, back=4, sent=3, freeze=1, layouts=4, rehearsal=1, ways_back=3, setup=3, pulls=4, page=1, browser=1).items()}}
# These measure how soon something arrives, so they wait until the simulated chips are done
TIMED = {"virtual-helper", *(k for k in QUICK if k.startswith(("real", "connect")))}
# Undoing and rescuing don't depend on the look, and mostly wait. These run the Y2K Desktop, which takes far less work to draw
EITHER = {"virtual-page", "virtual-quick", "virtual-second", "virtual-factory", "virtual-factory_page", "rescue-two", "rescue-storage", "rescue-password", "rescue-screen", "rescue-undo"}


def command(name, options):
    file, _, part = name.partition("-")
    if name in EITHER and "glass" not in options and "desktop" not in options: options = [*options, "desktop"]
    more = [w for w in options if (file in ("virtual", "rescue") and w != "fresh") or (file, w) == ("trial", "desktop")]
    return [sys.executable, str(HERE / f"test_{file}.py"), *more, *([part] if part else [])]


def free():
    """Megabytes of memory to spare, where we know how to ask."""
    if os.name != "nt": return 10 ** 6
    class Status(ctypes.Structure):
        _fields_ = [("size", ctypes.c_ulong), ("load", ctypes.c_ulong), *((n, ctypes.c_ulonglong) for n in ("all", "free", "a", "b", "c", "d", "e"))]
    s = Status(size=ctypes.sizeof(Status))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s))
    return s.free >> 20


def only_us():
    """Two runs at once would use the same files. The lock goes away with this program, however it ends."""
    LOCK.parent.mkdir(exist_ok=True)
    f = open(LOCK, "a+b")
    for tries in range(1200):
        try:
            f.seek(0)
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return f
        except OSError:
            if not tries: print("Someone else is running the tests here. Waiting for them to finish.", flush=True)
            time.sleep(1)
    sys.exit("They still haven't finished after 20 minutes")


def choose(words):
    if words in ([], ["quick"]): return dict(QUICK)
    if words == ["chip"]: return dict(CHIP)
    if words == ["all"]: return {**QUICK, **CHIP}
    everything = {**QUICK, **CHIP}
    for w in words:
        if not any(k.startswith(w) for k in everything): sys.exit(f"There is no test called {w}. See --list")
    return {k: n for k, n in everything.items() if any(k.startswith(w) for w in words)}


def main():
    options = [a[2:] for a in sys.argv[1:] if a.startswith("--")]
    if wrong := set(options) - {"glass", "desktop", "new", "fresh", "list"}: sys.exit(f"Unknown: {', '.join(sorted(wrong))}")
    wanted = choose([a for a in sys.argv[1:] if not a.startswith("--")])
    if "list" in options: return print("\n".join(wanted))
    skipped = [k for k in wanted if k.startswith("real") and not claude_code.find_program()] + [k for k in wanted if k == "connect-ps1" and os.name != "nt"]
    if skipped: print("SKIPPED, as Claude Code or Windows is missing:", ", ".join(skipped))
    lock = only_us()
    if any(k in QUICK for k in wanted): clock.build()  # once, before the parts that share it
    RESULTS.mkdir(parents=True, exist_ok=True)
    began, running, bad, times = time.time(), [], [], {}
    try: before = json.loads((RESULTS / "times.json").read_text())
    except (OSError, ValueError): before = {}
    # Longest first by the last run here, so that nothing long is left for the end. The ones that need the PC to themselves come last
    todo = sorted((k for k in wanted if k not in skipped), key=lambda k: (wanted[k] == ALONE and k in QUICK, k in TIMED, -before.get(k, 30) * wanted[k] ** 0.5))
    env = {**os.environ, "PYTHONIOENCODING": "utf-8", **({"DESKGLANCE_FRESH": "1"} if "fresh" in options else {})}
    while todo or running:
        for r in running[:]:
            name, p, at, file = r
            if p.poll() is None and time.time() - at < 400: continue
            late = p.poll() is None
            if late: subprocess.run(["taskkill", "/F", "/T", "/PID", str(p.pid)], capture_output=True) if os.name == "nt" else p.kill()
            p.wait(); file.close(); running.remove(r)
            out = Path(file.name).read_text(encoding="utf-8", errors="replace").rstrip()
            times[name] = time.time() - at
            print(f"{'FAILED' if p.returncode else 'ok':6} {name:24} {times[name]:5.0f} s   {out.splitlines()[-1] if out else ''}", flush=True)
            if p.returncode:
                bad.append(name)
                print("       " + (out + ("\nstopped: took too long" if late else "")).replace("\n", "\n       "), flush=True)
                if "why=5" in out or "Interrupt wdt" in out or "', 5, " in out: print("       A busy PC can cause this one. Run it again when it is quiet: see tests/README.md", flush=True)
        used = sum(wanted[r[0]] for r in running)
        chips = any(r[0] in CHIP and r[0] not in TIMED for r in running)
        fits = next((k for k in todo if used + wanted[k] <= ROOM and not (chips and k in TIMED)), None)
        if fits and (not running or free() > 400):
            todo.remove(fits)
            file = open(RESULTS / f"{fits}.txt", "w", encoding="utf-8")
            running.append((fits, subprocess.Popen(command(fits, options), stdout=file, stderr=subprocess.STDOUT, env=env), time.time(), file))
        time.sleep(0.1 if fits else 0.2)
    (RESULTS / "times.json").write_text(json.dumps({**before, **times}))
    print(f"{len(times) - len(bad)} of {len(times)} parts passed in {time.time() - began:.0f} s" + (f". FAILED: {', '.join(bad)}" if bad else ""))
    lock.close()
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
