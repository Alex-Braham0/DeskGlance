#include "glass.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ms {
namespace glass {

#include "glass_fonts.h"

const uint8_t* const Glass::sharing_ = text_data;

// ---- Small tools

static float smoothf(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }
// Smaller than the library's own, and exact to a thousandth of a pixel
static constexpr float sine(float x) {
  x *= .15915494f;
  int whole = int(x + .5f);
  x -= float(whole - (float(whole) > x + .5f));  // now half a turn either way
  if (x > .25f) x = .5f - x; else if (x < -.25f) x = -.5f - x;
  x *= 6.2831853f;
  float q = x * x;
  return x * (1 + q * (-1 / 6.f + q * (1 / 120.f + q * (-1 / 5040.f + q / 362880))));
}
struct Turn { int16_t v[257]; };  // one whole turn, worked out while building so that it takes no memory
static constexpr Turn makeTurn() {
  Turn t{};
  for (int i = 0; i < 257; i++) t.v[i] = int16_t(16384 * sine(i / 256.f * 6.283185f));
  return t;
}
static constexpr Turn TURN = makeTurn();
static float wave(Millis now, float rate, float offset = 0) {
  int period = int(6283.1853f / rate);
  return sine(float(int(now % period)) * rate / 1000 + offset);
}

void Spring::step(float dt, float stiff, float damp) {
  if (fabsf(to - v) < .004f && fabsf(s) < .02f) { v = to; s = 0; return; }
  for (int i = 0; i < 4; i++) { s += ((to - v) * stiff - s * damp) * dt / 4; v += s * dt / 4; }
}

struct Colour { int16_t r, g, b; };
static Colour tint(Tone t) {
  return t == Tone::Busy ? Colour{26, 108, 255} : t == Tone::Ask ? Colour{255, 122, 6} : t == Tone::Good ? Colour{26, 196, 100}
       : t == Tone::Bad ? Colour{255, 40, 44} : Colour{118, 78, 255};
}
static Colour bright(Tone t) {
  return t == Tone::Ask ? Colour{255, 156, 0} : t == Tone::Good ? Colour{60, 240, 130} : t == Tone::Bad ? Colour{255, 70, 64} : tint(t);
}

void Glass::begin(bool highByteFirst, const char*) {
  swap_ = highByteFirst;
  memset(words_, 0, sizeof words_); memset(cells_, 0, sizeof cells_);
  for (int i = 0; i < TALL; i++) line_[i] = words_[i];
  auto level = [](int i, float size, int most) { return std::clamp(int((i - 8) / size + .5f), 0, most); };
  for (int i = 0; i < 400; i++) {
    uint16_t g = uint16_t(level(i, 4.048f, 63) << 5);
    green_[i] = highByteFirst ? uint16_t(g << 8 | g >> 8) : g;
    redBlue_[i] = uint8_t(level(i, 8.226f, 31) << 3);
  }
  for (int i = 0; i < 52; i++) shine_[i] = uint8_t(255 * sine(i / 51.f * 3.14159f));
}

// ---- Words

static uint32_t next(const std::string& s, size_t& i) {  // reads UTF-8, never past the end
  uint8_t c = s[i++];
  if (c < 0x80) return c;
  int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (!extra) return 0xFFFD;
  uint32_t cp = c & (0x3F >> extra);
  while (extra-- && i < s.size() && (uint8_t(s[i]) & 0xC0) == 0x80) cp = cp << 6 | (s[i++] & 0x3F);
  return cp;
}
static const Glyph* find(const Face& f, uint32_t cp) {
  const Glyph* end = f.glyphs + f.count;
  const Glyph* g = std::lower_bound(f.glyphs, end, cp, [](const Glyph& a, uint32_t c) { return a.cp < c; });
  return g != end && g->cp == cp ? g : nullptr;
}
static bool has(const Face& f, const std::string& s) {
  for (size_t i = 0; i < s.size();) if (!find(f, next(s, i))) return false;
  return true;
}
static float width(const Face& f, const std::string& s) {
  int w = 0;
  for (size_t i = 0; i < s.size();) if (const Glyph* g = find(f, next(s, i))) w += g->advance;
  return w / 4.f;
}
static std::string fit(const Face& f, const std::string& s, float room) {
  if (width(f, s) <= room) return s;
  int left = int(room * 4) - find(f, 0x2026)->advance;
  size_t keep = 0;
  for (size_t i = 0; i < s.size();) {
    if (const Glyph* g = find(f, next(s, i))) left -= g->advance;
    if (left < 0) break;
    keep = i;
  }
  while (keep && s[keep - 1] == ' ') keep--;
  return s.substr(0, keep) + "\u2026";
}
// The first of these faces that has every letter and room for them all, or else the last
static const Face& choose(std::initializer_list<const Face*> faces, const std::string& s, float room) {
  for (const Face* f : faces) if (has(*f, s) && width(*f, s) <= room) return *f;
  return **(faces.end() - 1);
}

void Glass::put(const Face& f, uint32_t cp, float x, float y, float alpha, int body) {
  const Glyph* g = find(f, cp);
  if (!g || !g->w || new_.size() >= 160) return;
  // Whole pixels at rest, so still words are sharp
  new_.push_back({g, f.data + g->offset, int16_t((lroundf(x) + g->x) * 16), int16_t(lroundf((y + g->y) * 16)), uint8_t(255 * alpha), int8_t(body), 0, 0, 0, false, 255, 0});
  const Tail* t = std::lower_bound(f.tails, f.tails + f.tailCount, cp, [](const Tail& a, uint32_t c) { return a.cp < c; });
  if (t != f.tails + f.tailCount && t->cp == cp) { new_.back().join = t->row; new_.back().rest = t->rest; }
}
void Glass::text(const Face& f, const std::string& s, float x, float y, float align, float alpha, int body) {
  x -= width(f, s) * align;
  for (size_t i = 0; i < s.size();) {
    uint32_t cp = next(s, i);
    put(f, cp, x, y, alpha, body);
    if (const Glyph* g = find(f, cp)) x += g->advance / 4.f;
  }
}
void Glass::number(int slot, const Face& f, const std::string& s, float x, float y, float align, int size, int body, Millis now) {
  Roll& r = rolls_[slot];
  if (r.is.empty()) r = {s, s, now - 1000};
  if (r.is != s) r = {s, r.is, now};
  float digit = find(f, '0')->advance * .245f, total = 0, t = std::min((now - r.at) / 450.f, 1.f), e = 1 - (1 - t) * (1 - t) * (1 - t);
  auto wide = [&](char c) { const Glyph* g = find(f, uint8_t(c)); return c >= '0' && c <= '9' ? digit : g ? g->advance / 4.f : 0; };
  auto middle = [&](char c, float mid, float up, float alpha) { const Glyph* g = find(f, uint8_t(c)); if (g) put(f, uint8_t(c), mid - g->advance / 8.f, up, alpha, body); };
  for (char c : s) total += wide(c);
  x -= total * align;
  r.still = t < 1 ? 0 : r.still + 1;
  if (r.still < 3) {
    digits_[rolling_] = {std::max(int(x) - 8, 0) & ~7, std::min(int(x + total) + 16, N) & ~7};
    const Glyph* tall = find(f, '0');
    digitsTop_[rolling_] = int(y) + tall->y - size / 2 - 3; digitsEnd_[rolling_++] = int(y) + tall->y + tall->h + size / 2 + 3;
  }
  for (size_t i = 0; i < s.size(); i++) {  // digits that change roll upwards
    char was = r.was.size() == s.size() ? r.was[i] : s[i];
    float mid = x + wide(s[i]) / 2;
    if (was == s[i] || t >= 1) middle(s[i], mid, y, 1);
    else {
      middle(was, mid, y - size * .5f * e, std::max(1 - e * 1.6f, 0.f));
      middle(s[i], mid, y + size * .5f * (1 - e), std::clamp(e * 1.6f - .6f, 0.f, 1.f));
    }
    x += wide(s[i]);
  }
}

// ---- Where things go

struct Row { float y, h; };
static Row row(int n, int i) {  // two get tall rows, four get slim ones
  static const int H[] = {88, 88, 88, 60, 45}, GAP[] = {0, 0, 8, 6, 5};
  n = std::min(n, 4);
  return {135 - (n * H[n] + (n - 1) * GAP[n]) / 2.f + i * (H[n] + GAP[n]) + H[n] / 2.f, float(H[n])};
}
struct Place { float x, y; };
static Place small_(int n, int i) {  // the other sessions, under an alert
  n = std::min(n, 5);
  return {120 + (i - (n - 1) / 2.f) * std::min(46.f, 200.f / n), 213};
}
static bool several(const std::string& s) { return s.find('\n') != std::string::npos; }

void Glass::write(const Show& s, Millis now) {
  new_.clear();
  rolling_ = 0;
  int n = int(s.cards.size());
  auto mark = [&](const Face& f, Icon i, float x, float y, int body) { put(f, uint32_t(i), x, y, 1, body); };
  if (s.layout == Show::Layout::Message) {
    int lines = 1 + int(std::count(s.note.begin(), s.note.end(), '\n'));
    float y = lines > 1 ? 118 - lines * 13 : 134;
    text(choose({&hero, &title, &name, &::ms::glass::text}, s.title, 230), s.title, 120, y, .5f, 1, -1);
    y += lines > 1 ? 40 : 42;
    for (size_t at = 0; at <= s.note.size(); y += 27) {
      size_t end = std::min(s.note.find('\n', at), s.note.size());
      std::string line = s.note.substr(at, end - at);
      const Face& f = choose({&small, &::ms::glass::text}, line, 230);
      text(f, fit(f, line, 230), 120, y, .5f, .9f, -1);
      at = end + 1;
    }
  } else if (s.layout == Show::Layout::One) {
    const Card& c = s.cards[0];
    const Face& f = choose({&name, &::ms::glass::text}, c.name, 200);
    text(f, fit(f, c.name, 200), 120, 48, .5f, 1, -1);
    bool longer = c.number.size() > 5 || !has(huge, c.number);
    number(0, longer ? big : huge, c.number, 120, 151, .5f, longer ? 60 : 88, -1, now);
    text(small, c.note, 120, 208, .5f, .92f, -1);
  } else if (s.layout == Show::Layout::Alert) {
    const Card& c = s.cards[0];
    float y = n == 1 ? 120 : 97;
    mark(icon_l, c.icon, 120, y - 42, 0);
    text(choose({&title, &name, &::ms::glass::text}, c.title, 214), c.title, 120, y + 24, .5f, 1, 0);
    const Face& f = choose({&name, &::ms::glass::text}, c.name, 190);
    text(f, fit(f, c.name, 190), 120, y + 56, .5f, 1, 0);
    for (int i = 0; i < std::min(n - 1, 5); i++) {
      Place p = small_(n - 1, i);
      if (i == 4 && n > 6) text(small, "+" + std::to_string(n - 5), p.x, p.y + 6, .5f, 1, i + 1);
      else mark(icon_xs, s.cards[i + 1].icon, p.x, p.y, i + 1);
    }
  } else {
    text(small, s.count, 120, 25, .5f, .9f, -1);
    for (int i = 0; i < std::min(n, 4); i++) {
      Row p = row(n, i);
      if (n > 4 && i == 3) { text(::ms::glass::text, std::to_string(n - 3) + " more", 120, p.y + 7, .5f, 1, i); break; }
      const Card& c = s.cards[i];
      bool slim = p.h < 50, tall = p.h > 70;
      const Face& digits = tall ? name : ::ms::glass::text;
      mark(tall ? icon_m : icon_s, c.icon, 29, p.y, i);
      std::string widest = c.number;  // so that a name's ending stays put while the seconds change
      for (char& d : widest) if (d >= '0' && d <= '9') d = '0';
      float room = 173 - (c.number.empty() ? 0 : width(digits, widest) + 10);
      if (!c.number.empty()) number(i, digits, c.number, 224, p.y + (tall ? 8 : 7), 1, tall ? 23 : 20, i, now);
      const Face& f = tall ? choose({&name, &::ms::glass::text}, c.name, room) : ::ms::glass::text;
      text(f, fit(f, c.name, room), 49, p.y + (slim ? 7 : tall ? -6 : -4), 0, 1, i);
      if (!slim) text(small, c.brief, 49, p.y + (tall ? 23 : 18), 0, .88f, i);
    }
  }
}

void Glass::arrange(const Show& s, Millis now) {
  int n = int(s.cards.size()), used = 0;
  auto set = [&](float x, float y, float w, float h, float tint_, Colour c, float lit = 0) {
    Body& b = bodies_[used++];
    b.x.to = x; b.y.to = y; b.w.to = w; b.h.to = h; b.a.to = 1; b.tint.to = tint_; b.lit.to = lit;
    b.r.to = c.r; b.g.to = c.g; b.b.to = c.b;
  };
  bool calm = s.layout == Show::Layout::Message, free = calm || s.layout == Show::Layout::One;
  if (free) {
    if (!several(s.note)) {  // one drop drifting over the words, and a small one behind it
      float q = calm ? .35f : .8f, wob = wave(now, 1.3f) * 3;
      Colour c = tint(calm ? Tone::Calm : Tone::Busy);
      set(120 + wave(now, q) * 66, 112 + wave(now, q * 2) * 17, 40 + wob, 40 - wob, 0, c);
      set(120 + wave(now, q, -.8f) * 66, 112 + wave(now, q * 2, -1.6f) * 17, 15, 15, 0, c);
    }
  } else if (s.layout == Show::Layout::Alert) {
    float q = s.pulse.ring, push = 5 * (q >= 0 && q < .22f ? sine(q / .22f * 3.14159f) * .5f : s.pulse.fill);
    set(120, n == 1 ? 120 : 97, 110 + push, (n == 1 ? 100 : 87) + push, 1, tint(s.cards[0].tone), 1);
    for (int i = 0; i < std::min(n - 1, 5); i++) {
      Place p = small_(n - 1, i);
      set(p.x, p.y + wave(now, 1.5f, i) * 1.2f, 19, 19, 1, tint(s.cards[i + 1].tone));
    }
  } else for (int i = 0; i < std::min(n, 4); i++) {
    Row p = row(n, i);
    bool rest = n > 4 && i == 3;
    float breathe = s.cards[i].tone == Tone::Ask ? wave(now, 2.4f) * 1.5f : 0;
    set(120, p.y, 112 + breathe, p.h / 2, rest ? .35f : 1, tint(rest ? Tone::Calm : s.cards[i].tone));
  }
  for (int i = used; i < BODIES; i++) {  // the rest melt into their neighbour
    Body &b = bodies_[i], &to = bodies_[std::max(used - 1, 0)];
    b.x.to = to.x.to; b.y.to = to.y.to; b.w.to = b.h.to = 6; b.a.to = 0;
  }
  melt_.to = free ? 28 : 3;
}

void Glass::lampsFor(const Show& s, Millis now) {  // the light behind takes the colours of what is on screen
  bool calm = s.layout == Show::Layout::Message, one = s.layout == Show::Layout::One, list = s.layout == Show::Layout::List;
  int n = int(s.cards.size()), colours = std::min(n, 4);
  for (int i = 0; i < LAMPS; i++) {
    Lamp& l = lamps_[i];
    bool ambient = calm ? i > 1 : i == 3 || i >= colours;
    float spin = one ? 60 : 16, side = i % 2 ? 1 : -1, y = list ? row(n, std::min(i, colours - 1)).y : i ? 205 : 70;
    Colour c = calm ? (i ? Colour{60, 44, 200} : tint(Tone::Calm)) : tint(s.cards[std::min(i, colours - 1)].tone);
    if (ambient && i) c = {104, 56, 255};
    l.x.to = 120 + side * 62 + wave(now, .9f, i * 2) * spin;
    l.y.to = y + wave(now, .9f, i * 2 + 1.5708f) * spin * .7f;
    l.size.to = list ? 112 : 150;
    l.power.to = calm ? (i < 2 ? .75f - i * .2f : 0) : ambient ? (one ? .5f : .16f) : list || one ? .62f : i ? .3f : 1;
    l.r.to = c.r; l.g.to = c.g; l.b.to = c.b;
  }
}

static uint32_t mark(uint32_t h, const std::string& s) {
  for (char c : s) h = (h ^ uint8_t(c)) * 16777619u;
  return (h ^ 255) * 16777619u;
}

void Glass::frame(const Show& s, Millis now) {
  float dt = last_ < 0 ? 0 : std::clamp<Millis>(now - last_, 0, 100) / 1000.f;
  bool paused = now - last_ > 200;  // far longer than any picture takes, so that drawing it all can't itself be the cause
  last_ = now;

  // Has anything changed that should move?
  bool list = s.layout == Show::Layout::List, one = s.layout == Show::Layout::One;
  uint32_t who = 2166136261u + int(s.layout);
  for (const Card& c : s.cards) who = mark(who, c.name);
  uint32_t shape = mark(mark(who, s.title), s.note);
  for (const Card& c : s.cards) shape = mark(shape * 31 + int(c.tone), one ? c.note : list ? c.brief : c.title);
  if (who != who_) { who_ = who; melt_.v = 30; melt_.s = 0; stir_ = 1; }
  float gone = smoothf((now - changed_) / 220.f), come = smoothf((now - changed_ - 100) / 400.f);
  if (shape != shape_) {
    shape_ = shape;
    if (gone < 1) for (Ink& i : old_) i.alpha = uint8_t(i.alpha * (1 - gone)); else old_.clear();
    for (Ink& i : new_) if (old_.size() < 160) { i.alpha = uint8_t(i.alpha * come); old_.push_back(i); }
    changed_ = now;
    gone = come = 0;
    for (Roll& r : rolls_) r.is.clear();
  }
  arrange(s, now);
  lampsFor(s, now);
  write(s, now);
  stir_ *= expf(-dt * 2.6f);
  melt_.step(dt, 16, 8);
  for (Body& b : bodies_) {
    for (Spring* p : {&b.x, &b.y, &b.w, &b.h}) p->step(dt, 46, 9);
    for (Spring* p : {&b.a, &b.tint, &b.lit}) p->step(dt, 70, 15);
    for (Spring* p : {&b.r, &b.g, &b.b}) p->step(dt, 190, 27);
  }
  for (Lamp& l : lamps_) for (Spring* p : {&l.x, &l.y, &l.size, &l.power, &l.r, &l.g, &l.b}) p->step(dt, 24, 9);

  // From here on, whole numbers
  count_ = 0;
  for (const Body& b : bodies_) if (b.a.v > .06f) {
    Shape& p = shapes_[count_++];
    float a = std::min(b.a.v, 1.f), w = std::max(1.f, b.w.v * a), h = std::max(1.f, b.h.v * a), t = std::clamp(b.tint.v, 0.f, 1.f);
    p.x = int(b.x.v * 64); p.y = int(b.y.v * 64); p.w = int(w * 64); p.h = int(h * 64);
    p.r = int(std::min({w, h, 30 + (1 - t) * 40}) * 64);
    p.tint = int(t * 256); p.lit = int(std::clamp(b.lit.v, 0.f, 1.f) * 256);
    p.c[0] = int(b.r.v); p.c[1] = int(b.g.v); p.c[2] = int(b.b.v);
  }
  int shape_i = 0;
  for (int i = 0; i < BODIES; i++) {
    const Body& b = bodies_[i];
    if (b.a.v <= .06f) continue;
    const float is[8] = {b.x.v, b.y.v, b.w.v, b.h.v, b.a.v * 40, b.lit.v * 40, b.tint.v * 40, (b.r.v + b.g.v) * .1f};
    bool moved = false;
    for (int j = 0; j < 8; j++) moved |= fabsf(is[j] - before_[i][j]) > .05f;
    if (moved) memcpy(before_[i], is, sizeof is);
    moved_[shape_i++] = moved;
  }
  k_ = std::max(64, int(melt_.v * 64));
  ik_ = (128 << 16) / k_;
  if (s.layout == Show::Layout::Alert) { Colour c = bright(s.cards[0].tone); hot_[0] = c.r; hot_[1] = c.g; hot_[2] = c.b; }
  fill_ = int(s.pulse.fill * 256);
  reach_ = int((s.pulse.fill * 128 - 10) * 64);
  power_ = int(256 * (s.pulse.gentle ? Pulse::SOFT : 1));
  ring_ = -1;
  if (s.pulse.ring >= 0) {
    ring_ = int(s.pulse.ring * 86 * 64);
    ringWidth_ = int(262144 / (7 + s.pulse.ring * 20));
    float left = std::max(1 - s.pulse.ring, 0.f), root = sqrtf(left);  // together, close to left to the power of 1.4
    ringPower_ = int(256 * left * (.6f * root + .4f * sqrtf(root)) * (s.pulse.gentle ? .45f : .9f));
  }
  bool rushed = settling_ || flood_;
  flood_ = fill_ != fillBefore_;
  fillBefore_ = fill_;
  settling_ = stir_ > .06f || gone < 1 || come < 1;
  tidy_ = paused || (rushed && !settling_ && !flood_);
  frame_++;
  gridRow_ = -1;
  base_ = -9999;
  if (frame_ % 2 || paused || settling_ || flood_) fillLight(s.layout == Show::Layout::Message);  // the light is slow

  // The words ride on their glass, and ripple like a reflection whenever something moves
  float amp = stir_ * 5 + (s.layout == Show::Layout::Message || one ? 1.1f : 0);
  wavy_ = amp > .04f;
  amp_ = wavy_ ? int(amp) + 1 : 0;
  int ax = int(amp * 16), ay = int(amp * .8f * 16);
  uint32_t px = uint32_t(int(now % 2027) * 65536 / 2027), py = uint32_t(int(now % 2417) * 65536 / 2417);
  auto turn = [&](uint32_t a) { int i = a >> 8 & 255; return TURN.v[i] + ((TURN.v[i + 1] - TURN.v[i]) * int(a & 255) >> 8); };
  if (wavy_) for (int i = 0; i < N; i++, px += 542, py += 428) { rowShift_[i] = int8_t(-(turn(px) * ax >> 14)); columnShift_[i] = int8_t(-(turn(py) * ay >> 14)); }
  ink_.clear();
  if (gone < 1) for (Ink i : old_) {
    i.alpha = uint8_t(i.alpha * (1 - gone)); i.y -= int16_t(gone * 144);
    if (i.alpha) ink_.push_back(i);
  }
  if (come > 0) for (Ink i : new_) {
    i.alpha = uint8_t(i.alpha * come); i.y += int16_t((1 - come) * 144);
    if (i.body >= 0) {
      const Body& b = bodies_[i.body];
      i.x += int16_t(std::clamp(b.x.v - b.x.to, -8.f, 8.f) * 16); i.y += int16_t(std::clamp(b.y.v - b.y.to, -8.f, 8.f) * 16);
    }
    if (i.alpha) ink_.push_back(i);
  }
  memset(inkFrom_, N / 8, sizeof inkFrom_); memset(inkTo_, 0, sizeof inkTo_);
  if (wavy_) for (const Ink& i : ink_) {
    int x = i.x >> 4, y = i.y >> 4;
    uint8_t from = uint8_t(std::clamp((x - 12) >> 3, 0, N / 8)), to = uint8_t(std::clamp((x + i.g->w + 19) >> 3, 0, N / 8));
    for (int k = std::max((y - 12) >> 3, 0), end = std::min((y + i.g->h + 12) >> 3, N / ROWS - 1); k <= end; k++) { inkFrom_[k] = std::min(inkFrom_[k], from); inkTo_[k] = std::max(inkTo_[k], to); }
  }
}

}  // namespace glass
}  // namespace ms
