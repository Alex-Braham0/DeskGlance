"""Checks the Liquid Glass drawing code:  .venv/Scripts/python tests/test_glass.py
Thousands of frames of random sessions, with odd names and slow frames, watched for memory mistakes and leftovers on screen."""
import subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from check import check, run

ROOT = Path(__file__).resolve().parent.parent
LIB, OUT = ROOT / "firmware/lib", ROOT / "tests/build/glass_test.exe"


def drawing():
    OUT.parent.mkdir(exist_ok=True)
    subprocess.run([sys.executable, str(ROOT / "firmware/tools/make_assets.py")], check=True)  # a fresh copy doesn't have them
    sources = [ROOT / "tests/glass_test.cpp", *(LIB / "ms_glass/src").glob("*.cpp"), *(LIB / "ms_claude/src").glob("*.cpp"), LIB / "ms_core/src/text.cpp"]
    subprocess.run([sys.executable, "-m", "ziglang", "c++", "-std=c++17", "-O1", "-fsanitize=undefined,bounds", "-fno-exceptions", "-DARDUINOJSON_USE_DOUBLE=0", "-DARDUINOJSON_ENABLE_STD_STRING=1",
                    *(f"-I{LIB / n / 'src'}" for n in ("ms_core", "ms_claude", "ms_glass")), "-isystem", str(ROOT / "firmware/libraries/ArduinoJson"), *map(str, sources), "-o", str(OUT)], check=True)
    with ThreadPoolExecutor(4) as pool:
        results = pool.map(lambda seed: (seed, subprocess.run([str(OUT), str(seed)], capture_output=True, text=True, timeout=100)), range(1, 9))
        for seed, r in results:
            print(f"  {seed}:", r.stdout.strip())
            check(f"run {seed}: no memory mistakes, and nothing stale left on screen", r.returncode == 0, r.stdout[-300:] + r.stderr[-1500:])

run(drawing)
