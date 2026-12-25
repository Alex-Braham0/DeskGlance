// Decides what the Desktop shows at one moment. The approved mock-up is firmware/tools/desktop_mockup.html.
#include "desktop.h"
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace ms {
namespace desktop {

constexpr uint32_t INK = 0x101018, WHITE = 0xffffff, BLUE = 0x1c46c0;
constexpr Millis OPEN = 260;  // for a window to fly open or shut
constexpr float PI = 3.14159265f;

static float clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float smooth(float t) { t = clamp(t); return t * t * (3 - 2 * t); }
static float back(float t) { t = clamp(t) - 1; return 1 + 2.4f * t * t * t + 1.4f * t * t; }  // goes a little too far, then settles
static int nearest(float v) { return int(floorf(v + .5f)); }
static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float chance(int a, int b = 0) {  // always the same for the same numbers
  uint32_t h = uint32_t(a) * 374761393u + uint32_t(b) * 668265263u;
  h = (h ^ h >> 13) * 1274126177u;
  return float((h ^ h >> 16) >> 8) / 16777216;
}

// --- Words. The dot font has plain letters only, so é becomes e, and other alphabets become ?
static const char PLAIN[] = "AAAAAAACEEEEIIIIDNOOOOOx0UUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuytyAaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
static std::string plain(const std::string& in) {
  std::string out;
  for (size_t i = 0; i < in.size();) {
    uint8_t c = uint8_t(in[i++]);
    if (c < 0x80) { out += c >= ' ' && c <= 'z' ? char(c) : c < ' ' ? ' ' : '-'; continue; }
    uint32_t cp = c & (c >= 0xf0 ? 7 : c >= 0xe0 ? 15 : 31);
    while (i < in.size() && (uint8_t(in[i]) & 0xc0) == 0x80) cp = cp << 6 | (uint8_t(in[i++]) & 63);
    out += cp >= 0xc0 && cp < 0xc0 + sizeof PLAIN - 1 ? PLAIN[cp - 0xc0] : cp == 0x2013 || cp == 0x2014 ? '-' : cp == 0x2018 || cp == 0x2019 ? '\'' : '?';
  }
  return out;
}
static int columns(char c) { return LETTERS[c - ' ' + 1] - LETTERS[c - ' ']; }
int width(const std::string& s, int size) {
  int w = -1;
  for (char c : s) w += columns(c) + 1;
  return w * size;
}
static std::string fitted(std::string s, int size, int room) {
  while (room > 0 && s.size() > 2 && width(s, size) > room) {
    while (!s.empty() && s.back() == '.') s.pop_back();
    if (!s.empty()) s.pop_back();
    s += "..";
  }
  return s;
}
static int wrap(const std::string& in, int size, int room, std::string* lines, int most) {
  int n = 0;
  for (size_t at = 0; at < in.size() && n < most;) {
    size_t end = std::min(in.find('\n', at), in.size());
    std::string from = plain(in.substr(at, end - at)), line;
    for (size_t i = 0; i < from.size() && n < most;) {
      size_t space = std::min(from.find(' ', i), from.size());
      std::string word = from.substr(i, space - i), longer = line.empty() ? word : line + " " + word;
      if (!line.empty() && width(longer, size) > room) { lines[n++] = line; line = word; }
      else line = longer;
      i = space + 1;
    }
    if (n < most) lines[n++] = line;
    at = end + 1;
  }
  return n;
}

// --- Steps
uint16_t Desktop::color(uint32_t c) const {
  uint16_t v = uint16_t((c >> 8 & 0xf800) | (c >> 5 & 0x7e0) | (c >> 3 & 0x1f));
  return swap_ ? uint16_t(v << 8 | v >> 8) : v;
}
Desktop::Step* Desktop::add(Kind k, int x, int y, int w, int h, uint16_t c, int a, int b) {
  if (now_->count == STEPS || w <= 0 || h <= 0 || x >= N || y >= N || x + w <= 0 || y + h <= 0) return nullptr;
  Step* s = &now_->steps[now_->count++];
  *s = {int16_t(x), int16_t(y), int16_t(w), int16_t(h), c, 0, k, uint8_t(a), uint8_t(b), 0};
  return s;
}
void Desktop::rect(float x, float y, float w, float h, uint32_t rgb) { add(Box, nearest(x), nearest(y), nearest(w), nearest(h), color(rgb)); }
void Desktop::frameBox(Rect r, uint32_t rgb, int t) {
  uint16_t c = color(rgb);
  add(Box, r.x, r.y, r.w, t, c);
  add(Box, r.x, r.y + r.h - t, r.w, t, c);
  add(Box, r.x, r.y + t, t, r.h - 2 * t, c);
  add(Box, r.x + r.w - t, r.y + t, t, r.h - 2 * t, c);
}
int Desktop::say(const std::string& s) {
  int at = now_->used, n = int(s.size()) + 1;
  if (at + n > WORDS) return -1;
  memcpy(now_->words + at, s.c_str(), size_t(n));
  now_->used += n;
  return at;
}
void Desktop::text(const std::string& in, int x, int y, int z, uint32_t rgb, At at, int fit) {
  std::string s = fitted(plain(in), z, fit);
  int w = width(s, z);
  if (s.empty()) return;
  x = at == Middle ? nearest(x - w / 2.f) : at == Right ? x - w : x;
  int words = say(s);
  Step* p = words < 0 ? nullptr : add(Words, x, y, w, 8 * z, color(rgb), z);
  if (p) p->words = uint16_t(words);
}
void Desktop::window(int x, int y, int w, int h, const std::string& title, Tone tone) {
  int words = say(fitted(plain(title), 2, w - 40));
  Step* p = words < 0 ? nullptr : add(Window, x, y, w, h, 0, int(tone));
  if (p) p->words = uint16_t(words);
}
void Desktop::picture(int n, int x, int y) { const Place& p = PLACES[n]; add(Pic, x + p.x, y + p.y, p.w, p.h, 0, n); }
void Desktop::sign(Tone t, int size, int x, int y) {
  static const uint8_t FIRST[] = {PCalmLarge, PMonitorBar, PAskLarge, PGoodLarge, PBadLarge};
  if (t == Tone::Busy) picture(PMonitorBar, x, y - 1);
  else picture(FIRST[int(t)] + size, x, y);
}
void Desktop::small(const Card& c, int size, int x, int y, Millis t) {  // size: 1 for two sessions, 2 in the list
  if (c.tone != Tone::Busy) return sign(c.tone, size, x, y);
  bool two = size == 1;
  int r = two ? 21 : 12;
  switch (c.act) {
    case Act::Edit: return picture((two ? PEditTwo : PEditList) + t / 200 % 6, x, y);
    case Act::Read: return picture((two ? PReadTwo : PReadList) + t * 3 / 1000 % 4, x, y);
    case Act::Command: return picture((two ? PCommandTwo : PCommandList) + t / 500 % 2, x, y);
    case Act::Helper: return picture((two ? PHelperTwo : PHelperList) + t / 500 % 2, x, y);
    case Act::Tool: return picture((two ? PCogTwo : PCogList) + t / 125 % 8, x, y);
    case Act::Web: add(World, x - r, y - r, 2 * r, 2 * r, 0, r, t * 12 / 1000 % 120); return;
    case Act::Think: add(Sand, x - r, y - r, 2 * r + 1, 2 * r + 1, 0, r, t % 3000 * 128 / 3000); return;
  }
}
void Desktop::sky() { add(Sky, 0, 0, N, 212, 0, skyFor_ / 500 % 120); }
void Desktop::taskbar(const std::string& label, const Card* const* cards, int count) {
  add(Raised, -2, 212, 244, 30);
  if (!count) {
    add(Raised, 4, 216, 30, 21);
    picture(PStar, 19, 226);
    return text(label, 44, 220, 2, INK, Left, 190);
  }
  int w = count > 1 ? 115 : 170;
  for (int i = 0; i < count && i < 2; i++) {
    int x = 4 + i * 117;
    add(Raised, x, 216, w, 21);
    if (i && count > 2) { text(std::to_string(count - 1) + " more", x + w / 2, 219, 2, INK, Middle); break; }
    sign(cards[i]->tone, 3, x + 14, 226);
    text(cards[i]->name, x + 27, 219, 2, INK, Left, w - 33);
  }
}
void Desktop::zoom(Rect a, Rect b, float p) {  // outlines flying from one place to another
  for (int k = 0; k < 4; k++) {
    float e = smooth(p * 1.35f - k * .11f);
    Rect r{nearest(mix(a.x, b.x, e)), nearest(mix(a.y, b.y, e)), nearest(mix(a.w, b.w, e)), nearest(mix(a.h, b.h, e))};
    frameBox(r, INK, 3);
    frameBox({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, WHITE, 1);
  }
}

// --- Screens
void Desktop::message(const Show& s, Millis ms) {
  sky();
  if (!s.cards.empty()) {  // about one session, such as "Stopped"
    taskbar(s.count);
    window(8, 44, 224, 122, s.cards[0].name, s.cards[0].tone);
    sign(s.cards[0].tone, 0, 42, 112);
    return text(s.title, 76, 101, 3, INK, Left, 150);
  }
  if (s.occasion != Show::Occasion::Idle) {
    std::string lines[6];
    int n = wrap(s.note, 2, 208, lines, 6), h = 44 + std::max(n, 1) * 21, y = (212 - h) / 2;
    taskbar(owner_);
    window(4, y, 232, h, s.title, Tone::Busy);
    for (int i = 0; i < n; i++) text(lines[i], 120, y + 37 + i * 21, 2, INK, Middle, 220);
    return;
  }
  int n = s.computers;
  if (n > 0) {
    taskbar(s.brief);
    int many = std::min(n, 4);
    for (int i = 0; i < many; i++) {
      if (ms < i * 120 + 100) continue;
      int x = nearest(120 + (i - (many - 1) / 2.f) * 56);
      picture(PMonitorDark, x, 34);
      for (int q = 0; q < 5; q++) {  // a starfield screen saver
        float z = fmodf(int(ms / 125) / 16.f + q / 5.f, 1), a = q * 2.4f + i;
        rect(x + cosf(a) * z * 15, 32 + sinf(a) * z * 9, 1 + z * 2, 1 + z * 2, WHITE);
      }
    }
  } else taskbar(owner_);
  window(20, 68, 200, 118, owner_, Tone::Busy);
  std::string lines[2];
  int extra = n > 0 ? 0 : wrap(s.note, 2, 184, lines, 2), y = extra ? 98 : 116;
  text(s.title, 112, y, 5, INK, Middle, 146);
  for (int i = 0; i < extra; i++) text(lines[i], 120, 143 + i * 20, 2, INK, Middle, 190);
  if (ms % 1200 < 600) rect(188, y, 6, 35, INK);
  float a = ms % 12566 / 2000.f;
  picture(PPointer, nearest(182 + 20 * sinf(a)), nearest(174 + 9 * sinf(a * 2)));
}

void Desktop::one(const Show& s, Millis ms) {
  const Card& c = s.cards[0];
  sky();
  taskbar(s.count);
  int y = nearest(6 + (1 - back(ms / 300.f)) * 40);
  window(6, y, 228, 202, c.name, Tone::Busy);
  if (ms < 300) return;
  scene(c.act, ms % 3600000 / 1000.f);
  text(c.number, 120, 102, 5, INK, Middle);
  text(c.note, 120, 148, 2, INK, Middle);
  add(Sunken, 18, 173, 204, 22, color(WHITE));
  for (int i = 0, q = ms * 9 / 1000 % 21; i < 5; i++) if (q >= i && q - i < 16) rect(22 + (q - i) * 12.4f, 177, 10, 14, BLUE);
}
void Desktop::scene(Act act, float t) {  // the moving picture: 204 x 58 at 18, 35
  constexpr int X = 18, Y = 35;
  auto paper = [&](float x, float y, int w, int h) { add(Paper, nearest(x), nearest(y), w, h); };
  switch (act) {
    case Act::Edit: {
      static const uint32_t INKS[] = {0x2858c8, 0x80808a, 0xc04890, 0x20803a};
      add(Sunken, X, Y, 204, 58, color(WHITE));
      int n = int(t / .9f);
      for (int k = 0; k < 4; k++) {
        int q = n - 3 + k, x = X + 10 + (chance(q, 9) > .6f ? 14 : 0);
        float l = (60 + chance(q, 5) * 90) * (k == 3 ? t / .9f - n : 1);
        rect(x, Y + 10 + k * 12, l, 4, INKS[int(chance(q, 2) * 4)]);
        if (k == 3) picture(PPencil, nearest(x + 3 + l), nearest(Y + 50 - 2 * fabsf(sinf(t * 14))));
      }
      break;
    }
    case Act::Read:
      picture(PFolderOpen, 24, 50);
      picture(PFolderShut, 172, 50);
      for (int k = 0; k < 2; k++) { float p = fmodf(t * .5f + k / 2.f, 1); paper(38 + p * 144, 52 - 60 * p * (1 - p), 18, 22); }
      break;
    case Act::Command: {
      add(Sunken, X, Y, 204, 58, color(0x0a0a10));
      int n = int(t * 3);
      for (int k = 0; k < 4; k++) {
        int q = n - 3 + k;
        if (q < 0) continue;
        bool typed = q % 5 == 0;
        if (typed) text(">", X + 8, Y + 4 + k * 13, 1, 0x50ff80);
        rect(X + 18, Y + 6 + k * 13, 40 + chance(q, 4) * 120, 4, typed ? 0x50ff80 : chance(q, 6) > .85f ? 0xffc02a : 0xa8a8b4);
      }
      break;
    }
    case Act::Web:
      add(World, 92, 36, 56, 56, 0, 28, int(t * 12) % 120);
      for (int k = 0; k < 2; k++) {
        float a = int(t * 14) / 14.f * 1.8f + k * PI, c = cosf(a), s = sinf(a);
        if (s > -.1f || fabsf(c) > .5f) paper(112 + 62 * c, 54 + 13 * s, 16, 20);
      }
      break;
    case Act::Think:
      add(Sand, 93, 37, 55, 55, 0, 27, int(fmodf(t, 3) / 3 * 128));
      for (int k = 0; k < 3; k++) for (int d = -1; d <= 1; d += 2) rect(120 + d * (38 + k * 18) - 4, 60, 8, 8, int(t * 3) % 4 > k ? BLUE : 0xa8a8b2);
      break;
    case Act::Helper:
      picture(PMonitorBig, 120, 60);
      for (int d = -1; d <= 1; d += 2) {
        int x = 94 + d * 72;
        add(Raised, x, 44, 52, 38);
        rect(x + 3, 47, 46, 8, d < 0 ? 0xd9643a : 0x20803a);
        add(Sunken, x + 5, 61, 42, 13, color(WHITE));
        rect(x + 7, 63, 38 * fmodf(t * (.4f + d * .07f), 1), 9, BLUE);
        for (int k = 0; k < 2; k++) { float p = fmodf(t + k / 2.f, 1); if (p < .8f) rect(120 + d * (29 + p * 18) - 2, 58, 4, 4, INK); }
      }
      break;
    case Act::Tool:
      picture(PCogBig + int(t * 9) % 8, 98, 66);
      picture(PCogGold + int(t * 9) % 8, 141, 56);
      break;
  }
}

Desktop::Rect Desktop::place(const Show& s, const std::string& name) const {
  if (s.layout == Show::Layout::One && s.cards[0].name == name) return {6, 6, 228, 202};
  if (s.layout == Show::Layout::List) for (size_t i = 0; i < s.cards.size() && i < 3; i++) if (s.cards[i].name == name) {
    bool two = s.cards.size() == 2;
    int h = two ? 100 : 66;
    return {4 + int(i) * (two ? 18 : 16), 3 + int(i) * (h + 3), two ? 214 : 200, h};
  }
  return {4, 216, 170, 21};
}
void Desktop::list(const Show& s, Millis now) {
  int n = int(s.cards.size());
  bool two = n == 2;
  sky();
  taskbar(n > 3 ? std::to_string(n - 3) + " more" : s.count);
  for (int i = 0; i < n && i < 3; i++) {
    const Card& c = s.cards[size_t(i)];
    Millis age = now - appeared_[i];
    if (age <= 0) continue;
    int h = two ? 100 : 66, w = two ? 214 : 200, x = 4 + i * (two ? 18 : 16), y = nearest(3 + i * (h + 3) + (1 - back(age / 300.f)) * 40);
    Millis t = now - entered_;
    window(x, y, w, h, c.name, c.tone);
    if (two) {
      small(c, 1, x + 34, y + 61, t);
      text(c.brief, x + 66, c.number.empty() ? y + 51 : y + 35, 3, INK, Left, 142);
      text(c.number, x + 66, y + 67, 3, BLUE);
    } else {
      small(c, 2, x + 20, y + 44, t);
      text(c.brief, x + 40, y + 37, 2, INK, Left, w - 54 - (c.number.empty() ? 0 : width(c.number, 2)));
      text(c.number, x + w - 10, y + 37, 2, BLUE, Right);
    }
  }
}

void Desktop::alert(const Show& s, Millis now) {
  static const uint32_t GLOW[] = {0, 0, 0xffb000, 0x4ccc58, 0xf04438};
  const Card& c = s.cards[0];
  const Rect& w = opened_;
  int X = w.x, Y = w.y, W = w.w, H = w.h;
  float a = (now - alertAt_) / 1000.f, b = a - OPEN / 1000.f, f = clamp(s.pulse.fill) * (s.pulse.gentle ? Pulse::SOFT : 1), ring = s.pulse.ring;
  uint32_t glow = GLOW[int(c.tone)];
  // Another one waiting shows behind. The rest go on the taskbar, up to two and a count
  const Card* behind = nullptr;
  const Card* rest[2] = {};
  int others = 0;
  for (size_t i = 1; i < s.cards.size(); i++) {
    if (c.tone == Tone::Ask && !behind && s.cards[i].tone == Tone::Ask) { behind = &s.cards[i]; continue; }
    if (others < 2) rest[others] = &s.cards[i];
    others++;
  }
  auto bar = [&] { taskbar(owner_, rest, others); };
  int level = 0;
  for (int k = 0; k < 16; k++) level += (k + .5f) / 16 < f;
  auto flash = [&] { if (level) add(Dots, 0, 0, N, N, color(glow), level); };
  sky();
  bar();
  if (ring >= 0) for (int k = 0; k < 3; k++) {
    int g = nearest(ring * 62 - k * 9);
    if (g <= 0 || g >= 40) continue;
    uint16_t v = color(k == 1 ? WHITE : glow);
    auto edge = [&](int x, int y, int ww, int hh) { if (y < 212) add(Box, x, y, ww, std::min(hh, 212 - y), v); };
    edge(X - g, Y - g, W + 2 * g, 4);
    edge(X - g, Y + H + g - 4, W + 2 * g, 4);
    edge(X - g, Y - g, 4, H + 2 * g);
    edge(X + W + g - 4, Y - g, 4, H + 2 * g);
  }
  if (behind) {
    window(X + 9, Y - 27, W, H, behind->name, Tone::Calm);
    float p = smooth((now - turnAt_) / 250.f);
    if (p < 1) { window(nearest(X + 9 * (1 - p)), nearest(Y - 27 * (1 - p)), W, H, c.name, c.tone); return flash(); }
  }
  if (c.tone == Tone::Bad) {  // the window that leaves copies of itself behind
    constexpr int COPIES = 24;
    int n = std::min(COPIES, int(b / .03f) + 1);
    for (int k = 0; k < n; k++) {
      float u = float(k) / COPIES, v = 1 - u;
      window(nearest(v * v * v * -150 + 3 * v * v * u * 170 + 3 * v * u * u * 170 + u * u * u * X), nearest(v * v * v * -30 + 3 * v * v * u * -70 + 3 * v * u * u * 210 + u * u * u * Y), W, H, c.name, c.tone);
    }
    bar();
    if (n < COPIES) return flash();
  }
  window(X, Y, W, H, c.name, c.tone);
  flash();
  if (f > .5f) window(X, Y, W, 27, c.name, c.tone);
  if (s.occasion == Show::Occasion::Linked) {
    picture(PMonitorBlue, 52, Y + 56);
    picture(PMonitorGreen, 188, Y + 56);
    for (int k = 0; k < 4; k++) rect(80 + fmodf(a * .6f + k / 4.f, 1) * 74, Y + 51, 7, 7, 0x20803a);
    return text(c.title, 120, Y + 92, 3, INK, Middle);
  }
  int hop = c.tone == Tone::Ask && ring >= 0 ? nearest(5 * sinf(std::min(1.f, ring * 3) * PI)) : 0;
  sign(c.tone, b < .06f ? 3 : b < .13f ? 2 : 0, X + 30, Y + 56 - hop);
  bool bad = c.tone == Tone::Bad;
  text(bad && !c.note.empty() ? "Error" : c.title, X + 56, Y + 45, bad && c.note.empty() ? 2 : 3, INK, Left, W - 62);
  if (c.tone != Tone::Good) {
    std::string lines[2];
    int n = wrap(c.note, 2, W - 28, lines, 2);
    for (int i = 0; i < n; i++) text(lines[i], X + 14, Y + 88 + i * 20, 2, INK, Left, W - 28);
    return;
  }
  bool note = !c.note.empty();
  int y = Y + (note ? 78 : 88), h = note ? 20 : 26;
  add(Sunken, X + 12, y, W - 24, h, color(WHITE));
  for (int i = 0, n = int(clamp(b / .9f) * 16); i < n; i++) rect(X + 16 + i * 12.6f, y + 4, 10, h - 8, 0x2cae42);
  if (note) text(c.note, 120, Y + 105, 2, INK, Middle, W - 24);
  if (b > .9f && !level && now - alertAt_ < 60000) for (int k = 0; k < 14; k++) {  // sparkles
    int r = int(sinf(fmodf(a * .6f + chance(k), 1) * PI) * 6), x = 8 + int(chance(k, 3) * 224), v = k & 1 ? 8 + int(chance(k, 4) * 24) : 177 + int(chance(k, 4) * 26);
    if (r > 0) { rect(x - r, v, r * 2 + 2, 2, WHITE); rect(x, v - r, 2, r * 2 + 2, WHITE); }
  }
}

// --- One moment
void Desktop::begin(bool highByteFirst, const char* owner) { swap_ = highByteFirst; owner_ = owner; }

void Desktop::frame(const Show& s, Millis now) {
  Mode mode = s.cards.empty() || s.layout == Show::Layout::Message ? Mode::Message : s.layout == Show::Layout::One ? Mode::One : s.layout == Show::Layout::List ? Mode::List : Mode::Alert;
  Millis dt = mode_ == Mode::None ? 0 : std::max<Millis>(0, std::min<Millis>(now - last_, 1000));
  last_ = now;
  std::swap(now_, was_);
  now_->count = now_->used = 0;

  if (mode == Mode::Alert) {
    const Card& c = s.cards[0];
    int asking = 0;
    for (const Card& k : s.cards) asking += k.tone == Tone::Ask;
    bool more = c.tone == Tone::Ask && asking > 1;
    if (mode_ != Mode::Alert || tone_ != c.tone || (who_ != c.name && !more)) {
      Show before;  // where its window flies from: only the names in the last list matter
      if (mode_ == Mode::List) { before.layout = Show::Layout::List; for (const std::string& n : shown_) if (!n.empty()) { before.cards.emplace_back(); before.cards.back().name = n; } }
      if (mode_ == Mode::One) { before.layout = Show::Layout::One; before.cards.emplace_back(); before.cards[0].name = shown_[0]; }
      closing_ = place(before, c.name);
      under_ = was_->count;
      alertAt_ = now;
      turnAt_ = now - 1000;
    } else if (who_ != c.name) turnAt_ = now;
    who_ = c.name;
    tone_ = c.tone;
    opened_ = tone_ == Tone::Bad ? Rect{20, 44, 200, 134} : more ? Rect{2, 60, 228, 130} : Rect{4, 40, 232, tone_ == Tone::Ask ? 134 : 128};
    if (now - alertAt_ < OPEN) {  // what was there stays, with outlines flying over it
      const List& l = *was_;
      if (under_) {
        memcpy(now_->words, l.words, size_t(l.used));
        now_->used = l.used;
        for (int i = 0; i < under_; i++) if (l.steps[i].kind != Dots) now_->steps[now_->count++] = l.steps[i];
        under_ = now_->count;
      } else { sky(); taskbar(owner_); under_ = now_->count; }
      zoom(closing_, opened_, float(now - alertAt_) / OPEN);
    } else alert(s, now);
  } else {
    skyFor_ = (skyFor_ + dt) % 60000;  // the sky holds still during an alert
    bool shut = mode_ == Mode::Alert;
    if (mode != mode_ || (mode == Mode::One && shown_[0] != s.cards[0].name)) entered_ = shut ? now - 1000 : now;
    if (shut) { closeAt_ = now; closing_ = place(s, who_); }
    std::string names[3];
    if (mode != Mode::Message) for (size_t i = 0; i < 3 && i < s.cards.size(); i++) names[i] = s.cards[i].name;
    if (mode == Mode::List) for (int i = 0; i < 3; i++) {  // windows that weren't there slide in
      bool known = shut || (mode_ == Mode::List && (names[i] == shown_[0] || names[i] == shown_[1] || names[i] == shown_[2])) || (mode_ == Mode::One && names[i] == shown_[0]);
      if (mode_ != Mode::List || names[i] != shown_[i]) appeared_[i] = known ? now - 1000 : now + (mode_ == Mode::List ? 0 : i * 100);
    }
    for (int i = 0; i < 3; i++) shown_[i] = names[i];
    if (mode == Mode::Message) message(s, now - entered_);
    else if (mode == Mode::One) one(s, now - entered_);
    else list(s, now);
    if (now - closeAt_ < OPEN) zoom(opened_, closing_, float(now - closeAt_) / OPEN);
  }
  mode_ = mode;
  compare();
}

void Desktop::mark(const List& l, int i) {
  const Step& s = l.steps[i];
  int pad = s.kind == Words ? s.a / 2 : 0;  // filled corners reach a little outside the letters
  int x0 = std::max(0, s.x - pad), x1 = std::min(N, s.x + s.w + pad), y0 = std::max<int>(0, s.y), y1 = std::min(N, s.y + s.h);
  for (int k = y0 / ROWS; k * ROWS < y1; k++) {
    if (from_[k] >= to_[k]) { from_[k] = uint8_t(x0); to_[k] = uint8_t(x1); }
    else { from_[k] = uint8_t(std::min<int>(from_[k], x0)); to_[k] = uint8_t(std::max<int>(to_[k], x1)); }
  }
}
void Desktop::compare() {
  memset(from_, 0, sizeof from_);
  memset(to_, 0, sizeof to_);
  const List &a = *was_, &b = *now_;
  auto same = [&](int i, int j) {
    Step p = a.steps[i], q = b.steps[j];
    if (p.kind != q.kind || ((p.kind == Words || p.kind == Window) && strcmp(a.words + p.words, b.words + q.words))) return false;
    p.words = q.words = 0;
    return !memcmp(&p, &q, sizeof p);
  };
  // Steps in the same order in both lists leave the picture alone. The others change it, where they were and where they are
  int i = 0, j = 0;
  while (i < a.count && j < b.count) {
    if (same(i, j)) { i++; j++; continue; }
    int skip = 1, da = 1, db = 1;
    for (; skip < 28; skip++) {  // the nearest place where they agree again
      bool found = false;
      for (int k = 0; k <= skip && !found; k++) if (i + k < a.count && j + skip - k < b.count && same(i + k, j + skip - k)) { da = k; db = skip - k; found = true; }
      if (found) break;
    }
    while (da--) mark(a, i++);
    while (db--) mark(b, j++);
  }
  while (i < a.count) mark(a, i++);
  while (j < b.count) mark(b, j++);
}

}  // namespace desktop
}  // namespace ms
