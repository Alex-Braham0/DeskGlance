#include <algorithm>
#include <cstring>
#include "installer.h"

namespace {
struct Glyph { uint16_t at; uint8_t w, h; int8_t x, y; uint8_t advance; };
struct Face { const Glyph* glyphs; const uint8_t* data; int height; };
#include "font.h"

const Glyph& glyph(const Face& f, char c) { return f.glyphs[c < 32 || c > 126 ? '?' - 32 : c - 32]; }
int width(const Face& f, const std::string& s) { int w = 0; for (char c : s) w += glyph(f, c).advance; return w; }

uint16_t grey(int v) {  // 0 to 15, high byte first as the screen needs
  uint16_t c = uint16_t((v * 31 / 15) << 11 | (v * 63 / 15) << 5 | v * 31 / 15);
  return uint16_t(c >> 8 | c << 8);
}

// The part of one centred line that falls within the rows from `top`
void line(uint16_t* out, int top, const Face& f, int y, const std::string& s) {
  if (y >= top + panel::ROWS || y + f.height <= top) return;
  int x = (panel::WIDTH - width(f, s)) / 2;
  for (char c : s) {
    const Glyph& g = glyph(f, c);
    for (int r = std::max(0, top - y - g.y); r < g.h && y + g.y + r < top + panel::ROWS; r++)
      for (int i = 0; i < g.w; i++) {
        int n = r * g.w + i, v = f.data[g.at + n / 2] >> (n % 2 ? 0 : 4) & 15, px = x + g.x + i;
        if (v && px >= 0 && px < panel::WIDTH) out[(y + g.y + r - top) * panel::WIDTH + px] = grey(v);
      }
    x += g.advance;
  }
}
}  // namespace

// White words on black, in the middle. Its look is the owner's to choose later.
void screen::show(const std::string& title, const std::string& note, int percent) {
  static std::string shown;
  std::string all = title + "\n" + note + "\n" + std::to_string(percent);
  if (all == shown) return;
  bool first = shown.empty();
  shown = all;
#ifdef VIRTUAL
  printf("SCREEN %s\n%s\n%d\n.\n", title.c_str(), note.c_str(), percent);
  if (width(LARGE, title) > panel::WIDTH - 4) printf("TOO WIDE %s\n", title.c_str());
#endif
  int lines = note.empty() ? 0 : 1 + int(std::count(note.begin(), note.end(), '\n'));
  int start = (panel::WIDTH - LARGE.height - 10 - lines * (SMALL.height + 2) - (percent < 0 ? 0 : 24)) / 2;
  for (int top = 0; top < panel::WIDTH; top += panel::ROWS) {
    uint16_t* out = panel::buffer();
    memset(out, 0, panel::WIDTH * panel::ROWS * 2);
    int y = start;
    line(out, top, LARGE, y, title);
    y += LARGE.height + 10;
    for (size_t at = 0; at < note.size();) {
      size_t end = std::min(note.find('\n', at), note.size());
      std::string s = note.substr(at, end - at);
#ifdef VIRTUAL
      if (!top && width(SMALL, s) > panel::WIDTH - 4) printf("TOO WIDE %s\n", s.c_str());
#endif
      line(out, top, SMALL, y, s);
      y += SMALL.height + 2;
      at = end + 1;
    }
    if (percent >= 0) {
      for (int r = std::max(0, y + 12 - top); r < panel::ROWS && top + r < y + 20; r++)
        for (int x = 20; x < 220; x++) out[r * panel::WIDTH + x] = grey(x - 20 < percent * 2 ? 15 : 4);
    }
    panel::send(top, 0, panel::WIDTH);
  }
  if (first) panel::brightness(70);
}
