"""Checks the Liquid Glass drawing code:  .venv/Scripts/python tests/test_glass.py
Thousands of frames of random sessions, with odd names and slow frames, watched for memory mistakes and leftovers on screen."""
import subprocess
from concurrent.futures import ThreadPoolExecutor
import check as counted
from check import check, run
from native import LIB, ROOT, WORKERS, program, prove, proven


def drawing():
    made = program("glass_test", [ROOT / "tests/glass_test.cpp", *(LIB / "ms_glass/src").glob("*.cpp"), *(LIB / "ms_claude/src").glob("*.cpp"), LIB / "ms_core/src/text.cpp"], ["ms_core", "ms_claude", "ms_glass"])
    if proven("glass_test"):
        return check("nothing it draws with has changed since all 8 runs passed (test.py --fresh runs them again)", True)
    with ThreadPoolExecutor(WORKERS) as pool:
        results = pool.map(lambda seed: (seed, subprocess.run([str(made), str(seed)], capture_output=True, text=True, timeout=100)), range(1, 9))
        for seed, r in results:
            print(f"  {seed}:", r.stdout.strip())
            check(f"run {seed}: no memory mistakes, and nothing stale left on screen", r.returncode == 0, r.stdout[-300:] + r.stderr[-1500:])
    if not counted.failed: prove("glass_test")


run(drawing)
