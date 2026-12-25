"""Counts the work in each picture, on the simulated chip:  .venv/Scripts/python tests/speed.py [desktop]
QEMU runs one instruction per nanosecond of its own time here, so the counts are exact. How many instructions the real
chip manages is an estimate: it runs at 120 MHz, and takes 1.2 to 1.6 ticks for each on average, with its slow flash memory."""
import re, sys, time
import virtual

virtual.choose(sys.argv[1:])
v = virtual.Virtual("speed", "speed", more=["-icount", "shift=0,sleep=off"])
try:
    done = v.wait("SPEED done.*", 100)
    print(f"{'':24}{'instructions':>14}{'frames a second, estimated':>30}")
    for _, m in v.find(r"SPEED (.*): think (\d+) draw (\d+) most (\d+)"):
        a, b, most = (int(m[i]) * 1000 for i in (2, 3, 4))
        rate = lambda ticks: 120e6 / ((a + b) * ticks)
        print(f"{m[1]:24}{(a + b) / 1e6:12.2f} M{rate(1.6):16.0f} to {rate(1.2):.0f}     (thinking {a / 1e6:.2f} M, longest {most / 1e6:.2f} M)")
    print(done[1][0] if done else "\n".join(l for _, l in v.lines[-20:]))
finally:
    v.off()
