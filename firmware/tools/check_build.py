"""A PlatformIO build step: a finished firmware file that is too big, or doesn't say what it is, fails the build."""
import os
from pathlib import Path

Import("env")  # noqa: F821
MOST = 765728 if "trial" in env["PIOENV"] else 1500 * 1024  # noqa: F821  What the factory's update page is known to take, or our own slot of 1,536 KB
MARK_AT, MARK = 288, b"DESKGLANCE-APP\0"  # as in ms_core/src/about.h

# The design comes only from platformio.ini. Someone setting it another way would get a look they didn't ask for
if "DESIGN" in os.environ:
    raise SystemExit("Unset DESIGN. The design is part of each version's name: pio run -e claude, or -e claude_desktop")


def check(target, source, env):
    file = Path(str(target[0]))
    data = file.read_bytes()
    words = [w.split(b"\0")[0].decode("ascii", "replace") for w in (data[344:368], data[392:416], data[48:80])]
    wrong = f"{len(data):,} bytes is over the limit of {MOST:,}" if len(data) > MOST else "it doesn't say it is DeskGlance's" if data[MARK_AT:MARK_AT + len(MARK)] != MARK else None
    if wrong:
        file.unlink()  # or the next build would think it was fine
        print(f"This firmware can't be used: {wrong}")
        return 1
    print(f"{', '.join(words)}: {len(data):,} bytes, {MOST - len(data):,} to spare")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", check)  # noqa: F821
