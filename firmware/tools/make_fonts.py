"""Shared by make_glass_fonts.py: which letters every font has, and how their pixels are packed."""
from pathlib import Path

HERE = Path(__file__).parent

LATIN = [c for c in range(0x20, 0x7F)] + [c for c in range(0xA1, 0x180) if c != 0xAD]
EXTRA = [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC, 0x2192, 0x2713]


def pack(px):
    """Half a byte per pixel, except that clear (0) and solid (15) come as runs: the value, then the length less one."""
    out, i = [], 0
    while i < len(px):
        n = 1
        if px[i] in (0, 15):
            while n < 16 and i + n < len(px) and px[i + n] == px[i]:
                n += 1
            out += [px[i], n - 1]
        else:
            out.append(px[i])
        i += n
    out += [0] * (len(out) % 2)
    return bytes(out[i] << 4 | out[i + 1] for i in range(0, len(out), 2))
