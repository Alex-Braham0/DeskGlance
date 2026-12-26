"""Connects this PC to pretend clocks with the real helpers, each in a throwaway Claude settings folder.
    test_connect.py ps1    the Windows helper
    test_connect.py sh     the Mac and Linux helper, through Git's shell
Each story has its own computer and clocks, so they run side by side: nearly all the time goes in starting shells."""
import json, os, shutil, subprocess, sys, tempfile, threading, time, urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import clock as sandbox
from check import check, run

KIND = sys.argv[1]
lib = sandbox.load(sandbox.build())
BASH = r"C:\Program Files\Git\bin\bash.exe" if os.name == "nt" else "/bin/sh"
root = Path(tempfile.mkdtemp(prefix="deskglance-"))
SECRETS = ["SECRET-PROMPT", "SECRET-COMMAND", "SECRET-REPLY", "SECRET-FILE", "secret-parent"]
OURS = "/deskglance/deskglance."
SHELLS = threading.Semaphore(5)  # each takes about 70 MB, so not too many at once
TIMED = threading.local()       # when this thread's last shell began, and how long it took, without the wait for its turn


def new_line(clock):
    return json.loads(clock.request(clock.now(), "POST", "/api/v1/code")[1])["windows_file" if KIND == "ps1" else "unix"]


class Computer:
    def __init__(self, name, settings=None):
        self.config = root / name / ".claude dir"  # a space, to catch bad quoting
        self.config.mkdir(parents=True)
        self.settings = self.config / "settings.json"
        if settings is not None:
            self.settings.write_text(settings, encoding="utf-8", newline="")
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("CLAUDE")}
        self.env.update(CLAUDE_CONFIG_DIR=str(self.config) if KIND == "ps1" else self.config.as_posix(), COMPUTERNAME=name)
        self.helper = self.config / "deskglance" / f"deskglance.{KIND}"

    def shell(self, line, stdin=b"", **env):
        args = line if KIND == "ps1" else [BASH, "-c", line]
        with SHELLS:
            TIMED.began = time.time()
            p = subprocess.run(args, input=stdin, capture_output=True, env={**self.env, **env}, timeout=30)
            TIMED.took = time.time() - TIMED.began
        return p.returncode, (p.stdout + p.stderr).decode("utf-8", "replace")

    def connect(self, clock, line=None):
        line = line or new_line(clock)
        if KIND == "sh":
            return self.shell(line)
        file = self.config / "deskglance-connect.ps1"  # as the browser would save it
        file.write_bytes(urllib.request.urlopen(f"http://{clock.address}{line}", timeout=5).read())
        return self.shell(f'powershell -NoProfile -ExecutionPolicy Bypass -File "{file}"')

    def command(self):
        s = json.loads(self.settings.read_text(encoding="utf-8"))
        return next(h["command"] for g in s["hooks"]["Stop"] for h in g["hooks"] if OURS in h["command"])

    def event(self, name, project="secret-parent/demo", folder=None, home=None, **more):
        """Runs the hook just as Claude Code would: the command from the settings, with the event on stdin."""
        e = {"session_id": "sess-1", "transcript_path": "C:\\secret-parent\\x.jsonl", "cwd": "/x/secret-parent/elsewhere", "prompt_id": "turn-1", "hook_event_name": name, **more}
        line = self.command()
        line = line if KIND == "sh" else line.replace("powershell.exe", "powershell", 1)
        env = {"CLAUDE_PROJECT_DIR": folder or "/x/" + project} if folder != "" else {}  # "": Claude Code didn't say, so the event's own folder counts
        return self.shell(line, json.dumps(e, ensure_ascii=False).encode(), **env, **({"HOME": home} if home else {}))

    def disconnect(self, how="disconnect"):
        f = str(self.helper) if KIND == "ps1" else self.helper.as_posix()
        return self.shell(f'powershell -NoProfile -ExecutionPolicy Bypass -File "{f}" {how}' if KIND == "ps1" else f'sh "{f}" {how}')

    def files(self):
        """What the helper has left behind."""
        return sorted(f.relative_to(self.helper.parent).as_posix() for f in self.helper.parent.rglob("*") if f.is_file())


