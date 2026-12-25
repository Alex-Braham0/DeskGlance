"""Runs every test, side by side:  .venv/Scripts/python tests/test.py [rules connect-ps1 connect-sh real]"""
import os, subprocess, sys, time
from pathlib import Path
import claude_code, clock

HERE = Path(__file__).resolve().parent
ALL = {"rules": ["test_rules.py"], "connect-ps1": ["test_connect.py", "ps1"], "connect-sh": ["test_connect.py", "sh"],
       **{f"real-{p}": ["test_real.py", p] for p in ("whole_story", "trouble", "two_at_once", "never_in_the_way")}}
if os.name != "nt":
    ALL.pop("connect-ps1")
wanted = {k: v for k, v in ALL.items() if len(sys.argv) < 2 or any(k.startswith(a) for a in sys.argv[1:])}
if not claude_code.find_program():
    print("Claude Code isn't installed here, so the real-session tests are skipped")
    wanted = {k: v for k, v in wanted.items() if not k.startswith("real")}
clock.build()
bad = False
waves = [[k for k in wanted if not k.startswith("real")], [k for k in wanted if k.startswith("real") and k != "real-never_in_the_way"],
         [k for k in wanted if k == "real-never_in_the_way"]]  # timing tests don't share the PC with the others
for wave in waves:
    started = {k: subprocess.Popen([sys.executable, *[str(HERE / ALL[k][0])], *ALL[k][1:]], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace") for k in wave}
    for k, p in started.items():
        try:
            out = p.communicate(timeout=150)[0]
        except subprocess.TimeoutExpired:
            p.kill(); out = p.communicate()[0] + "\nstopped: took too long"
        bad |= p.returncode != 0
        print(f"[{k}]\n{out.rstrip()}", flush=True)
print("Something failed" if bad else "Everything passed")
sys.exit(bad)
