"""Shows what fills the firmware:  python firmware/tools/size_report.py firmware/device/.pio/build/claude/firmware.map [part]
With a part's name, lists what is inside it."""
import re, sys
from collections import Counter

text = open(sys.argv[1], encoding="utf-8", errors="replace").read()
text = text[text.index("Linker script and memory map"):]
inside = sys.argv[2] if len(sys.argv) > 2 else None
sizes, out = Counter(), None
for line in re.sub(r"\n +(0x[0-9a-f]+ +0x[0-9a-f]+)", r" \1", text).split("\n"):
    m = re.match(r"^(\.[\w.]+)", line)
    if m: out = m[1]
    m = re.match(r"^ +(\S+) +0x[0-9a-f]+ +0x([0-9a-f]+) (\S.*)$", line)
    if m and out in (".iram0.text", ".flash.text", ".flash.rodata", ".dram0.data", ".flash.appdesc") and m[1] != "*fill*":
        lib = re.search(r"([^/\\]+)\.a\(([^)]+)\)", m[3])
        name = lib[1] if lib else re.split(r"[/\\]", m[3])[-1]
        if not inside: sizes[name] += int(m[2], 16)
        elif name == inside: sizes[(lib[2] if lib else "") + " " + m[1][:90]] += int(m[2], 16)
for name, n in sizes.most_common(32):
    print(f"{n / 1024:8.1f} KB  {name}")
print(f"{sum(sizes.values()) / 1024:8.1f} KB  in all")
