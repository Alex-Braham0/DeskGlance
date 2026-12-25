"""The Wi-Fi decisions, with a pretend router and phone:  .venv/Scripts/python tests/test_joining.py"""
import subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CORE, OUT = ROOT / "firmware/lib/ms_core/src", ROOT / "tests/build/joining_test.exe"
OUT.parent.mkdir(exist_ok=True)
subprocess.run([sys.executable, "-m", "ziglang", "c++", "-std=c++17", "-O1", "-fsanitize=undefined,bounds", "-fno-exceptions", f"-I{CORE}",
                str(ROOT / "tests/joining_test.cpp"), str(CORE / "joining.cpp"), "-o", str(OUT)], check=True)
sys.exit(subprocess.run([str(OUT)], timeout=100).returncode)
