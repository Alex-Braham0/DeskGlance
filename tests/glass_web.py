"""Builds the screen's own drawing code into a web page:  .venv/Scripts/python tests/glass_web.py
The website and the installer play it as a live preview. It goes in tests/build."""
import subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIB = ROOT / "firmware/lib"
OUT = ROOT / "tests/build/liquid-glass.wasm"
OUT.parent.mkdir(exist_ok=True)
sources = [ROOT / "tests/glass_web.cpp", *(LIB / "ms_glass/src").glob("*.cpp"), *(LIB / "ms_claude/src").glob("*.cpp"), LIB / "ms_core/src/text.cpp"]
subprocess.run([sys.executable, str(ROOT / "firmware/tools/make_assets.py")], check=True)  # a fresh copy doesn't have them
subprocess.run([sys.executable, "-m", "ziglang", "c++", "-target", "wasm32-wasi", "-mexec-model=reactor", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Wno-parentheses",
                "-fno-exceptions", "-DARDUINOJSON_USE_DOUBLE=0", "-DARDUINOJSON_ENABLE_STD_STRING=1", *(f"-I{LIB / n / 'src'}" for n in ("ms_core", "ms_claude", "ms_glass")),
                "-isystem", str(ROOT / "firmware/libraries/ArduinoJson"), *map(str, sources), "-s", "-o", str(OUT)], check=True)
print(OUT.stat().st_size, "bytes")
