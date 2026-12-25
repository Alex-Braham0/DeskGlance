"""Builds the installer and checks what can be checked without a screen:  .venv/Scripts/python firmware/installer/make.py [environment...]
The files for people go in firmware/installer/build. Nothing is ever published or sent anywhere."""
import re, shutil, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LIMIT = 765728  # the largest file the factory's update page is known to have taken
NAMES = {"installer": "SDC2-deskglance-installer-1.bin", "rehearsal": "SDC2-deskglance-rehearsal-1.bin"}
OBJDUMP = Path.home() / ".platformio/packages/toolchain-riscv32-esp/bin/riscv32-esp-elf-objdump.exe"
PIO = HERE.parent.parent / ".venv/Scripts/pio.exe"

bad = False
(HERE / "build").mkdir(exist_ok=True)
for env in sys.argv[1:] or ["installer", "rehearsal", "virtual", "virtual_rehearsal"]:
    done = subprocess.run([str(PIO), "run", "-e", env], cwd=HERE, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if done.returncode:
        print(done.stdout[-3000:], done.stderr[-6000:])
        sys.exit(f"{env} doesn't build")
    for w in sorted(set(re.findall(r"^src.*warning:.*$", done.stdout + done.stderr, re.M))): print(" ", w)
    built = HERE / ".pio/build" / env
    if (built / "firmware.bin").read_bytes()[288:303] != b"DESKGLANCE-APP\0":  # firmware/lib/ms_core/src/about.h
        sys.exit(f"{env} has no DeskGlance mark in it, so our normal firmware would refuse it")
    size = (built / "firmware.bin").stat().st_size
    if env not in NAMES:
        print(f"{env}: {size:,} bytes")
        continue
    code = subprocess.run([str(OBJDUMP), "-d", str(built / "firmware.elf")], capture_output=True, text=True).stdout
    count = len(re.findall(r"^\s*[0-9a-f]+:\s", code, re.M))
    atomic = re.findall(r"\t((?:lr|sc|amo\w+)\.[wd]\S*)", code)
    ok = size <= LIMIT and count > 50000 and not atomic
    bad |= not ok
    print(f"{env}: {size:,} bytes, {LIMIT - size:,} to spare; {len(atomic)} atomic instructions among {count:,}: {'good' if ok else 'NOT GOOD'}")
    shutil.copy(built / "firmware.bin", HERE / "build" / NAMES[env])
address = re.search(r'^set\(LIST_ADDRESS "(.*?)"', (HERE / "CMakeLists.txt").read_text(), re.M)[1]
if not address.startswith("https://"):
    print(f"NOT FOR PUBLISHING: the list's address is still {address}")
sys.exit(bad)
