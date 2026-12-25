"""Connects this PC to pretend clocks with the real helpers, each in a throwaway Claude settings folder.
    test_connect.py ps1    the Windows helper
    test_connect.py sh     the Mac and Linux helper, through Git's shell"""
import json, os, shutil, subprocess, sys, tempfile, time, urllib.request
from pathlib import Path
import clock as sandbox
from check import check, run

KIND = sys.argv[1]
lib = sandbox.load(sandbox.build())
BASH = r"C:\Program Files\Git\bin\bash.exe" if os.name == "nt" else "/bin/sh"
root = Path(tempfile.mkdtemp(prefix="deskglance-"))
SECRETS = ["SECRET-PROMPT", "SECRET-COMMAND", "SECRET-REPLY", "SECRET-FILE", "secret-parent"]
OURS = "/deskglance/deskglance."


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
        p = subprocess.run(args, input=stdin, capture_output=True, env={**self.env, **env}, timeout=30)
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

    def event(self, name, project="secret-parent/demo", **more):
        """Runs the hook just as Claude Code would: the command from the settings, with the event on stdin."""
        e = {"session_id": "sess-1", "transcript_path": "C:\\secret-parent\\x.jsonl", "cwd": "/x/secret-parent/elsewhere", "prompt_id": "turn-1", "hook_event_name": name, **more}
        line = self.command()
        line = line if KIND == "sh" else line.replace("powershell.exe", "powershell", 1)
        return self.shell(line, json.dumps(e, ensure_ascii=False).encode(), CLAUDE_PROJECT_DIR="/x/" + project)

    def disconnect(self):
        f = str(self.helper) if KIND == "ps1" else self.helper.as_posix()
        return self.shell(f'powershell -NoProfile -ExecutionPolicy Bypass -File "{f}" disconnect' if KIND == "ps1" else f'sh "{f}" disconnect')


def last(clock):
    return json.loads([b for _, p, b in clock.heard if p == "/api/v1/event"][-1])


