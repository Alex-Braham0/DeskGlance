// The part of the Liquid Glass design that makes pixels. It runs for every point of every picture, so it is built for speed
// (firmware/device/src/CMakeLists.txt). Everything that runs once a picture is in glass.cpp, built for size.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "glass.h"

namespace ms {
namespace glass {

static inline int clamp8(int v) { return v < 0 ? 0 : v > 256 ? 256 : v; }
static inline int mix(int a, int b, int t) { return a + ((b - a) * t >> 8); }  // t: 0 to 256
static inline int smooth(int t) { t = clamp8(t); return t * t * (768 - 2 * t) >> 16; }
struct Noise { uint8_t v[64][64]; };
static constexpr Noise makeNoise() {
  Noise n{};
  uint32_t s = 7;
  for (int i = 0; i < 4096; i++) { s = (s * 1103515245u + 12345u) & 0x7fffffff; n.v[i / 64][i % 64] = uint8_t(s >> 12 & 15); }
  return n;
}
static constexpr Noise NOISE = makeNoise();

// Built into whatever calls it: these run thousands of times a picture, and the call itself would cost as much as the work
#define BUILT_IN inline __attribute__((always_inline))

// Red, green and blue, written out one after the other
#ifdef __clang__
#define EACH for (int j = 0; j < 3; j++)
#else
#define EACH _Pragma("GCC unroll 3") for (int j = 0; j < 3; j++)
#endif

// ---- Light

void Glass::fillLight(bool shade) {
  int at[LAMPS][6], n = 0;
  for (const Lamp& l : lamps_) if (l.power.v > .004f) {
    int* a = at[n++];
    a[0] = int(l.x.v); a[1] = int(l.y.v); a[2] = int(16777216.f / (l.size.v * l.size.v));
    a[3] = int(l.r.v * l.power.v * 16); a[4] = int(l.g.v * l.power.v * 16); a[5] = int(l.b.v * l.power.v * 16);
  }
  for (int y = 0; y < GRID; y++) for (int x = 0; x < GRID; x++) {
    int c[3] = {6 * 16, 5 * 16, 16 * 16};
    for (int i = 0; i < n; i++) {
      const int* a = at[i];
      int dx = x * 8 - a[0], dy = y * 8 - a[1], q = 4096 - int(uint32_t(dx * dx + dy * dy) * uint64_t(a[2]) >> 12);
      if (q <= 0) continue;
      q = q * q >> 12;
      EACH c[j] += a[3 + j] * q >> 12;
    }
    if (shade) {  // a dark corner while nothing is running
      int dx = x * 8 - 168, dy = y * 8 - 40, q = 4096 - (dx * dx + dy * dy) * 4096 / 16900;
      if (q > 0) { int w = 4096 - (((q * (8192 - q) >> 12) * q >> 12) * 3482 >> 12); EACH c[j] = c[j] * w >> 12; }
    }
    EACH grid_[(y * GRID + x) * 3 + j] = int16_t(c[j]);
  }
}

void Glass::light(int x, int y, int* c) const {  // x and y in 1/64 pixel
  x = std::clamp(x, 0, 15355); y = std::clamp(y, 0, 15355);
  const int16_t *a = grid_ + ((y >> 9) * GRID + (x >> 9)) * 3, *b = a + GRID * 3;
  int fx = x >> 1 & 255, fy = y >> 1 & 255;
  EACH {
    int up = a[j] + ((a[j + 3] - a[j]) * fx >> 8), down = b[j] + ((b[j + 3] - b[j]) * fx >> 8);
    c[j] = up + ((down - up) * fy >> 8);
  }
}

// ---- One point of the picture

Glass::Spot Glass::spot(int x) const {
  int X = x * 64, d = 1 << 20, nx = 0, ny = 0, tint_ = 0, lit = 0, c[3] = {0, 0, 0};
  for (int i = 0; i < hereCount_; i++) {
    const Shape& b = *here_[i];
    int ex = X - b.x, ax = std::abs(ex) - b.w + b.r, ay = b.ay;
    if (std::max(ax, ay) - b.r >= d + k_) continue;
    int e, mx = 0, my = 0;
    if (ax > 0 && ay > 0) {
      int hi = std::max(ax, ay), lo = std::min(ax, ay), l = hi + (lo * 3 >> 3);
      l = (l + (ax * ax + ay * ay) / l) >> 1;
      int inv = (1 << 20) / l;
      e = l - b.r; mx = ax * inv >> 12; my = ay * inv >> 12;
    } else if (ax > ay) { e = ax - b.r; mx = 256; } else { e = ay - b.r; my = 256; }
    if (ex < 0) mx = -mx;
    if (b.dy < 0) my = -my;
    int far = e - d;
    if (far >= k_) continue;
    if (far <= -k_) { d = e; nx = mx; ny = my; tint_ = b.tint; lit = b.lit; EACH c[j] = b.c[j]; continue; }
    int h = 128 + (far * ik_ >> 16);  // two shapes melt together
    d = e + ((d - e) * h >> 8) - (k_ * h * (256 - h) >> 16);
    nx = mix(mx, nx, h); ny = mix(my, ny, h); tint_ = mix(b.tint, tint_, h); lit = mix(b.lit, lit, h);
    EACH c[j] = mix(b.c[j], c[j], h);
  }

  Spot s;
  s.d = d; s.dx = s.dy = s.split = 0; s.tone = 255; s.grain = 33;
  int inside = clamp8((32 - d) * 4);
  if (inside < 256) {  // the sandblasted back, its shadow, and light pouring from an alert
    const int *a = near_ + (x >> 3) * 3, *b = a + 3;
    int f = (x & 7) << 5;
    EACH s.c[j] = a[j] + ((b[j] - a[j]) * f >> 8);
    if (d < 1024) {
      int q = 256 - (std::max(d, 0) >> 2), k = 256 - ((87 * (q * q >> 8) >> 8) * (154 + (102 * ny >> 8)) >> 8);
      EACH s.c[j] = s.c[j] * k >> 8;
    }
    int away = std::clamp(d, 0, 16000), z = 0;
    if (fill_) z = smooth(((reach_ - away) * 7710 >> 16) + 128) * power_ >> 8;
    if (ring_ >= 0) { int w = 256 - (std::min(std::abs(away - ring_), 8000) * ringWidth_ >> 16); if (w > 0) z = std::max(z, smooth(w) * ringPower_ >> 8); }
    if (z) {
      EACH s.c[j] = mix(s.c[j], hot_[j] * 246, z);
      s.tone = uint8_t(255 - (237 * smooth((z * 410 >> 8) - 102) >> 8));
      s.grain = uint8_t(33 * (256 - (154 * z >> 8)) >> 8);
    }
  }
  if (inside > 0) {
    int T = tint_, u = clamp8(256 + d * 4 / (24 - (11 * T >> 8))), u2 = u * u >> 8, u3 = u2 * u >> 8;
    int slope = -(nx * 115 + ny * 228) >> 8, top = std::max(slope, 0), low = std::max(-slope, 0), line = u > 204 ? shine_[u - 205] : 0, in[3], tone = 255;
    int top2 = top * top >> 8;
    if (lit < 250) {
      int l[3];
      light(X - (nx * u2 * 34 >> 10), y_ * 64 - (ny * u2 * 34 >> 10), l);
      int gather = mix(189 + ((u2 * low >> 8) * 333 >> 8), 77, T), own = T * (69 + (u2 * (41 + (low >> 1)) >> 8)) >> 8;
      int fog = 4096 - 11 * T + (u3 * (6656 - 10 * T) >> 8) + (line * (5632 + (top2 * (52480 - 40 * T) >> 8) + (low * (28160 - 40 * T) >> 8)) >> 8);
      EACH in[j] = (l[j] * gather >> 4) + c[j] * own + fog;
      in[2] += 768;
    }
    if (lit) {  // lit from within, for alerts
      int body = bodyLight_ + (u3 * 31 >> 8), glow = line * (12800 + top2 * 150 + low * 60) >> 8;
      EACH { int v = hot_[j] * body + (j < 2 ? glow : glow * 205 >> 8); in[j] = lit < 250 ? mix(in[j], v, lit) : v; }
      tone = 255 - (237 * smooth((lit * 410 >> 8) - 102) >> 8);
    }
    if (fill_ && lit < 253) {  // the small drops are washed over too
      int z = smooth(((reach_ - 1920 * (256 - clamp8(lit * 3)) / 256) * 7710 >> 16) + 128) * power_ >> 8;
      z = z * (256 - (lit * lit >> 8) * lit / 256) >> 8;
      EACH in[j] = mix(in[j], hot_[j] * 246, z);
      tone = mix(tone, 18, z);
    }
    if (inside == 256) { EACH s.c[j] = in[j]; s.tone = uint8_t(tone); s.grain = 5; }
    else { EACH s.c[j] = mix(s.c[j], in[j], inside); s.tone = uint8_t(mix(s.tone, tone, inside)); s.grain = uint8_t(mix(s.grain, 5, inside)); }
    if (inside > 128) {
      int bend = u2 * (2304 - 6 * T) >> 8;
      s.dx = int16_t(-(nx * bend >> 8)); s.dy = int16_t(-(ny * bend >> 8));
      s.split = int16_t((u2 * 358 >> 8) * (256 - T) >> 8);
    }
  }
  EACH s.c[j] = std::min(s.c[j], 320 * 256);
  return s;
}

// How far the picture can be drawn as a plain blend from here before it needs working out again
int Glass::stride(const Spot& a, int x) const {
  int m = a.d >= 0 || a.split ? std::abs(a.d) - 32 : -a.d - 166, n = m >= 512 ? 8 : m >= 256 ? 4 : m >= 128 ? 2 : 1;
  while (x & (n - 1)) n >>= 1;
  if (n >= 8 || std::abs(a.d) > 1100) return n;
  int most = 16;
  while (x & (most - 1)) most >>= 1;
  for (; most > n; most >>= 1) {  // along a straight edge only the light changes
    bool straight = true;
    int l = x * 64, r = l + most * 64;
    for (int i = 0; straight && i < hereCount_; i++) {
      const Shape& b = *here_[i];
      if (b.ay - b.r >= a.d + k_) continue;  // too far above or below to matter
      int flat = b.w - b.r, out = b.w + k_ + 1024;
      straight = (l >= b.x - flat && r <= b.x + flat) || r < b.x - out || l > b.x + out;
    }
    if (straight) return most;
  }
  return n;
}

// ---- Pixels

BUILT_IN int Glass::inkAt(int x, int y) const {  // 1/256 pixel; words between pixels are blended
  int Y = (y >> 8) - base_, X = x >> 8;
  if (unsigned(Y) >= unsigned(TALL - 1) || unsigned(X) >= unsigned(N - 1)) return 0;
  const uint8_t *p = line_[Y] + X, *q = line_[Y + 1] + X;
  if (!(p[0] | p[1] | q[0] | q[1])) return 0;
  int fx = x & 255, fy = y & 255;
  return ((p[0] * (256 - fx) + p[1] * fx) * (256 - fy) + (q[0] * (256 - fx) + q[1] * fx) * fy) >> 16;
}

BUILT_IN Glass::Paint Glass::paint(const Spot& s) {
  int r = s.c[0] >> 8, g = s.c[1] >> 8, b = s.c[2] >> 8, k = s.grain;
  // The grain also hides the steps between the screen's 65,536 colours
  uint32_t rb = uint32_t(((r * k >> 9) + 2) << 16 | ((b * k >> 9) + 2)), only = uint32_t((g * k >> 9) + 1);
  return {uint32_t(((s.c[0] >> 2) + 512) << 16 | ((s.c[2] >> 2) + 512)) - rb * 120, uint32_t((s.c[1] >> 2) + 512) - only * 120, rb << 4, only << 4};
}

// The same colours as paint() and dot() give, in 1/32 of the screen's own steps
Glass::Smooth Glass::level(const Spot& a, const Spot& b) {
  return {{(a.c[0] * 996 >> 16) + 16, (a.c[1] * 2024 >> 16) + 16, (a.c[2] * 996 >> 16) + 16}, {(b.c[0] * 996 >> 16) + 16, (b.c[1] * 2024 >> 16) + 16, (b.c[2] * 996 >> 16) + 16}};
}

inline void Glass::fill(uint16_t* o, const uint8_t* noise, uint32_t v, uint32_t step, uint32_t grain) const {
  if (swap_) for (int i = 0; i < 8; i++, v += step) {
    uint32_t p = v + grain * noise[i];
    o[i] = uint16_t((p >> 23 & 0xF8) | (p >> 18 & 7) | (p >> 2 & 0xE000) | (p << 3 & 0x1F00));
  } else for (int i = 0; i < 8; i++, v += step) {
    uint32_t p = v + grain * noise[i];
    o[i] = uint16_t((p >> 15 & 0xF800) | (p >> 10 & 0x7E0) | (p >> 5 & 0x1F));
  }
}

void Glass::inked(uint16_t* out, int x, int n, Paint p, uint32_t drb, uint32_t dg, int tone) const {
  const uint8_t* line = line_[y_ - base_];
  const uint8_t* grain = grain_ + (x & 63);
  int t = tone * 64 + 512;
  for (int i = 0; i < n; i++, p.rb += drb, p.g += dg) {
    int a = line[x + i];
    if (!a) { out[x + i] = dot(p.rb + p.grainRb * grain[i], p.g + p.grainG * grain[i]); continue; }
    a += a >> 7;
    uint32_t rb = p.rb + p.grainRb * grain[i];
    int r = rb >> 16, b = rb & 0xFFFF, g = p.g + p.grainG * grain[i];
    r += (t - r) * a >> 8; g += (t - g) * a >> 8; b += (t - b) * a >> 8;
    out[x + i] = red_[r >> 6] | green_[g >> 6] | blue_[b >> 6];
  }
}

void Glass::run(uint16_t* out, int x, int n, const Spot& a, const Spot& b) const {
  if (n == 1 && !(bentInk_ >> (x >> 3) & 1)) {  // most often, one point at an edge with no words near
    Paint p = paint(a);
    int noise = grain_[x & 63];
    out[x] = dot(p.rb + p.grainRb * noise, p.g + p.grainG * noise);
    return;
  }
  bool bent = a.dx | a.dy | b.dx | b.dy;
  uint32_t cells = (2u << ((x + n - 1) >> 3)) - (1u << (x >> 3));
  bool ink = (bent ? bentInk_ : rowInk_) & cells;
  int shift = n == 1 ? 0 : n == 2 ? 1 : n == 4 ? 2 : n == 8 ? 3 : 4;
  Paint p = paint(a);
  uint32_t drb = 0, dg = 0;
  if (n > 1) {
    drb = uint32_t((((b.c[0] - a.c[0]) >> shift >> 2) * 65536) + ((b.c[2] - a.c[2]) >> shift >> 2));
    dg = uint32_t((b.c[1] - a.c[1]) >> shift >> 2);
  }
  if (ink && !bent) { inked(out, x, n, p, drb, dg, a.tone); return; }
  const uint8_t* grain = grain_ + (x & 63);
  out += x;
  if (!ink) {
    for (int i = 0; i < n; i++, p.rb += drb, p.g += dg) out[i] = dot(p.rb + p.grainRb * grain[i], p.g + p.grainG * grain[i]);
    return;
  }
  // Words seen through the curved edge of the glass
  int sx = x * 256 + a.dx, sy = y_ * 256 + a.dy, ddx = 256 + ((b.dx - a.dx) >> shift), ddy = (b.dy - a.dy) >> shift;
  int split = (a.split + b.split) >> 1, t = a.tone * 64 + 512, cx = 0, cy = 0;
  if (split > 51) {  // clear glass splits the light into colours at its edge
    int l = std::abs(a.dx) + std::abs(a.dy) + 1;
    cx = -a.dx * split / l; cy = -a.dy * split / l;
  }
  for (int i = 0; i < n; i++, p.rb += drb, p.g += dg, sx += ddx, sy += ddy) {
    int green = inkAt(sx, sy), red = green, blue = green;
    if (split > 51) { red = inkAt(sx + cx, sy + cy); blue = inkAt(sx - cx, sy - cy); }
    uint32_t noise = grain[i];
    if (!(red | green | blue)) { out[i] = dot(p.rb + p.grainRb * noise, p.g + p.grainG * noise); continue; }
    if (green > 100) noise = 8;  // no grain on the letters themselves
    uint32_t rb = p.rb + p.grainRb * noise;
    int R = rb >> 16, G = p.g + p.grainG * noise, B = rb & 0xFFFF;
    R += (t - R) * (red + (red >> 7)) >> 8; G += (t - G) * (green + (green >> 7)) >> 8; B += (t - B) * (blue + (blue >> 7)) >> 8;
    out[i] = red_[R >> 6] | green_[G >> 6] | blue_[B >> 6];
  }
}

void Glass::inkRows(int top) {  // keeps a window of finished words around the rows being drawn
  int by = std::min(top - ABOVE - base_, TALL);
  for (int i = 0; i < by; i++) if (cells_[i]) { uint32_t* p = reinterpret_cast<uint32_t*>(line_[i]); for (int k = 0; k < N / 4; k++) p[k] = 0; }
  if (by < TALL) std::rotate(line_, line_ + by, line_ + TALL);
  for (int i = 0; i < TALL; i++) cells_[i] = i + by < TALL ? cells_[i + by] : 0;
  base_ = top - ABOVE;
  auto add = [](uint8_t& d, int v) { v += d; d = uint8_t(v > 255 ? 255 : v); };
  int spare = wavy_ ? amp_ + 1 : 1;
  for (Ink& i : ink_) {
    int y0 = i.y >> 4, w = i.g->w, lift = i.y & 15;
    for (; i.row < i.g->h && y0 + i.row + spare < base_ + TALL; i.row++) {
      if (i.row == i.join) { i.data = sharing_ + (i.rest >> 1); i.low = i.rest & 1; i.left = 0; }
      int at = y0 + i.row - base_, across = i.x + (wavy_ ? rowShift_[std::clamp(y0 + i.row, 0, N - 1)] : 0), x0 = across >> 4, fx = across & 15;
      bool shown = at >= spare - 1;
      if (shown) {
        uint32_t cells = (2u << (std::clamp(x0 + w, 0, N - 1) >> 3)) - (1u << (std::clamp(x0, 0, N - 1) >> 3));
        for (int k = at - spare + 1; k <= at + spare; k++) cells_[k] |= cells;
      }
      for (int gx = 0, n; gx < w; gx += n) {
        if (!i.left) {  // unpacks as in pack() in tools/make_fonts.py
          auto half = [&] { int v = i.low ? *i.data++ & 15 : *i.data >> 4; i.low = !i.low; return v; };
          i.value = uint8_t(half());
          i.left = i.value == 0 || i.value == 15 ? uint8_t(half() + 1) : 1;
        }
        n = std::min(int(i.left), w - gx);
        i.left = uint8_t(i.left - n);
        if (!i.value || !shown) continue;
        int v = i.value * 17 * (i.alpha + 1) >> 8, right = v * fx >> 4, left = v - right;
        int x = std::max(x0 + gx, 0), end = std::min(x0 + gx + n, N - 1);
        if (fx && end - x > 2) {  // a solid stretch: only its two ends fall between pixels
          for (int k = x; k <= end; k++) {
            int down = lift + (wavy_ ? columnShift_[k] : 0), fy = down & 15, m = k == x ? left : k == end ? right : v;
            uint8_t* p = line_[at + (down >> 4)] + k;
            add(*p, m * (16 - fy) >> 4);
            if (fy) add(line_[at + (down >> 4) + 1][k], m * fy >> 4);
          }
          continue;
        }
        for (; x < end; x++) {
          int down = lift + (wavy_ ? columnShift_[x] : 0), fy = down & 15;
          uint8_t *p = line_[at + (down >> 4)] + x, *q = fy ? line_[at + (down >> 4) + 1] + x : p;
          if (!(fx | fy)) { add(*p, v); continue; }
          add(p[0], left * (16 - fy) >> 4); add(p[1], right * (16 - fy) >> 4);
          if (fy) { add(q[0], left * fy >> 4); add(q[1], right * fy >> 4); }
        }
      }
    }
  }
}

Glass::Spot Glass::between(const Spot& a, const Spot& b, int f) {
  Spot s;
  EACH s.c[j] = a.c[j] + ((b.c[j] - a.c[j]) * f >> 3);
  s.d = a.d;
  s.dx = int16_t(a.dx + ((b.dx - a.dx) * f >> 3)); s.dy = int16_t(a.dy + ((b.dy - a.dy) * f >> 3));
  s.split = int16_t(a.split + ((b.split - a.split) * f >> 3));
  s.tone = uint8_t(a.tone + ((b.tone - a.tone) * f >> 3)); s.grain = uint8_t(a.grain + ((b.grain - a.grain) * f >> 3));
  return s;
}

void Glass::setRow(int y) {
  y_ = y;
  const int16_t *a = grid_ + (y >> 3) * GRID * 3, *b = a + GRID * 3;
  int f = (y & 7) << 5;
  for (int i = 0; i < GRID * 3; i += 3) {
    near_[i] = ((a[i] * 8 + ((b[i] - a[i]) * f >> 5)) * 243 >> 7) + 1792;
    near_[i + 1] = ((a[i + 1] * 8 + ((b[i + 1] - a[i + 1]) * f >> 5)) * 243 >> 7) + 1792;
    near_[i + 2] = ((a[i + 2] * 8 + ((b[i + 2] - a[i + 2]) * f >> 5)) * 243 >> 7) + 2816;
  }
  int care = std::max({1024, fill_ ? reach_ + 1100 : 0, ring_ >= 0 ? ring_ + 1800 : 0});
  hereCount_ = 0;
  for (int i = 0; i < count_; i++) {
    Shape& s = shapes_[i];
    s.dy = y * 64 - s.y;
    s.ay = std::abs(s.dy) - s.h + s.r;
    if (s.ay - s.r < care + k_) here_[hereCount_++] = &s;
  }
  bodyLight_ = 205 + (41 * std::clamp(210 - y, 0, 190) * 345 >> 16);
}

// Slow light is redrawn every third frame at most, and only where it has changed by half of what the screen can show,
// so the time goes to whatever is really moving.
Glass::Part Glass::moving(int top) const {
  int slice = top / ROWS;
  if (settling_ || flood_ || tidy_ || (frame_ + slice) % 16 == 0) return {0, N};
  Part p = {N, 0};
  auto add = [&](int from, int to) { p.from = std::min(p.from, from); p.to = std::max(p.to, to); };
  if (glowed_ >> slice & 1) return {0, N};
  for (int i = 0; i < rolling_; i++) if (top < digitsEnd_[i] && top + ROWS > digitsTop_[i]) add(digits_[i].from, digits_[i].to);
  for (int i = 0; i < count_; i++) {
    const Shape& s = shapes_[i];
    if (moved_[i] && std::abs((top + ROWS / 2) * 64 - s.y) < s.h + 1088 + ROWS * 32) add(((s.x - s.w) >> 6) - 18, ((s.x + s.w) >> 6) + 18);
  }
  bool turn = (frame_ + slice) % 3 == 0;
  if (turn && inkFrom_[slice] < inkTo_[slice]) add(inkFrom_[slice] * 8, inkTo_[slice] * 8);
  for (int i = 0; turn && i < 9; i++) {
    const int16_t *a = grid_ + (slice * GRID + std::min(i * 4, GRID - 2)) * 3, *b = a + GRID * 3, *was = shown_[slice][i];
    if (std::max({std::abs(a[0] + b[0] - was[0]), std::abs(a[1] + b[1] - was[1]), std::abs(a[2] + b[2] - was[2])}) > 136) add(i * 32 - 32, i * 32 + 32);
  }
  if (p.from >= p.to) return {0, 0};
  return {std::max(p.from, 0) & ~7, std::min(p.to + 7, N) & ~7};
}

Glass::Part Glass::draw(uint16_t* out, int top, bool all) {
  Part part = all ? Part{0, N} : moving(top);
  bool ringed = false;
  if (ring_ >= 0) {  // would the ring show here? The nearest and farthest points from any glass say
    int near = 1 << 20, far = 0, reach = 262144 / ringWidth_ * 64;
    for (int x = 0; x <= N; x += 40) for (int y = top; y <= top + ROWS; y += ROWS) {
      int d = 1 << 20;
      for (int i = 0; i < count_; i++) d = std::min(d, std::max(std::abs(x * 64 - shapes_[i].x) - shapes_[i].w, std::abs(y * 64 - shapes_[i].y) - shapes_[i].h));
      near = std::min(near, d); far = std::max(far, d);
    }
    ringed = ring_ + reach > near && ring_ - reach < far * 3 / 2 + 640;  // corners are farther than this makes them
  }
  if (ringed) part = {0, N};
  glowed_ = (glowed_ & ~(1u << top / ROWS)) | uint32_t(ringed) << top / ROWS;
  if (part.from == part.to) return part;
  inkRows(top);
  for (int i = 0; i < 9; i++) if ((part.from < i * 32 || !i) && (part.to > i * 32 || part.to == N)) {
    const int16_t *a = grid_ + (top / ROWS * GRID + std::min(i * 4, GRID - 2)) * 3, *b = a + GRID * 3;
    EACH shown_[top / ROWS][i][j] = int16_t(a[j] + b[j]);
  }
  const int X0 = part.from, X1 = part.to, C0 = X0 / 8, C1 = X1 / 8, W = X1 - X0;
  out -= X0;

  // The picture is worked out at every 8th point. Where no edge comes near, a blend of those will do.
  if (gridRow_ == top && gridPart_.from <= X0 && gridPart_.to >= X1) memcpy(up_ + C0, down_ + C0, (C1 - C0 + 1) * sizeof(Spot));
  else { setRow(top); for (int i = C0; i <= C1; i++) up_[i] = spot(i * 8); }
  setRow(top + ROWS);
  for (int i = C0; i <= C1; i++) down_[i] = spot(i * 8);
  gridRow_ = top + ROWS;
  gridPart_ = part;
  bool thin = ring_ >= 0 && ringWidth_ > 262144 / 13;  // a narrow ring needs care too
  uint32_t soft = 0;
  const uint32_t whole = ((1ull << C1) - 1) & ~((1u << C0) - 1);
  for (int i = C0; i < C1; i++) {
    int d[4] = {up_[i].d, up_[i + 1].d, down_[i].d, down_[i + 1].d};
    int least = std::min({d[0], d[1], d[2], d[3]}), most = std::max({d[0], d[1], d[2], d[3]});
    if ((least > 400 && !(thin && least < ring_ + 1100 && most > ring_ - 1100)) || most < -540) soft |= 1u << i;
  }
  // Beside the straight sides of a shape, all rows are alike but for the light
  bool alike = soft != whole;
  for (int i = 0; alike && i < count_; i++) {
    const Shape& s = shapes_[i];
    int a = std::abs(top * 64 - s.y) - s.h, b = std::abs((top + ROWS) * 64 - s.y) - s.h;
    alike = std::max(a, b) + s.r <= 0 || (std::min(a, b) > 1024 + k_ && (top * 64 - s.y > 0) == ((top + ROWS) * 64 - s.y > 0));
  }
  int edges = 0;
  for (int pass = 0; alike && pass < 2; pass++) {
    setRow(top + pass * ROWS);
    int k = 0;
    for (int x = X0; alike && x < X1;) {
      if (soft >> (x >> 3) & 1) { x += 8; continue; }
      if (k == EDGES) { alike = false; break; }
      if (!pass) edgeAt_[k] = uint8_t(x);
      Spot s = spot(x);
      edge_[pass][k++] = s;
      if (pass) x = k < edges ? edgeAt_[k] : X1;
      else { x += stride(s, x); edges = k; }
    }
  }

  int melt = 0;
  for (int i = 0; i < count_; i++) if (std::abs((top + ROWS / 2) * 64 - shapes_[i].y) - shapes_[i].h < 320) melt = std::max(melt, shapes_[i].tint < 200 ? 10 : 4);
  // The smooth blocks, ready to be stepped down row by row
  Block blocks[GRID];
  uint32_t bends = 0;
  if (soft) {
    Smooth l = level(up_[C0], down_[C0]);
    for (int i = C0; i < C1; i++) {
      Smooth r = level(up_[i + 1], down_[i + 1]);
      if (soft >> i & 1) {
        const Spot &a = up_[i], &b = down_[i], &c = up_[i + 1], &d = down_[i + 1];
        if (std::abs(a.dx) + std::abs(a.dy) + std::abs(b.dx) + std::abs(b.dy) > 160 || std::abs(c.dx) + std::abs(c.dy) + std::abs(d.dx) + std::abs(d.dy) > 160) bends |= 1u << i;
        Block& k = blocks[i];
        k = {0, 0, 0, 0, 0};
        static const int AT[3] = {21, 10, 0}, MOST[3] = {1023, 2047, 1023}, SHARE[3] = {249, 506, 249};
        EACH {
          int grain = ((((a.c[j] >> 8) * a.grain >> 9) + (j == 1 ? 1 : 2)) * SHARE[j] >> 8) + 1, off = grain * 15 >> 1, low = 8, top = MOST[j] - grain * 15 - low;  // with room for rounding, or a colour would spill into the next
          int ul = std::clamp(l.up[j] - off, low, top), ur = std::clamp(r.up[j] - off, low, top), dl = std::clamp(l.down[j] - off, low, top), dr = std::clamp(r.down[j] - off, low, top);
          k.left += uint32_t(ul) << AT[j]; k.right += uint32_t(ur) << AT[j]; k.grain += uint32_t(grain) << AT[j];
          k.downLeft += uint32_t((dl - ul + 4) >> 3) << AT[j]; k.downRight += uint32_t((dr - ur + 4) >> 3) << AT[j];
        }
      }
      l = r;
    }
  }
  for (int y = top; y < top + ROWS; y++, out += W) {
    // While everything rushes about, edges are worked out on every other row. Nobody can see it, and it is much faster
    bool copy = !alike && (settling_ || flood_) && (y & 1);
    if (alike || copy || soft == whole) y_ = y; else setRow(y);
    int mid = y - base_;
    uint32_t cells = cells_[mid];
    rowInk_ = cells;
    for (int i = mid - melt; melt && i <= mid + melt + 1; i++) cells |= cells_[i];
    cells |= cells << 1 | cells >> 1;
    bentInk_ = melt > 4 ? cells | cells << 1 | cells >> 1 : cells;
    grain_ = NOISE.v[y & 63];
    int f = y - top, edge = 0;
    for (int x = X0; x < X1;) {
      int i = x >> 3;
      if (soft >> i & 1) {
        if (bends & bentInk_ & 1u << i) { run(out, x, 8, between(up_[i], down_[i], f), between(up_[i + 1], down_[i + 1], f)); x += 8; continue; }
        if (rowInk_ >> i & 1) {
          const uint32_t* four = reinterpret_cast<const uint32_t*>(line_[mid] + x);
          if (four[0] | four[1]) {
            Spot a = between(up_[i], down_[i], f), b = between(up_[i + 1], down_[i + 1], f);
            a.dx = a.dy = b.dx = b.dy = 0;
            run(out, x, 8, a, b);
            x += 8;
            continue;
          }
        }
        const Block& k = blocks[i];
        uint32_t l = k.left + k.downLeft * uint32_t(f), r = k.right + k.downRight * uint32_t(f);
        int dr = (int(r >> 21) - int(l >> 21) + 4) >> 3, dg = (int(r >> 10 & 2047) - int(l >> 10 & 2047) + 4) >> 3, db = (int(r & 1023) - int(l & 1023) + 4) >> 3;
        fill(out + x, grain_ + (x & 63), l, uint32_t(dr * (1 << 21) + dg * 1024 + db), k.grain);
        x += 8;
        continue;
      }
      if (alike) {  // from one worked-out point to the next
        Spot a = between(edge_[0][edge], edge_[1][edge], f);
        for (;;) {
          int next = edge + 1 < edges ? edgeAt_[edge + 1] : X1, stop = x;
          while (stop < X1 && stop < next && !(soft >> (stop >> 3) & 1)) stop = (stop & ~7) + 8;
          stop = std::min(stop, next);
          bool joined = stop == next && edge + 1 < edges;
          Spot b = joined ? between(edge_[0][edge + 1], edge_[1][edge + 1], f) : between(up_[stop >> 3], down_[stop >> 3], f);
          run(out, x, stop - x, a, b);
          x = stop; edge++; a = b;
          if (x >= X1 || !joined || soft >> (x >> 3) & 1) break;
        }
        continue;
      }
      if (copy) { for (int end = x + 8; x < end; x++) out[x] = out[x - W]; continue; }
      Spot from = spot(x);
      while (x < X1 && !(soft >> (x >> 3) & 1)) {
        int n = stride(from, x);
        if (n == 16 && (x + 8 >= X1 || soft >> ((x >> 3) + 1) & 1)) n = 8;
        Spot to = spot(x + n);
        run(out, x, n, from, to);
        from = to; x += n;
      }
    }
  }
  return part;
}

}  // namespace glass
}  // namespace ms
