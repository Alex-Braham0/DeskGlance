"""Where the time goes in one kind of picture:  .venv/Scripts/python tests/profile.py 2 [desktop]     (scene 0 to 8, as in speed.py)
Follows every step the simulated chip takes inside the drawing code, for the first 300 MB of its log."""
import collections, re, subprocess, sys, time
from pathlib import Path
import virtual

scene = virtual.choose(sys.argv[1:])[0]
elf = virtual.BUILDS[virtual.DESIGN] / "firmware.elf"
look = {"glass": "glass::Glass::", "desktop": "desktop::Desktop::"}[virtual.DESIGN]
tools = Path.home() / ".platformio/packages/toolchain-riscv32-esp/bin"
run = lambda tool, *a: subprocess.run([str(next(tools.glob(f"*{tool}.exe"))), *a, str(elf)], capture_output=True, text=True).stdout
names = []
for l in run("nm", "-C", "-S").splitlines():
    if m := re.match(r"(\w+) (\w+) [tTwW] (.*)", l): names.append((int(m[1], 16), int(m[2], 16), m[3]))
glass = [n for n in names if look in n[2]]
low, high = min(a for a, _, _ in glass), max(a + s for a, s, _ in glass)
code = {}
for l in run("objdump", "-d", "--no-show-raw-insn", f"--start-address={low}", f"--stop-address={high}").splitlines():
    if m := re.match(r"\s*(\w+):\t(\S+)", l): code[int(m[1], 16)] = m[2]
order = sorted(code)
v = virtual.Virtual("profile" + scene, "speed" + scene, more=["-icount", "shift=0,sleep=off", "-d", "exec,nochain", "-dfilter", f"0x{low:x}..0x{high:x}", "-D", "log.txt"])
log = v.folder / "log.txt"
end = time.time() + 50
while time.time() < end and v.process.poll() is None and not v.find("SPEED done") and (not log.exists() or log.stat().st_size < 300e6): time.sleep(.2)
v.off()
starts, on = collections.Counter(), False
begin = next(f"{a:08x}".encode() for a, _, n in names if look + "draw(" in n)
with log.open("rb") as f:
    for l in f:
        on = on or begin in l  # not the start-up
        if on and (m := re.search(rb"\[\w+/(\w+)/", l)): starts[int(m[1], 16)] += 1
log.unlink()
JUMPS = ("b", "j", "ret", "ecall", "mret")
where, hot = collections.Counter(), collections.Counter()
index = {a: i for i, a in enumerate(order)}
for a, n in starts.items():
    i = index.get(a)
    while i is not None and i < len(order):  # to the end of the block
        hot[order[i]] += n
        if code[order[i]].startswith(JUMPS): break
        i += 1
for a, size, name in glass:
    where[name.split("(")[0].split("::")[-1]] += sum(hot[x] for x in range(a, a + size, 2))
total = sum(where.values())
calls = {name.split("(")[0].split("::")[-1]: hot[a] for a, _, name in glass}
frames = max(calls.get("draw", 30) / 30, 1)
print(f"{total / frames / 1e6:.2f} M a frame, over {frames:.0f} frames")
for name, n in where.most_common(11): print(f"{100 * n / total:5.1f}%  {name[:34]:34} {calls[name] / frames:8.0f} calls, {n / max(calls[name], 1):6.0f} each")
