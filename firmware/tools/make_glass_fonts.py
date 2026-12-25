"""The lettering and icons for the Liquid Glass design: Inter with its corners rounded off.
   .venv/Scripts/python firmware/tools/make_glass_fonts.py"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from make_fonts import EXTRA, HERE, LATIN, pack

OUT = HERE.parent / "lib/ms_glass/src/glass_fonts.h"
Z = 8
ASCII = "".join(map(chr, range(0x20, 0x7F))) + "\u2026"
TITLES = "Needs you Finished Connected Stopped Usage limit Billing Sign in Try later Too long No model Error Wi-Fi setup Update undone 0123456789"
# name, size, weight, letters. Anything missing from a large face falls back to a smaller one
FACES = [("huge", 88, 600, "0123456789:"), ("big", 60, 600, "0123456789:hm "), ("hero", 68, 600, "Ready"), ("title", 40, 700, TITLES),
         ("name", 23, 600, ASCII), ("text", 20, 600, "".join(map(chr, LATIN + EXTRA))), ("small", 18, 500, ASCII)]
ICONS = [("icon_l", 25, 10), ("icon_m", 12, 5), ("icon_s", 10, 4.4), ("icon_xs", 8.5, 3.6)]


def shrink(img, x, y):
    """From the enlarged drawing to the final size, cropped. x and y: the drawing's corner from the pen, in pixels."""
    small = img.resize((img.width // Z, img.height // Z), Image.BOX)
    box = small.point(lambda v: 255 if v > 8 else 0).getbbox()
    if not box:
        return 0, 0, 0, 0, []
    return box[2] - box[0], box[3] - box[1], x + box[0], y + box[1], [(v + 8) // 17 for v in small.crop(box).tobytes()]


def letter(font, size, ch):
    pad, w, h = size // 3 + 1, size * 2, size * 2
    img = Image.new("L", (w * Z, h * Z))
    base = int(size * 1.4)
    ImageDraw.Draw(img).text((pad * Z, base * Z), ch, 255, font, anchor="ls")
    img = img.filter(ImageFilter.GaussianBlur(size * .042 * Z)).point(lambda v: max(0, min(255, round((v / 255 - .36) / .2 * 255))))
    return shrink(img, -pad, -base)


def icon(kind, r, line):
    s = int(r + line) + 2
    img = Image.new("L", (2 * s * Z, 2 * s * Z))
    d = ImageDraw.Draw(img)
    def dot(x, y, q): d.ellipse([(s + x - q) * Z, (s + y - q) * Z, (s + x + q) * Z, (s + y + q) * Z], fill=255)
    def stroke(*p):
        d.line([((s + x * r) * Z, (s + y * r) * Z) for x, y in p], fill=255, width=round(line * Z))
        for x, y in p: dot(x * r, y * r, line / 2)
    if kind == 0: [dot(n * r * .75, 0, r * .24) for n in (-1, 0, 1)]
    if kind == 1: stroke((0, -.8), (0, .15)); stroke((0, .8))
    if kind == 2: stroke((-.75, .05), (-.2, .6), (.8, -.6))
    if kind == 3: stroke((-.6, -.6), (.6, .6)); stroke((.6, -.6), (-.6, .6))
    if kind == 4: d.rounded_rectangle([(s - r * .55) * Z, (s - r * .55) * Z, (s + r * .55) * Z, (s + r * .55) * Z], radius=r * .2 * Z, fill=255)
    return shrink(img, -s, -s)


def halves(px):
    data = pack(px)
    out = [v for b in data for v in (b >> 4, b & 15)]
    return out[:-1] if sum(1 for _ in runs(out[:-1])) and count(out[:-1]) == len(px) else out


def runs(tokens):
    i = 0
    while i < len(tokens):
        solid = tokens[i] in (0, 15)
        if solid and i + 1 >= len(tokens): return
        yield tokens[i + 1] + 1 if solid else 1
        i += 2 if solid else 1


def count(tokens): return sum(runs(tokens))


def share(glyphs):
    """Finds letters whose lower rows are the same as another's: {letter: (row, other letter, its row)}"""
    found, hosts = {}, []
    for cp, (w, h, x, y, px), _ in glyphs:
        rows, best = [px[i:i + w] for i in range(0, w * h, w)] if w else [], (0, 0)
        for other, ow, oh, orows in hosts:
            if ow != w: continue
            n = 0
            while n < min(h, oh) and rows[h - 1 - n] == orows[oh - 1 - n]: n += 1
            best = max(best, (n, other))
        n, other = best
        if n and len(pack(px)) - len(pack(px[:w * (h - n)])) > 9:
            found[cp] = (h - n, other, next(oh for o, _, oh, _ in hosts if o == other) - n)
        else:
            hosts.append((cp, w, h, rows))
    return found


def write(name, glyphs, sharing=False):
    shared = share(glyphs) if sharing else {}
    cuts = {}
    for row, other, at in shared.values(): cuts.setdefault(other, set()).add(at)
    data, rows, where = bytearray(), [], {}
    for cp, (w, h, x, y, px), advance in glyphs:
        rows.append("{%d,%d,%d,%d,%d,%d,%d}" % (cp, len(data), w, h, x, y, advance))
        if cp in shared: px = px[:w * shared[cp][0]]
        half, last = [], 0
        for cut in sorted(cuts.get(cp, ())) + [h]:  # runs stop where another letter joins
            where[cp, last] = len(data) * 2 + len(half)
            half += halves(px[w * last:w * cut])
            last = cut
        half += [0] * (len(half) % 2)
        data += bytes(half[i] << 4 | half[i + 1] for i in range(0, len(half), 2))
    tails = ["{%d,%d,%d}" % (cp, where[other, at], row) for cp, (row, other, at) in sorted(shared.items())]
    assert len(data) * 2 < 65536
    for (cp, (w, h, _, _, px), _), row in zip(glyphs, rows):  # read it all back, as inkRows() does
        half = [v for b in data for v in (b >> 4, b & 15)] if cp == glyphs[0][0] else half
        at, got, left = int(row.split(",")[1]) * 2, [], 0
        for y in range(h):
            if cp in shared and y == shared[cp][0]: at, left = where[shared[cp][1:]], 0
            for _ in range(w):
                if not left:
                    value, left = half[at], 1
                    at += 1
                    if value in (0, 15): left, at = half[at] + 1, at + 1
                left -= 1
                got.append(value)
        assert got == px, chr(cp)
    print(f"{name}: {len(rows)} glyphs, {len(data) + 10 * len(rows) + 6 * len(tails)} bytes, {len(tails)} share")
    return [f"static const uint8_t {name}_data[] = {{", *(",".join(map(str, data[i:i + 32])) + "," for i in range(0, len(data), 32)), "};",
            *([f"static const Tail {name}_tails[] = {{", *(t + "," for t in tails), "};"] if tails else []),
            f"static const Glyph {name}_glyphs[] = {{", *(r + "," for r in rows), "};",
            f"static const Face {name} = {{{name}_glyphs, {name}_data, {len(rows)}, {name + '_tails' if tails else 'nullptr'}, {len(tails)}}};"]


lines = ["// Generated by tools/make_glass_fonts.py from Inter (SIL Open Font License). Do not edit."]
for name, size, weight, chars in FACES:
    font = ImageFont.truetype(str(HERE / "fonts/Inter.ttf"), size * Z)
    font.set_variation_by_axes([min(32, max(14, size)), weight])
    missing = bytes(font.getmask("\U000F0000"))
    glyphs = []
    for ch in sorted(set(chars)):
        if ord(ch) > 0x7F and bytes(font.getmask(ch)) == missing: continue
        advance = font.getlength(ch) / Z - (size * .03 if size > 40 else 0)
        glyphs.append((ord(ch), letter(font, size, ch), round(advance * 4)))
    lines += write(name, glyphs, name == "text")
for name, r, line in ICONS:
    lines += write(name, [(k, icon(k, r, line), 0) for k in range(5)])
OUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