def together(jobs, at_once=4):
    """Runs them side by side, and hands back what each returned."""
    with ThreadPoolExecutor(at_once) as pool:
        return [f.result() for f in [pool.submit(j) for j in jobs]]


def events(clock):
    return [json.loads(b) for _, p, b in clock.heard if p == "/api/v1/event"]


def last(clock):
    return events(clock)[-1]


def there_and_back():
    """Connecting, connecting again and undoing it, with settings of your own that must survive."""
    clock = sandbox.Served(lib, id="c00001")
    mine = '{\n\t"model": "opus",\n  "permissions": {"allow": ["Bash(git log:*)", "a, b ] } \\" x"]},\n  "hooks": {\n    "Stop": [{"matcher": "", "hooks": [{"type": "command", "command": "echo mine"}]}],\n    "Setup": []\n  },\n  "n": 1.50, "caf\u00e9": "\u65e5\u672c \\u00e9"\n}\n'
    pc = Computer("Laptop", mine)
    before = json.loads(mine)
    code, out = pc.connect(clock)
    check("connects", code == 0 and "Connected to DeskGlance" in out, out)
    time.sleep(0.2)
    check("the clock says who connected", any(k[0] == "test" for _, k in clock.screens), clock.screens)
    text = pc.settings.read_text(encoding="utf-8")
    after = json.loads(text)
    check("subscribes to nine events", sum(OURS in json.dumps(v) for v in after["hooks"].values()) == 9, after["hooks"].keys())
    check("other settings untouched, to the letter", '"n": 1.50' in text and '\t"model"' not in text.replace('  "model"', "") and "\\u00e9" in text
          and {k: v for k, v in after.items() if k != "hooks"} == {k: v for k, v in before.items() if k != "hooks"}, text[:600])
    check("your own hooks stay", after["hooks"]["Stop"][0] == before["hooks"]["Stop"][0] and len(after["hooks"]["Stop"]) == 2)
    check("a copy of the old settings is kept", (pc.helper.parent / "settings-before.json").read_text(encoding="utf-8") == mine)
    code, out = pc.connect(clock)
    check("connecting again is safe", code == 0 and json.loads(pc.settings.read_text(encoding="utf-8")) == after and len(json.loads(clock.saved()["computers"])) == 1, out)
    code, out = pc.disconnect()
    check("undo from the computer", code == 0 and "Disconnected" in out, out)
    check("puts Claude's settings back", json.loads(pc.settings.read_text(encoding="utf-8")) == before, pc.settings.read_text(encoding="utf-8"))
    check("forgets the clock, and the clock forgets it", not (pc.helper.parent / "clocks").exists() and clock.saved()["computers"] == "[]")


