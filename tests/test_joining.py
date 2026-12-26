"""The Wi-Fi decisions, with a pretend router and phone:  .venv/Scripts/python tests/test_joining.py"""
import subprocess, sys
from native import LIB, ROOT, program

made = program("joining_test", [ROOT / "tests/joining_test.cpp", LIB / "ms_core/src/joining.cpp"], ["ms_core"])
sys.exit(subprocess.run([str(made)], timeout=100).returncode)
