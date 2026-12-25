"""Builds the Desktop's own drawing code into a web page:  .venv/Scripts/python tests/desktop_web.py
The website and the installer play it as a live preview. It goes in tests/build."""
import subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIB = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "firmware/lib"
OUT = ROOT / "tests/build/y2k-desktop.wasm"
OUT.parent.mkdir(exist_ok=True)
sources = [ROOT / "tests/desktop_web.cpp", *(LIB / "ms_desktop/src").glob("*.cpp"), *(LIB / "ms_claude/src").glob("*.cpp"), LIB / "ms_core/src/text.cpp"]
subprocess.run([sys.executable, str(ROOT / "firmware/tools/make_assets.py")], check=True)  # a fresh copy doesn't have them
subprocess.run([sys.executable, "-m", "ziglang", "c++", "-target", "wasm32-wasi", "-mexec-model=reactor", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Wno-parentheses",
                "-fno-exceptions", "-DARDUINOJSON_USE_DOUBLE=0", "-DARDUINOJSON_ENABLE_STD_STRING=1", *(f"-I{LIB / n / 'src'}" for n in ("ms_core", "ms_claude", "ms_desktop")),
                "-isystem", str(ROOT / "firmware/libraries/ArduinoJson"), *map(str, sources), "-s", "-o", str(OUT)], check=True)
print(OUT.stat().st_size, "bytes")