def everything():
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

    # Every kind of event, with private text everywhere it could be
    private = {"tool_input": {"command": 'echo "SECRET-COMMAND" \\', "tool_name": "Fake", "x": [{"file_path": "C:\\SECRET-FILE\\"}]}}
    cases = [("UserPromptSubmit", dict(prompt='SECRET-PROMPT "session_id":"x" \\" \u65e5\u672c\n{['), dict(event="prompt")),
             ("PreToolUse", dict(tool_name="Bash", **private), dict(event="tool", activity="command")),
             ("PreToolUse", dict(tool_name="mcp__secret-parent__do", **private), dict(event="tool", activity="other")),
             ("PreToolUse", dict(tool_name="AskUserQuestion", **private), dict(event="question")),
             ("PermissionRequest", dict(tool_name="Write", agent_id="ag1", **private), dict(event="approval", activity="edit", agent="ag1")),
             ("PostToolBatch", dict(tool_calls=[{"tool_name": "Read", "tool_response": "SECRET-FILE"}]), dict(event="batch_done")),
             ("SubagentStop", dict(agent_id="ag1", last_assistant_message="SECRET-REPLY"), dict(event="helper_done", agent="ag1")),
             ("Stop", dict(last_assistant_message="SECRET-REPLY", background_tasks=[{"id": "1", "x": {"y": [{}]}}, {"id": "2"}], session_crons=[{}]), dict(event="finished", tasks=2)),
             ("StopFailure", dict(error="rate_limit", error_details="SECRET-REPLY"), dict(event="error", error="rate_limit")),
             ("StopFailure", dict(error="SECRET-REPLY odd"), dict(event="error", error="unknown")),
             ("Interrupt", dict(source="user"), dict(event="stopped")),
             ("SessionEnd", dict(reason="other"), dict(event="ended"))]
    sent = len(clock.heard)
    for name, extra, want in cases:
        now = time.time() * 1000
        code, out = pc.event(name, **extra)
        got = last(clock)
        rest = {k: v for k, v in got.items() if k != "at"}
        check(f"{name} arrives as {want}", rest == {"session": "sess-1", "turn": "turn-1", "project": "demo", **want}, got)
        check("on time, silent, successful", code == 0 and out == "" and abs(got["at"] - now) < 2500, (code, out, got["at"] - now))
    raw = b"".join(b for _, _, b in clock.heard[sent:]).decode()
    check("nothing private leaves the computer", len(clock.heard) - sent == len(cases) and not any(s in raw for s in SECRETS), raw[:300])
    n = len(clock.heard)
    pc.event("PreToolUse", tool_name="Read", agent_id="ag1"); pc.event("Notification")
    check("a helper's small steps and other events aren't sent", len(clock.heard) == n)
    pc.event("Stop", project='secret-parent/caf\u00e9 "x"'); check("odd project names", last(clock)["project"] == 'caf\u00e9 "x"', last(clock))
    pc.event("Stop", project="secret-parent/app/.claude/worktrees/funny-name"); check("a worktree goes by its project's name", last(clock)["project"] == "app", last(clock))
    started = time.time()
    pc.event("PostToolBatch", tool_calls=[{"tool_response": 'big "text" \\ \n' * 300_000}])
    check("a 5 MB event is handled within 6 s", last(clock)["event"] == "batch_done" and time.time() - started < 6, time.time() - started)

    # Again, and a second clock
    code, out = pc.connect(clock)
    check("connecting again is safe", code == 0 and json.loads(pc.settings.read_text(encoding="utf-8")) == after and len(json.loads(clock.saved()["computers"])) == 1, out)
    second = sandbox.Served(lib, id="c00002")
    pc.connect(second)
    n = len(clock.heard)
    pc.event("UserPromptSubmit")
    check("one event goes once to each clock", len(clock.heard) == n + 1 and last(second)["event"] == "prompt" and pc.settings.read_text(encoding="utf-8").count(OURS) == 9)

    # One clock moves to a new address
    file = pc.helper.parent / "clocks" / "c00002.txt"
    good = file.read_text()
    port = second.address.split(":")[1]
    file.write_text(good.replace(f"address={second.address}", "address=127.0.0.1:9").replace("host=deskglance-c00002.local", f"host=localhost:{port}"), newline="")
    started, n = time.time(), len(second.heard)
    pc.event("Stop")
    check("found by name after its address changes", any(b'"finished"' in b for _, _, b in second.heard[n:]), second.heard[n:])
    check("and the new address is remembered", f"address=127.0.0.1:{port}" in file.read_text(), file.read_text())
    wrong = clock.address
    file.write_text(file.read_text().replace(f"address=127.0.0.1:{port}", f"address={wrong}"), newline="")
    pc.event("UserPromptSubmit")
    check("another device at the old address isn't mistaken for it", last(second)["event"] == "prompt" and file.exists(), file.exists())

    # Off, then on the page
    second.stop()
    started = time.time(); code, out = pc.event("Stop"); took = time.time() - started
    check("a clock that is off: no fuss, and it gives up within 8 s", code == 0 and out == "" and took < 8, took)
    check("the other clock still hears within 2 s", clock.heard[-1][0] - started < 2, clock.heard[-1][0] - started)
    started = time.time(); pc.event("PreToolUse", tool_name="Read"); took = time.time() - started
    check("small steps skip a clock that is off", took < 2, took)
    me = json.loads(clock.saved()["computers"])[0]["id"]
    clock.request(clock.now(), "DELETE", "/api/v1/computers?id=" + me)
    pc.event("Stop"); n = len(clock.heard); pc.event("Stop")
    check("disconnected on the page: it stops sending", len(clock.heard) == n)

    # Undo
    pc.connect(clock)
    code, out = pc.disconnect()
    check("undo from the computer", code == 0 and "Disconnected" in out, out)
    check("puts Claude's settings back", json.loads(pc.settings.read_text(encoding="utf-8")) == before, pc.settings.read_text(encoding="utf-8"))
    check("forgets the clock, and the clock forgets it", not (pc.helper.parent / "clocks").exists() and clock.saved()["computers"] == "[]")


def awkward():
    clock = sandbox.Served(lib, id="c00003")
    c = json.loads(clock.request(clock.now(), "POST", "/api/v1/code")[1])
    check("the Windows line runs the file saved for the same code", c["windows"].endswith(f'deskglance-{c["code"]}.ps1"') and c["windows_file"] == f'/connect/{c["code"]}.ps1', c)
    for name, text in (("none", None), ("empty", ""), ("braces", "{}"), ("bom", "\ufeff{\r\n  \"a\": 1\r\n}\r\n"), ("nohooks", '{"a":[],"b":{}}'), ("emptyhooks", '{"hooks":{}}')):
        pc = Computer(name, text)
        code, out = pc.connect(clock)
        s = json.loads(pc.settings.read_text(encoding="utf-8")) if pc.settings.exists() else {}
        check(f"settings file: {name}", code == 0 and len(s.get("hooks", {})) == 9, out)
    bad = Computer("broken", '{"a": 1,, "hooks": {')
    n = len(json.loads(clock.saved()["computers"]))
    code, out = bad.connect(clock)
    check("a broken settings file is left alone, and says so", code != 0 and "isn't valid" in out and bad.settings.read_text() == '{"a": 1,, "hooks": {', out)
    check("without using up a place on the clock", len(json.loads(clock.saved()["computers"])) == n)
    pc = Computer("late")
    line = new_line(clock)
    Computer("first").connect(clock, line)
    code, out = pc.connect(clock, line)
    check("a used line explains itself", "expired or was already used" in out and not pc.settings.exists(), out)


try:
    run(everything, awkward)
finally:
    shutil.rmtree(root, ignore_errors=True)