def news():
    """Every kind of event, with private text everywhere it could be."""
    clock = sandbox.Served(lib, id="c00004")
    pc = Computer("Sender")
    pc.connect(clock)
    private = {"tool_input": {"command": 'echo "SECRET-COMMAND" \\', "tool_name": "Fake", "x": [{"file_path": "C:\\SECRET-FILE\\"}]}}
    tool = lambda name, activity: ("PreToolUse", dict(tool_name=name, **private), dict(event="tool", activity=activity))
    cases = [("UserPromptSubmit", dict(prompt='SECRET-PROMPT "session_id":"x" \\" \u65e5\u672c\n{['), dict(event="prompt")),
             tool("Bash", "command"), tool("PowerShell", "command"), tool("Grep", "read"), tool("NotebookEdit", "edit"), tool("WebSearch", "web"), tool("Task", "helper"), tool("mcp__secret-parent__do", "other"),
             ("PreToolUse", dict(tool_name="AskUserQuestion", **private), dict(event="question")),
             ("PermissionRequest", dict(tool_name="ExitPlanMode", **private), dict(event="question")),
             ("PermissionRequest", dict(tool_name="Write", agent_id="ag1", **private), dict(event="approval", activity="edit", agent="ag1")),
             ("PostToolBatch", dict(tool_calls=[{"tool_name": "Read", "tool_response": "SECRET-FILE"}]), dict(event="batch_done")),
             ("SubagentStop", dict(agent_id="ag1", last_assistant_message="SECRET-REPLY"), dict(event="helper_done", agent="ag1")),
             ("Stop", dict(last_assistant_message="SECRET-REPLY", background_tasks=[{"id": "1", "x": {"y": [{}]}}, {"id": "2"}], session_crons=[{}]), dict(event="finished", tasks=2)),
             ("StopFailure", dict(error="rate_limit", error_details="SECRET-REPLY"), dict(event="error", error="rate_limit")),
             ("StopFailure", dict(error="SECRET-REPLY odd"), dict(event="error", error="unknown")),
             ("Interrupt", dict(source="user"), dict(event="stopped")),
             ("SessionEnd", dict(reason="other"), dict(event="ended"))]
    sent = len(clock.heard)

    def one(i, name, extra, want):  # each is a session of its own, to tell them apart
        code, out = pc.event(name, session_id=f"sess-{i}", **extra)
        got = [e for e in events(clock) if e.get("session") == f"sess-{i}"]
        rest = [{k: v for k, v in e.items() if k != "at"} for e in got]
        check(f"{name} arrives once, as {want}", rest == [{"session": f"sess-{i}", "turn": "turn-1", "project": "demo", **want}], got)
        check("on time, silent, successful", code == 0 and out == "" and got and abs(got[0]["at"] - TIMED.began * 1000) < 2500, (code, out, got and got[0]["at"] - TIMED.began * 1000))
    together([lambda i=i, c=c: one(i, *c) for i, c in enumerate(cases)])
    raw = b"".join(b for _, _, b in clock.heard[sent:]).decode()
    check("nothing private leaves the computer", len(clock.heard) - sent == len(cases) and not any(s in raw for s in SECRETS), raw[:300])

    n = len(clock.heard)
    together([lambda: pc.event("PreToolUse", tool_name="Read", agent_id="ag1"), lambda: pc.event("Notification")])
    check("a helper's small steps and other events aren't sent", len(clock.heard) == n)
    home = str(Path.home()) if KIND == "ps1" else "/x/me"
    names = {"odd project names": ('caf\u00e9 "x"', dict(project='secret-parent/caf\u00e9 "x"')), "a worktree goes by its project's name": ("app", dict(project="secret-parent/app/.claude/worktrees/funny-name")),
             "the home folder isn't given away": ("Home", dict(folder=home, home=None if KIND == "ps1" else home)), "without a project folder, the event's own counts": ("elsewhere", dict(folder=""))}
    def named(what, want, how):
        pc.event("Stop", session_id=want, **how)
        got = [e["project"] for e in events(clock) if e.get("session") == want]
        check(what, got == [want], got)
    together([lambda w=w, v=v: named(w, *v) for w, v in names.items()])
    pc.event("PostToolBatch", tool_calls=[{"tool_response": 'big "text" \\ \n' * 300_000}])
    check("a 5 MB event is handled within 6 s", last(clock)["event"] == "batch_done" and TIMED.took < 6, TIMED.took)


def two_clocks():
    """A second clock, which moves to a new address, then goes off."""
    clock, second = sandbox.Served(lib, id="c00005"), sandbox.Served(lib, id="c00002")
    pc = Computer("Desk")
    pc.connect(clock); pc.connect(second)
    n = len(clock.heard)
    pc.event("UserPromptSubmit")
    check("one event goes once to each clock", len(clock.heard) == n + 1 and last(second)["event"] == "prompt" and pc.settings.read_text(encoding="utf-8").count(OURS) == 9)

    file = pc.helper.parent / "clocks" / "c00002.txt"
    good = file.read_text()
    port = second.address.split(":")[1]
    file.write_text(good.replace(f"address={second.address}", "address=127.0.0.1:9").replace("host=deskglance-c00002.local", f"host=localhost:{port}"), newline="")
    n = len(second.heard)
    pc.event("Stop")
    check("found by name after its address changes", any(b'"finished"' in b for _, _, b in second.heard[n:]), second.heard[n:])
    check("and the new address is remembered", f"address=127.0.0.1:{port}" in file.read_text(), file.read_text())
    file.write_text(file.read_text().replace(f"address=127.0.0.1:{port}", f"address={clock.address}"), newline="")
    pc.event("UserPromptSubmit")
    check("another device at the old address isn't mistaken for it", last(second)["event"] == "prompt" and file.exists(), file.exists())

    # Off, then on the page
    second.stop()
    code, out = pc.event("Stop")
    check("a clock that is off: no fuss, and it gives up within 8 s", code == 0 and out == "" and TIMED.took < 8, TIMED.took)
    waited = clock.heard[-1][0] - last(clock)["at"] / 1000  # from when the helper is up, as a busy PC can take seconds to start a shell
    check("the other clock hears within 4 s, not after the search for the lost one", last(clock)["event"] == "finished" and waited < 4, waited)  # 1.5 s in practice. After the search it would be 4.5
    pc.event("PreToolUse", tool_name="Read")
    check("small steps skip a clock that is off", TIMED.took < 4, TIMED.took)  # trying it would take 4.5 s, and a busy PC needs up to 3 to start a shell
    me = json.loads(clock.saved()["computers"])[0]["id"]
    clock.request(clock.now(), "DELETE", "/api/v1/computers?id=" + me)
    pc.event("Stop"); n = len(clock.heard); pc.event("Stop")
    check("disconnected on the page: it stops sending", len(clock.heard) == n)


