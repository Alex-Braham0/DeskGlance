"""Runs the real Claude Code program against fake_api, in its own settings folder.
It answers approval requests the way the desktop app does, over stdin and stdout."""
import glob, json, os, subprocess, threading, time
from pathlib import Path


def find_program():
    if os.environ.get("CLAUDE_EXE"):
        return os.environ["CLAUDE_EXE"]
    home = Path.home()
    found = glob.glob(str(home / "AppData/Local/Claude-Data/*/claude-code/*/*/claude.exe")) + glob.glob(str(home / ".local/bin/claude*"))
    return max(found, key=os.path.getmtime) if found else None


class Session:
    """One Claude Code session. `approve(name, input)` returns True, False, or a number of seconds to wait before saying yes."""

    def __init__(self, api_port, config_dir, project, approve=lambda name, args: True, settings=None):
        env = {k: v for k, v in os.environ.items() if not k.startswith(("CLAUDE", "ANTHROPIC"))}  # nothing of the user's own
        env.update(ANTHROPIC_BASE_URL=f"http://127.0.0.1:{api_port}", ANTHROPIC_API_KEY="fake-key-for-the-sandbox",
                   CLAUDE_CONFIG_DIR=str(config_dir), CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC="1", CLAUDE_CODE_MAX_RETRIES="0")
        args = [find_program(), "-p", "--input-format", "stream-json", "--output-format", "stream-json", "--verbose",
                "--permission-prompt-tool", "stdio", "--model", "haiku"]
        if settings:
            args += ["--settings", str(settings)]
        self.approve, self.results, self.log = approve, 0, []
        self.p = subprocess.Popen(args, cwd=project, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, encoding="utf-8")
        threading.Thread(target=self.read, daemon=True).start()

    def write(self, message):
        self.p.stdin.write(json.dumps(message) + "\n")
        self.p.stdin.flush()

    def read(self):
        for line in self.p.stdout:
            self.log.append(line.rstrip()[:600])
            try:
                m = json.loads(line)
            except ValueError:
                continue
            if m.get("type") == "result":
                self.results += 1
            if m.get("type") == "control_request" and m["request"].get("subtype") == "can_use_tool":
                threading.Thread(target=self.answer, args=(m,), daemon=True).start()

    def answer(self, m):
        r = m["request"]
        verdict = self.approve(r["tool_name"], r["input"])
        if verdict is not True and verdict is not False:
            time.sleep(verdict)
        reply = {"behavior": "deny", "message": "No"} if verdict is False else {"behavior": "allow", "updatedInput": r["input"]}
        self.write({"type": "control_response", "response": {"subtype": "success", "request_id": m["request_id"], "response": reply}})

    def prompt(self, script, wait=60):
        """Sends a script (see fake_api) and waits for the turn to end. wait=0 returns at once."""
        before = self.results
        self.write({"type": "user", "message": {"role": "user", "content": "SCRIPT:\n" + script}})
        end = time.time() + wait
        while wait and self.results == before:
            if time.time() > end or self.p.poll() is not None:
                raise RuntimeError("Claude Code did not finish:\n" + "\n".join(self.log[-8:]))
            time.sleep(0.02)

    def interrupt(self):
        self.write({"type": "control_request", "request_id": "stop1", "request": {"subtype": "interrupt"}})

    def close(self):
        self.p.stdin.close()
        try:
            self.p.wait(15)
        except subprocess.TimeoutExpired:
            self.p.kill()
