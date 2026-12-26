"""Compiles our C++ for this PC, for the tests. Nothing is compiled again while everything it is made from stays the same."""
import hashlib, os, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIB, BUILD, JSON = ROOT / "firmware/lib", ROOT / "tests/build", ROOT / "firmware/libraries/ArduinoJson"
WORKERS = max(2, (os.cpu_count() or 4) * 2 // 3)  # programs to run side by side, leaving some of the PC free


def program(name, sources, libraries, lib=LIB):
    """The finished program's path. `libraries` are the folders whose headers it needs, such as "ms_core"."""
    BUILD.mkdir(exist_ok=True)
    subprocess.run([sys.executable, str(ROOT / "firmware/tools/make_assets.py")], check=True)  # a fresh copy doesn't have them
    out, note = BUILD / f"{name}.exe", BUILD / f"{name}.key"
    command = [sys.executable, "-m", "ziglang", "c++", "-std=c++17", "-O1", "-fsanitize=undefined,bounds", "-fno-exceptions", "-DARDUINOJSON_USE_DOUBLE=0", "-DARDUINOJSON_ENABLE_STD_STRING=1",
               *(f"-I{lib / n / 'src'}" for n in libraries), "-isystem", str(JSON), *map(str, sources), "-o", str(out)]
    made = hashlib.sha256("\n".join(command).encode())
    for f in [*sources, *(h for n in libraries for h in sorted((lib / n / "src").rglob("*.h"))), *sorted(JSON.glob("*.h")), Path(__file__)]:
        made.update(f.read_bytes())
    if not (out.exists() and note.exists() and note.read_text() == made.hexdigest()):
        note.unlink(missing_ok=True)
        subprocess.run(command, check=True)
        note.write_text(made.hexdigest())
    return out


def proven(name):
    """Has exactly this program passed before? Its random pictures come from fixed seeds, so it would only do the same again."""
    key, passed = BUILD / f"{name}.key", BUILD / f"{name}.passed"
    return "DESKGLANCE_FRESH" not in os.environ and passed.exists() and passed.read_text() == key.read_text()


def prove(name):
    (BUILD / f"{name}.passed").write_text((BUILD / f"{name}.key").read_text())
