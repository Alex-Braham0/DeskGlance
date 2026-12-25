"""The real Claude Code program, the real helper and the clock's code, together.
Claude's replies are scripted by fake_api, so it needs no account and costs nothing."""
import json, shutil, statistics, sys, tempfile, time, subprocess
from pathlib import Path
import claude_code, fake_api
import clock as sandbox
from check import check, run
PART = sys.argv[1] if len(sys.argv) > 1 else None  # or run just one part by name
sys.argv = [sys.argv[0], "ps1" if sys.platform == "win32" else "sh"]

lib = sandbox.load(sandbox.build())
api = fake_api.start().server_address[1]
root = Path(tempfile.mkdtemp(prefix="deskglance-real-"))


def connected(clock, name):  # a project folder and Claude settings of its own
    config, project = root / name / "claude", root / name / "my-project"
    config.mkdir(parents=True); project.mkdir()
    (project / "a.txt").write_text("hello")
    if clock:
        import os, urllib.request
        c = json.loads(clock.request(clock.now(), "POST", "/api/v1/code")[1])
        env = {**{k: v for k, v in os.environ.items() if not k.startswith("CLAUDE")}, "CLAUDE_CONFIG_DIR": str(config)}
        if sys.platform == "win32":
            f = root / name / "connect.ps1"
            f.write_bytes(urllib.request.urlopen(f"http://{clock.address}{c['windows_file']}").read())
            subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(f)], env=env, check=True, capture_output=True)
        else:
            subprocess.run(["sh", "-c", c["unix"]], env=env, check=True, capture_output=True)
    return config, project


def shows(clock, what, test, since, within=6):
    """Waits for the screen to match, and returns how long that took."""
    end = time.time() + within
    while time.time() < end:
        for at, key in clock.screens:
            if at >= since and test(key):
                check(what, True)
                return at - since
        time.sleep(0.02)
    check(what, False, [k for a, k in clock.screens if a >= since] or clock.screens[-1:])
    for at, path, body in clock.heard:
        if at >= since - 1: print(f"    {at - since:6.2f} s  {body.decode()[:260]}")
    return within


def whole_story():
    clock = sandbox.Served(lib, id="d00001")
    config, project = connected(clock, "one")
    asked = []

    def approve(name, args):
        asked.append(time.time())
        return False if "nope" in json.dumps(args) else 3.0

    s = claude_code.Session(api, config, project, approve)
    t = time.time()
    s.prompt('wait 1\ntool Read {"file_path":"a.txt"}\nwait 1\ntool Bash {"command":"mkdir -p z1 && sleep 2"}\nwait 1.5\nsay done')
    ended = time.time()
    shows(clock, "working, under the project's name", lambda k: k[:2] == ("working", "my-project"), t)
    late = shows(clock, "needs you, for a command", lambda k: k[0] == "needs_you" and k[2] == "Wants to run a command", asked[0])
    first = late
    check("a request shows within 2 s", late < 2, late)
    shows(clock, "the request clears when Claude moves on", lambda k: k[0] == "working", asked[0] + late)
    late = shows(clock, "finished", lambda k: k[0] == "finished", ended - 0.5)
    print(f"  request on screen after {first:.1f} s, finish after {late - 0.5:.1f} s", flush=True)
    check("a finish shows within 2 s", late < 2.5, late)  # counted from half a second before it

    t = time.time()
    s.prompt('tool AskUserQuestion {"questions":[{"question":"Which?","header":"Pick","multiSelect":false,"options":[{"label":"A","description":"a"},{"label":"B","description":"b"}]}]}\nwait 1.5\nsay ok')
    shows(clock, "a question", lambda k: k[0] == "needs_you" and k[2] == "Has a question for you", t)
    time.sleep(1.5)
    check("answered and finished", clock.screens[-1][1][0] == "finished", clock.screens[-3:])

    t = time.time()
    s.prompt('tool Agent {"description":"d","subagent_type":"general-purpose","run_in_background":true,"prompt":"SCRIPT:\\nwait 1\\ntool Bash {\\"command\\":\\"mkdir -p z3\\"}\\nsay sub"}\nsay x')
    shows(clock, "a background helper needs you after the finish", lambda k: k[0] == "needs_you", t, 9)
    time.sleep(5)
    check("and that clears too", clock.screens[-1][1][3] == 0, clock.screens[-4:])

    s.close(); time.sleep(0.5)
    check("closing Claude Code leaves an idle clock", clock.screens[-1][1][0] == "idle", clock.screens[-3:])
    sent = b"".join(b for _, p, b in clock.heard if p == "/api/v1/event").decode()
    check("only the agreed fields were sent", {k for _, p, b in clock.heard if p == "/api/v1/event" for k in json.loads(b)} <= {"event", "at", "session", "turn", "agent", "project", "activity", "error", "tasks"})
    check("no commands, files or paths", not any(x in sent for x in ("mkdir", "a.txt", "SCRIPT", "Temp", "Which")), sent[:300])