def awkward():
    clock = sandbox.Served(lib, id="c00003")
    c = json.loads(clock.request(clock.now(), "POST", "/api/v1/code")[1])
    check("the Windows line runs the file saved for the same code", c["windows"].endswith(f'deskglance-{c["code"]}.ps1"') and c["windows_file"] == f'/connect/{c["code"]}.ps1', c)

    def odd(n, name, text):  # a clock each, as a clock has only one line at a time
        pc = Computer(name, text)
        code, out = pc.connect(sandbox.Served(lib, id=f"c0001{n}"))
        s = json.loads(pc.settings.read_text(encoding="utf-8")) if pc.settings.exists() else {}
        check(f"settings file: {name}", code == 0 and len(s.get("hooks", {})) == 9, out)
    files = ("none", None), ("empty", ""), ("braces", "{}"), ("bom", "\ufeff{\r\n  \"a\": 1\r\n}\r\n"), ("nohooks", '{"a":[],"b":{}}'), ("emptyhooks", '{"hooks":{}}')
    together([lambda n=n, f=f: odd(n, *f) for n, f in enumerate(files)])
    bad = Computer("broken", '{"a": 1,, "hooks": {')
    n = len(json.loads(clock.saved().get("computers") or "[]"))
    code, out = bad.connect(clock)
    check("a broken settings file is left alone, and says so", code != 0 and "isn't valid" in out and bad.settings.read_text() == '{"a": 1,, "hooks": {', out)
    check("without using up a place on the clock", len(json.loads(clock.saved().get("computers") or "[]")) == n)
    pc = Computer("late")
    line = new_line(clock)
    Computer("first").connect(clock, line)
    code, out = pc.connect(clock, line)
    check("a used line explains itself", "expired or was already used" in out and not pc.settings.exists(), out)


def listed(clock):
    return len(json.loads(clock.saved().get("computers") or "[]"))


def away(pc, name="d00001"):
    """The screen is at neither its address nor its name. Returns what puts it back."""
    f = pc.helper.parent / "clocks" / f"{name}.txt"
    good = f.read_text()
    lines = dict(l.split("=", 1) for l in good.strip().split("\n"))
    f.write_text(good.replace(f"address={lines['address']}", "address=127.0.0.1:9").replace(f"host={lines['host']}", "host=localhost:9"), newline="")
    def back():
        for g in f.parent.glob(f"{name}.*"): g.unlink() if g.suffix == ".off" else g.write_text(good, newline="")
    return back


def settled(pc):
    """Taken out of Claude Code, with nothing left but the copy of the old settings."""
    return OURS not in pc.settings.read_text(encoding="utf-8") and pc.files() == ["settings-before.json"]


MINE = {"model": "opus", "hooks": {"Stop": [{"hooks": [{"type": "command", "command": "echo mine"}]}]}}


