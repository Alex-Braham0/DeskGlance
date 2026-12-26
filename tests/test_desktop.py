"""Checks the Desktop drawing code:  .venv/Scripts/python tests/test_desktop.py
First against the approved mock-up, moment by moment (needs Node). Then thousands of pictures of random sessions, with odd
names and slow frames, watched for memory mistakes and leftovers on screen. Saves both looks side by side in build/desktop.png."""
import subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image, ImageChops
import check as counted
from check import check, run
from native import BUILD, ROOT, WORKERS, program, prove, proven

LIB = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "firmware/lib"
MOMENTS = ["Ready@2", "Stopped@2", "Editing@2.4", "Reading@2.3", "Command@4", "Web@3", "Thinking@1.4", "Helper@2.3", "Tool@2", "Two@2", "Three@2", "Six@2", "Needs you@1.1", "Needs you@1.4", "Needs you@1.55",
           "Needs you@4.3", "Finished@1.3", "Finished@1.8", "Finished@4", "Finished@11.1", "Finished@12", "Error@1.5", "Error@1.8", "Error@2.1", "Error@6", "Error@12", "Needs you@1.45@Gentle"]
SLIP = [(0, 2), (0, 1.95), (-.05, 2), (-.05, 1.95), (.05, 2), (.05, 1.95)]  # up to a picture early or late


def build():
    return program("desktop_test", [ROOT / "tests/desktop_test.cpp", *(f for n in ("ms_desktop", "ms_claude") for f in (LIB / n / "src").glob("*.cpp")), LIB / "ms_core/src/text.cpp"],
                   ["ms_core", "ms_claude", "ms_desktop"], LIB)


def picture(data):
    return Image.frombytes("RGB", (240, 240), data, "raw", "BGR;16")


def apart(p, q):  # the share of dots that are clearly different
    r, g, b = ImageChops.difference(p, q).split()
    return sum(ImageChops.add(ImageChops.add(r, g), b).histogram()[90:]) / 576


def same():
    ways, first = [], []
    for name in MOMENTS:
        label, at, style = (name.split("@") + ["On"])[:3]
        first.append(len(ways))
        ways += [f"{label}@{float(at) + slip:.2f}@{style}@0@{early}" for slip, early in SLIP]
    first.append(len(ways))
    subprocess.run(["node", str(ROOT / "firmware/tools/make_desktop_art.js"), "frames", str(BUILD / "mock.bin"), *ways], check=True)
    subprocess.run([str(OUT), "same", str(BUILD / "screen.bin"), *MOMENTS], check=True)
    mock, screen = (BUILD / "mock.bin").read_bytes(), (BUILD / "screen.bin").read_bytes()
    sheet = Image.new("RGB", (9 * 244, 6 * 244 + 20), (60, 60, 60))
    for i, name in enumerate(MOMENTS):
        q = picture(screen[i * 115200:][:115200])
        far, p = min(((apart(picture(mock[k * 115200:][:115200]), q), k) for k in range(first[i], first[i + 1])), key=lambda v: v[0])
        p = picture(mock[p * 115200:][:115200])
        sheet.paste(p, (i % 9 * 244 + 2, i // 9 * 498 + 2))
        sheet.paste(q, (i % 9 * 244 + 2, i // 9 * 498 + 246))
        print(f"  {name}: {far:.1f}%")
        check(f"{name}: like the mock-up ({far:.1f}% of dots differ)", far < 4)
    sheet.save(BUILD / "desktop.png")


def random():
    if proven("desktop_test"):
        return check("nothing it draws with has changed since all 8 random runs passed (test.py --fresh runs them again)", True)
    with ThreadPoolExecutor(WORKERS) as pool:
        for seed, r in pool.map(lambda seed: (seed, subprocess.run([str(OUT), str(seed)], capture_output=True, text=True, timeout=100)), range(1, 9)):
            check(f"run {seed}: no memory mistakes, and nothing left behind", r.returncode == 0, r.stdout[-300:] + r.stderr[-1500:])
    if not counted.failed: prove("desktop_test")


OUT = build()
run(same, random)