def trouble():
    clock = sandbox.Served(lib, id="d00004")
    config, project = connected(clock, "four")
    asked = []
    s = claude_code.Session(api, config, project, lambda name, args: (asked.append(1), 30)[1])
    t = time.time()
    s.prompt("fail 429 rate_limit_error")
    shows(clock, "the usage limit, in plain words", lambda k: k[0] == "error" and k[2] == "Usage limit reached", t)

    s.prompt('tool Bash {"command":"mkdir -p z4 && sleep 20"}\nsay x', wait=0)
    give_up = time.time() + 10
    while not asked and time.time() < give_up: time.sleep(0.05)
    check("asked before running a command", asked, s.log[-4:])
    time.sleep(1.5)
    s.interrupt(); t = time.time()
    shows(clock, "stopping it clears the request", lambda k: k[0] != "needs_you" and k[3] == 0, t)
    s.close()


def two_at_once():
    clock = sandbox.Served(lib, id="d00002")
    config, project = connected(clock, "two")
    second = root / "two" / "other"; second.mkdir()
    a, b = claude_code.Session(api, config, project), claude_code.Session(api, config, second)
    t = time.time()
    a.prompt("wait 14\nsay x", wait=0); b.prompt("wait 14\nsay x")  # long enough to outlast the "Connected" message
    shows(clock, "two sessions take turns", lambda k: k[1] == "my-project", t, 1); shows(clock, "both of them", lambda k: k[1] == "other", t, 1)
    a.close(); b.close()


def never_in_the_way():
    clock = sandbox.Served(lib, id="d00003")
    sessions = {"no hooks": connected(None, "none"), "hooks that do nothing": connected(None, "noop"), "clock on": connected(clock, "on"), "clock off": connected(clock, "off")}
    file = next((sessions["clock off"][0] / "deskglance" / "clocks").glob("*.txt"))
    file.write_text(file.read_text().replace(f"address={clock.address}", "address=10.255.255.1"), newline="")  # swallows everything, like a clock that is unplugged
    (sessions["hooks that do nothing"][0] / "settings.json").write_text(json.dumps({"hooks": {e: [{"hooks": [{"type": "command", "command": "exit 0", "async": True}]}]
        for e in ("UserPromptSubmit", "PreToolUse", "PostToolBatch", "Stop")}}))
    for what, pause, limit in (("five steps at a real pace", "wait 0.8\n", 0.5), ("five instant steps, which never happens", "", None)):
        times = {}
        for name, (config, project) in sessions.items():
            s = claude_code.Session(api, config, project)
            s.prompt("say warm up")
            took = []
            for _ in range(3):
                t = time.time()
                s.prompt((pause + 'tool Read {"file_path":"a.txt"}\n') * 5 + "say x")
                took.append(time.time() - t)
                time.sleep(0.6)
            times[name] = statistics.median(took)
            s.close()
        print(f"  {what}: " + ", ".join(f"{k} {v:.2f} s" for k, v in times.items()), flush=True)
        if limit:
            for name in ("clock on", "clock off"):
                check(f"Claude isn't held up ({name})", times[name] < times["no hooks"] + limit, times)
            check("the clock heard every finish", sum(b'"finished"' in b for _, _, b in clock.heard) == 4)


if __name__ == "__main__":
    try:
        parts = {f.__name__: f for f in (whole_story, trouble, two_at_once, never_in_the_way)}
        run(*([parts[PART]] if PART else parts.values()))
    finally:
        time.sleep(1)
        shutil.rmtree(root, ignore_errors=True)