def unreachable():
    """Disconnecting while the screen is off or elsewhere. It hears of it by itself once it is back."""
    clock = sandbox.Served(lib, id="d00001")
    pc = Computer("Away", json.dumps(MINE))
    pc.connect(clock); check("connected", listed(clock) == 1)
    back = away(pc)
    code, out = pc.disconnect()
    check("it says the screen doesn't know yet", code == 0 and "Disconnecting." in out and "can't be reached" in out and "Disconnected." not in out, (code, out))
    n = len(clock.heard)
    code, out = pc.event("Stop")
    check("still away: silent, and it goes on waiting", code == 0 and out == "" and "clocks/d00001.disconnecting" in pc.files() and OURS in pc.settings.read_text(), (code, out, pc.files()))
    pc.event("Stop")
    check("it doesn't ask again within a minute", TIMED.took < 4, TIMED.took)
    back()
    pc.event("SessionEnd")
    check("nor while Claude Code is waiting for it", len(clock.heard) == n and listed(clock) == 1, clock.heard[n:])
    code, out = pc.event("PreToolUse", tool_name="Read")
    check("the next event delivers it", code == 0 and out == "" and listed(clock) == 0, (code, out))
    check("without a word about what Claude Code was doing", [(p, b) for _, p, b in clock.heard[n:]] == [("/api/v1/disconnect", b"{}")], clock.heard[n:])
    time.sleep(0.2)
    check("the screen says who disconnected", any(k[0] == "left" for _, k in clock.screens), clock.screens)
    check("then it takes itself out, and nothing else", settled(pc) and json.loads(pc.settings.read_text()) == MINE, (pc.files(), pc.settings.read_text()))


def lost():
    """The screen heard it, but its confirmation got lost. And a screen that couldn't save it."""
    def one(name, id, trouble, still):
        clock = sandbox.Served(lib, id=id)
        pc = Computer(name, json.dumps(MINE))
        pc.connect(clock)
        setattr(clock, trouble, True); time.sleep(0.1)
        code, out = pc.disconnect()
        check(f"{name}: not taken for confirmed", "Disconnecting." in out and f"clocks/{id}.disconnecting" in pc.files() and listed(clock) == still, (code, out, pc.files(), listed(clock)))
        setattr(clock, trouble, False); time.sleep(0.1)
        pc.event("Stop")
        check(f"{name}: asking again settles it", listed(clock) == 0 and settled(pc) and json.loads(pc.settings.read_text()) == MINE, (listed(clock), pc.files()))
    together([lambda: one("Lost answer", "d00006", "mute", 0), lambda: one("Full storage", "d00007", "full", 1)])


def crowd():
    """Several events at once, which is normal in Claude Code. Only one may change the settings."""
    clock = sandbox.Served(lib, id="d00008")
    pc = Computer("Crowd", json.dumps(MINE))
    pc.connect(clock)
    clock.request(clock.now(), "DELETE", "/api/v1/computers?id=" + json.loads(clock.saved()["computers"])[0]["id"])
    clock.slow = 1  # so that they are all waiting for an answer together, and all find out that it's over
    line = pc.command()
    pc.command = lambda: line  # they all started before the first one was done
    got = together([lambda: pc.event("PostToolBatch") for _ in range(5)], 5)
    gone = "No such file", "is not recognized", "is not \r\nrecognized", "does not exist"  # one that only starts once the script has removed itself
    check("at once: all silent", all(out == "" or any(g in out for g in gone) for _, out in got), got)
    pc.event("Stop") if pc.helper.exists() else None  # had they all met at the lock, the next one does it
    check("at once: settled, with your own settings whole", listed(clock) == 0 and settled(pc) and json.loads(pc.settings.read_text()) == MINE, (pc.files(), pc.settings.read_text()))


