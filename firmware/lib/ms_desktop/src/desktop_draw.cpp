// Draws the Desktop's steps, a few rows at a time. Whole numbers only: the chip has no floating point.
#include <algorithm>
#include <cstring>
#include "desktop.h"

namespace ms {
namespace desktop {

static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
static inline uint16_t pack(int r, int g, int b) { return uint16_t((r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3); }
static inline uint16_t turned(uint16_t v) { return uint16_t(v << 8 | v >> 8); }

static inline void paint(uint16_t* p, int n, uint16_t color) {
  if (n > 0 && uintptr_t(p) & 2) { *p++ = color; n--; }
  uint32_t both = color * 0x10001u;
  auto* q = reinterpret_cast<uint32_t*>(p);
  for (; n >= 8; n -= 8, q += 4) { q[0] = both; q[1] = both; q[2] = both; q[3] = both; }
  p = reinterpret_cast<uint16_t*>(q);
  while (n-- > 0) *p++ = color;
}

void Desktop::fill(const Clip& c, int x, int y, int w, int h, uint16_t color) const {
  int x0 = std::max(x, c.x0), x1 = std::min(x + w, c.x1), y0 = std::max(y, c.y0), y1 = std::min(y + h, c.y1), across = c.x1 - c.x0;
  if (x0 >= x1) return;
  for (uint16_t* p = c.out + (y0 - c.y0) * across + x0 - c.x0; y0 < y1; y0++, p += across) paint(p, x1 - x0, color);
}

void Desktop::drawSky(const Clip& c, int shift) const {
  static const uint8_t LOW[3] = {0x5d, 0x8f, 0xdc}, HIGH[3] = {0xa8, 0xc8, 0xf0};
  int across = c.x1 - c.x0;
  for (int y = c.y0; y < c.y1 && y < 212;) {
    int row = y >> 1, band = y / 24, v[3];
    for (int i = 0; i < 3; i++) v[i] = (LOW[i] * (9 - band) * 2 + HIGH[i] * band * 2 + 9) / 18;
    uint16_t blue = pack(v[0], v[1], v[2]);
    if (swap_) blue = turned(blue);
    const uint8_t *clouds = CLOUD + row * 60, *bayer = BAYER + (row & 3) * 4;
    uint16_t* p = c.out + (y - c.y0) * across;
    int cell = (c.x0 >> 1) + shift;
    while (cell >= 120) cell -= 120;
    for (int x = c.x0; x < c.x1;) {
      int level = clouds[cell >> 1] >> (cell & 1) * 4 & 15;
      uint16_t color = level > bayer[cell & 3] || level == 15 ? 0xffff : blue;
      *p++ = color;
      if (!(x & 1) && x + 1 < c.x1) { *p++ = color; x++; }
      x++;
      if (++cell == 120) cell = 0;
    }
    bool pair = !(y & 1) && y + 1 < c.y1;  // each cell is two pixels tall
    if (pair) memcpy(p, p - across, size_t(across) * 2);
    y += pair ? 2 : 1;
  }
}

void Desktop::bevel(const Clip& c, const Step& s) const {
  int x = s.x, y = s.y, w = s.w, h = s.h;
  auto k = [&](uint32_t v) { return color(v); };
  if (s.kind == Sunken) {
    fill(c, x + 2, y + 2, w - 3, h - 3, s.color);
    fill(c, x, y, w, 1, k(0x80808a)); fill(c, x, y, 1, h, k(0x80808a));
    fill(c, x + 1, y + 1, w - 2, 1, k(0x202028)); fill(c, x + 1, y + 1, 1, h - 2, k(0x202028));
    fill(c, x, y + h - 1, w, 1, 0xffff); fill(c, x + w - 1, y, 1, h, 0xffff);
    return;
  }
  fill(c, x + 2, y + 2, w - 4, h - 4, k(0xc3c3c8));
  fill(c, x, y, w, 1, k(0xe6e6ea)); fill(c, x, y, 1, h, k(0xe6e6ea));
  fill(c, x + 1, y + 1, w - 2, 1, 0xffff); fill(c, x + 1, y + 1, 1, h - 2, 0xffff);
  fill(c, x, y + h - 1, w, 1, k(0x101018)); fill(c, x + w - 1, y, 1, h, k(0x101018));
  fill(c, x + 1, y + h - 2, w - 2, 1, k(0x80808a)); fill(c, x + w - 2, y + 1, 1, h - 2, k(0x80808a));
}

void Desktop::drawWindow(const Clip& c, const Step& s, const char* title) const {
  static const uint8_t BARS[5][6] = {{0x5c, 0x5c, 0x66, 0xa8, 0xa8, 0xb2}, {0x0a, 0x1a, 0x8c, 0x2c, 0x8b, 0xe6}, {0xb8, 0x5a, 0x00, 0xff, 0xc0, 0x2a}, {0x0b, 0x6b, 0x2c, 0x46, 0xcf, 0x5a}, {0x8c, 0x0a, 0x14, 0xf0, 0x58, 0x4a}};
  bevel(c, s);
  int x = s.x + 3, w = s.w - 6, y0 = std::max(c.y0, s.y + 3), y1 = std::min(c.y1, s.y + 24), x0 = std::max(c.x0, x), x1 = std::min(c.x1, x + w), across = c.x1 - c.x0;
  if (y0 >= y1) return;
  if (x0 < x1) {
    // The fade, dotted so that its steps don't show. The dots repeat every four rows
    static const int8_t RED[16] = {-4, 0, -3, 1, 1, -2, 2, -1, -2, 1, -3, 0, 3, -1, 2, -2}, GREEN[16] = {-2, 0, -2, 0, 0, -1, 1, -1, -1, 0, -2, 0, 1, -1, 1, -1};
    const uint8_t* b = BARS[s.a];
    int v[3], step[3];
    for (int i = 0; i < 3; i++) { step[i] = ((b[i + 3] - b[i]) * 65536) / (w - 1); v[i] = b[i] * 65536 + 32768 + step[i] * (x0 - x); }
    int rows = std::min(4, y1 - y0);
    uint16_t* first = c.out + (y0 - c.y0) * across + x0 - c.x0;
    for (int i = x0; i < x1; i++, first++) {
      int R = v[0] >> 16, G = v[1] >> 16, B = v[2] >> 16;
      v[0] += step[0]; v[1] += step[1]; v[2] += step[2];
      uint16_t* p = first;
      for (int j = 0; j < rows; j++, p += across) {
        int k = (y0 + j & 3) * 4 + (i & 3), q = RED[k];
        uint16_t o = pack(std::clamp(R + q, 0, 255), std::clamp(G + GREEN[k], 0, 255), std::clamp(B + q, 0, 255));
        *p = swap_ ? turned(o) : o;
      }
    }
    for (int y = y0 + 4; y < y1; y++) { uint16_t* p = c.out + (y - c.y0) * across + x0 - c.x0; memcpy(p, p - 4 * across, size_t(x1 - x0) * 2); }
  }
  letters(c, title, s.x + 8, s.y + 6, 2, 0xffff);
  Step button{int16_t(s.x + s.w - 23), int16_t(s.y + 6), 17, 15, 0, 0, Raised, 0, 0, 0};
  if (button.x >= c.x1 || button.x + 17 <= c.x0) return;
  bevel(c, button);
  uint16_t ink = color(0x101018);
  for (int i = 0; i < 7; i++) { fill(c, button.x + 5 + i, button.y + 4 + i, 2, 1, ink); fill(c, button.x + 11 - i, button.y + 4 + i, 2, 1, ink); }
}

void Desktop::letters(const Clip& c, const char* s, int x, int y, int z, uint16_t color) const {
  if (y >= c.y1 || y + 8 * z <= c.y0) return;
  int first = std::max(0, (c.y0 - y) / z), last = std::min(7, (c.y1 - 1 - y) / z), half = z >> 1;
  for (; *s && x < c.x1 + half; s++) {
    const uint8_t* g = FONT + LETTERS[*s - ' '];
    int n = LETTERS[*s - ' ' + 1] - LETTERS[*s - ' '];
    if (x + (n + 1) * z > c.x0) for (int i = -1; i <= n; i++) {
      unsigned left = i > 0 ? g[i - 1] : 0, on = i >= 0 && i < n ? g[i] : 0, right = i + 1 < n ? g[i + 1] : 0;
      int X = x + i * z;
      for (int j = first; j <= last;) {
        int Y = y + j * z;
        if (on >> j & 1) {
          int run = 1;
          while (j + run <= last && on >> (j + run) & 1) run++;
          fill(c, X, Y, z, run * z, color);
          j += run;
          continue;
        }
        // Fill the inside corners of diagonal steps, so that enlarged letters look drawn
        if (half) for (int k = 0; k < 4; k++) {
          unsigned side = k & 1 ? right : left;
          int over = k & 2 ? j + 1 : j - 1;
          if (over < 0 || !(side >> j & 1) || !(on >> over & 1) || side >> over & 1) continue;
          for (int q = 0; q < half; q++) fill(c, k & 1 ? X + z - half + q : X, k & 2 ? Y + z - 1 - q : Y + q, half - q, 1, color);
        }
        j++;
      }
    }
    x += (n + 1) * z;
  }
}

void Desktop::drawPicture(const Clip& c, const Step& s) const {
  const Place& at = PLACES[s.a];
  const uint8_t* p = PICTURES + at.at;
  uint16_t colors[16];
  for (int i = 1; i < 16; i++) { uint16_t v = PALETTES[std::min<size_t>(size_t(at.palette + i - 1), sizeof PALETTES / 2 - 1)]; colors[i] = swap_ ? turned(v) : v; }
  int y = s.y, end = std::min(s.y + s.h, c.y1);
  if (s.a >= PCogTwo && s.a < PMonitorBar) {  // cogs look the same upside down, so only the top half is kept
    const uint8_t* rows[32];
    int half = s.h / 2;
    for (int i = 0; i < half; i++) { rows[i] = p; p += *p + 1; }
    for (y = std::max(y, c.y0); y < end; y++) {
      int row = y - s.y;
      bool under = row >= half;
      p = rows[under ? s.h - 1 - row : row];
      int x = under ? s.x + s.w : s.x;
      for (int n = *p++; n--; p++) {
        int l = (*p >> 4) + 1;
        if (under) x -= l;
        if (*p & 15) fill(c, x, y, l, 1, colors[*p & 15]);
        if (!under) x += l;
      }
    }
    return;
  }
  for (; y < c.y0; y++) p += *p + 1;
  for (; y < end; y++) {
    int n = *p++, x = s.x;
    for (; n--; p++) {
      int l = (*p >> 4) + 1;
      if (*p & 15) fill(c, x, y, l, 1, colors[*p & 15]);
      x += l;
    }
  }
}

void Desktop::paper(const Clip& c, const Step& s) const {
  fill(c, s.x, s.y, s.w, s.h, color(0x202028));
  fill(c, s.x + 1, s.y + 1, s.w - 2, s.h - 2, 0xffff);
  uint16_t ink = color(0x4a78c8);
  for (int i = 0; i * 4 + 5 < s.h - 3; i++) fill(c, s.x + 3, s.y + 4 + i * 4, i % 3 == 2 ? (s.w * 4 + 5) / 10 : s.w - 7, 1, ink);
}

void Desktop::world(const Clip& c, const Step& s) const {
  int r = s.a, scale = 120 * 256 / (r * 4), across = c.x1 - c.x0;
  uint16_t ink = color(0x101018), land[2] = {color(0x46c850), color(0x1e8a34)}, sea[3] = {color(0x7cc4ff), color(0x2c8be6), color(0x1a5cc0)};
  int edge = (4 * r * r) * 1, inner = (20 * r - 26) * (20 * r - 26) / 100;  // distances in half pixels, squared
  for (int y = std::max<int>(c.y0, s.y); y < std::min(c.y1, s.y + s.h); y++) {
    int j = y - s.y - r;
    const uint8_t* clouds = CLOUD + ((j + r) * scale * 9 / 2560 + 6) * 60;
    for (int x = std::max<int>(c.x0, s.x); x < std::min(c.x1, s.x + s.w); x++) {
      int i = x - s.x - r, d = (2 * i + 1) * (2 * i + 1) + (2 * j + 1) * (2 * j + 1);
      if (d > edge) continue;
      int k = ((i + r) * scale >> 8) + s.b;
      while (k >= 120) k -= 120;
      bool dry = (clouds[k >> 1] >> (k & 1) * 4 & 15) >= 9;
      int down = 2 * (i + j);
      c.out[(y - c.y0) * across + x - c.x0] = d > inner ? ink : dry ? land[down > r] : down < -14 * r / 10 ? sea[0] : down > r ? sea[2] : sea[1];
    }
  }
}

void Desktop::sand(const Clip& c, const Step& s) const {  // an hourglass. b is how far through its three seconds it is, of 128
  int r = s.a, half = r * 159, X = s.x + r, Y = s.y + r, p = s.b * 2;  // widths in 1/256 pixel
  bool tip = p > 238;  // on its side for a moment
  uint16_t ink = color(0x101018), wood = color(0xc07830), gold = color(0xffb020);
  auto round = [](int v) { return (v + 128) >> 8; };
  auto put = [&](int j, int a, int l, uint16_t v) { tip ? fill(c, X + j, Y + round(a), 1, round(l), v) : fill(c, X + round(a), Y + j, round(l), 1, v); };
  int cap = std::max(512, r * 36);
  for (int j = -r; j <= r; j++) {
    if (!tip && (Y + j < c.y0 || Y + j >= c.y1)) continue;
    int far = j < 0 ? -j : j, w = std::max(384, far * half / r);
    if (far * 256 > r * 256 - cap) { put(j, -half - 512, half * 2 + 1024, ink); if (far < r && r > 12) put(j, -half - 256, half * 2 + 512, wood); continue; }
    put(j, -w - 256, 2 * w + 512, ink);
    put(j, -w + 128, 2 * w - 256, 0xffff);
    bool full = j < 0 ? far * 25600 < r * 84 * (256 - p) : j * 2560 > r * (2560 - 8 * p);
    if (w > 512 && full && !tip) put(j, -w + 128, 2 * w - 256, gold);
  }
  if (!tip && p < 230) fill(c, X, Y, r > 12 ? 2 : 1, (r * 8 + 5) / 10, gold);
}

void Desktop::dots(const Clip& c, uint16_t color, int level) const {
  int across = c.x1 - c.x0;
  uint16_t* p = c.out;
  for (int y = c.y0; y < c.y1; y++, p += across) {
    const uint8_t* b = BAYER + (y >> 1 & 3) * 4;
    for (int k = 0; k < 4; k++) if (b[k] < level)  // two columns in every eight
      for (int x = (c.x0 & ~7) + k * 2; x < c.x1; x += 8) { if (x >= c.x0) p[x - c.x0] = color; if (x + 1 >= c.x0 && x + 1 < c.x1) p[x + 1 - c.x0] = color; }
  }
}

Desktop::Part Desktop::draw(uint16_t* out, int top, bool all) {
  int strip = top / ROWS;
  Part part{from_[strip], to_[strip]};
  if (all) part = {0, N};
  if (part.from >= part.to) return {0, 0};
  Clip c{out, part.from, part.to, top, top + ROWS};
  const List& l = *now_;
  int first = l.count - 1;  // start from the last step that covers everything
  for (; first > 0; first--) {
    const Step& s = l.steps[first];
    if ((s.kind <= Window || (s.kind == Dots && s.a >= 16)) && s.x <= c.x0 && s.x + s.w >= c.x1 && s.y <= c.y0 && s.y + s.h >= c.y1) break;
  }
  for (int i = first; i < l.count; i++) {
    const Step& s = l.steps[i];
    if (s.y >= c.y1 || s.y + s.h <= c.y0 || s.x > c.x1 + 2 || s.x + s.w < c.x0 - 2) continue;
    switch (s.kind) {
      case Sky: drawSky(c, s.a); break;
      case Box: fill(c, s.x, s.y, s.w, s.h, s.color); break;
      case Raised: case Sunken: bevel(c, s); break;
      case Window: drawWindow(c, s, l.words + s.words); break;
      case Words: letters(c, l.words + s.words, s.x, s.y, s.a, s.color); break;
      case Pic: drawPicture(c, s); break;
      case Paper: paper(c, s); break;
      case World: world(c, s); break;
      case Sand: sand(c, s); break;
      case Dots: s.a >= 16 ? fill(c, 0, top, N, ROWS, s.color) : dots(c, s.color, s.a); break;
    }
  }
  return part;
}

}  // namespace desktop
}  // namespace ms