def giving_up():
    """A screen that never comes back, and someone who won't wait for it."""
    def old():
        pc = Computer("Old", json.dumps(MINE))
        clock = sandbox.Served(lib, id="d00009")
        pc.connect(clock); away(pc, "d00009"); pc.disconnect()
        f = pc.helper.parent / "clocks/d00009.disconnecting"
        tried = f.with_name(f.name + ".off")
        def tries(age, since):  # does it ask, this long after disconnecting and since it last asked? In minutes
            tried.write_text("")
            os.utime(f, (time.time() - age * 60,) * 2); os.utime(tried, (time.time() - since * 60,) * 2)
            pc.event("Stop")
            return time.time() - tried.stat().st_mtime < 60
        check("in the first 10 minutes it asks every minute", tries(5, 3))
        check("after that, not for an hour", not tries(20, 30))
        check("then again", tries(100, 62))
        check("after 6 days it still tries", tries(6 * 1440, 62) and f.exists())
        os.utime(f, (time.time() - 8 * 86400,) * 2)
        pc.event("Stop")
        check("after 7 days it gives up and takes itself out", json.loads(pc.settings.read_text()) == MINE and pc.files() == ["machine.txt", "settings-before.json"], pc.files())
        code, out = pc.connect(clock)
        check("connecting later replaces the old entry", code == 0 and listed(clock) == 1, (out, listed(clock)))
    def now():
        pc = Computer("Now", json.dumps(MINE))
        clock = sandbox.Served(lib, id="d00010")
        pc.connect(clock); away(pc, "d00010")
        code, out = pc.disconnect("remove")
        check("removing it at once says the screen doesn't know", code == 0 and "doesn't know" in out and json.loads(pc.settings.read_text()) == MINE and not pc.helper.exists(), (code, out, pc.files()))
    together([old, now])


def on_the_page():
    """Disconnected on the screen's page: the computer finds out with its next event, and tidies up."""
    clock = sandbox.Served(lib, id="d00011")
    pc = Computer("Page", json.dumps(MINE))
    pc.connect(clock)
    clock.request(clock.now(), "DELETE", "/api/v1/computers?id=" + json.loads(clock.saved()["computers"])[0]["id"])
    code, out = pc.event("Stop")
    check("removed on the page: the script takes itself out", code == 0 and out == "" and settled(pc) and json.loads(pc.settings.read_text()) == MINE, (out, pc.files()))


def again():
    clock = sandbox.Served(lib, id="d00003")
    pc = Computer("Again")
    pc.connect(clock); away(pc, "d00003"); pc.disconnect()
    code, out = pc.connect(clock)
    check("connecting again cancels it, and doesn't list it twice", code == 0 and listed(clock) == 1 and "clocks/d00003.disconnecting" not in pc.files(), (out, listed(clock), pc.files()))
    pc.event("Stop")
    check("and events arrive", last(clock)["event"] == "finished" and listed(clock) == 1)
    code, out = pc.disconnect()
    check("then disconnecting normally works", code == 0 and "Disconnected." in out and listed(clock) == 0 and settled(pc), (code, out, pc.files()))


def others():
    clock = sandbox.Served(lib, id="d00004")
    pc = Computer("Moved")
    pc.connect(clock)
    f = pc.helper.parent / "clocks/d00004.txt"
    f.write_text(f.read_text().replace(f"address={clock.address}", "address=127.0.0.1:9").replace("host=deskglance-d00004.local", f"host=localhost:{clock.address.split(':')[1]}"), newline="")
    code, out = pc.disconnect()
    check("a screen whose address changed is found by name", code == 0 and listed(clock) == 0, (code, out))
    pc = Computer("Removed")
    pc.connect(clock)
    clock.request(clock.now(), "DELETE", "/api/v1/computers?id=" + json.loads(clock.saved()["computers"])[0]["id"])
    code, out = pc.disconnect()
    check("already removed on its page: that's fine", code == 0 and not pc.helper.exists(), (code, out))
    second = sandbox.Served(lib, id="d00005")
    pc = Computer("Two")
    pc.connect(clock); pc.connect(second); away(pc, "d00005")
    code, out = pc.disconnect()
    check("one of two unreachable: the other still forgets", "Disconnecting." in out and listed(clock) == 0 and listed(second) == 1, (code, out))
    check("and only that one is left to do", [f.stem for f in (pc.helper.parent / "clocks").glob("*.*")] == ["d00005"] if (pc.helper.parent / "clocks").exists() else False)


def side_by_side():
    def one(story):
        try: story()
        except Exception as e: check(f"{story.__name__} ran to the end", False, repr(e))
    together([lambda s=s: one(s) for s in (there_and_back, news, two_clocks, awkward, unreachable, lost, crowd, giving_up, on_the_page, again, others)])


try:
    run(side_by_side)
finally:
    shutil.rmtree(root, ignore_errors=True)
