// Draws every kind of picture twice, once in full and once only where it changed, and compares. Run by test_glass.py.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include "claude.h"
#include "glass.h"
using namespace ms;
struct Nowhere : Platform {
  std::string load(const char*) override { return ""; }
  bool save(const char*, const std::string&) override { return true; }
  void random(uint8_t*, size_t) override {}
  int minuteOfDay() override { return -1; }
  std::string id() override { return "a"; }
  std::string address() override { return ""; }
};
int main(int argc, char** argv) {
  int seed = argc > 1 ? atoi(argv[1]) : 5;
  static const char* NAMES[] = {"deskglance", "caf\u00e9", "a-very-long-project-name-that-cannot-fit", "\xff\xfe broken", "x", "\u65e5\u672c", "home assistant"};
  Nowhere nowhere;
  auto claude = std::make_unique<Claude>();
  claude->begin(nowhere);
  auto a = std::make_unique<glass::Glass>(), b = std::make_unique<glass::Glass>();
  a->begin(false); b->begin(false);
  static uint16_t whole[240 * 240], parts[240 * 240], rows[240 * glass::Glass::ROWS + 1];
  Millis t = 10000000;
  srand(unsigned(seed));
  double worst = 0; long drawn = 0, frames = 0; int stale = 0, stuck = 0, before = 0;
  static uint8_t age[240 * 240];  // for how many pictures each pixel has been wrong. Everything is redrawn at least every third one
  for (int f = 0; f < 6000; f++) {
    t += seed % 2 ? (f % 97 == 0 ? 400 : 50) : 20 + rand() % (rand() % 8 ? 60 : 900);  // steady with a few slow frames, or all over the place
    if (rand() % 45 == 0) {
      static const char* EVENTS[] = {"prompt", "prompt", "tool", "approval", "approval", "batch_done", "finished", "error", "stopped", "ended", "ended"};
      JsonDocument m;
      int who = rand() % (seed % 3 ? 7 : 20); char id[2] = {char('a' + who), 0};
      m["event"] = EVENTS[rand() % 11]; m["at"] = t; m["session"] = id; m["turn"] = "t" + std::to_string(f); m["project"] = NAMES[who % 7]; m["activity"] = "command"; m["error"] = "rate_limit";
      claude->message({"1", "Laptop", "", ""}, m.as<JsonObjectConst>(), t);
    }
    claude->update(t);
    Show s = claude->show();
    if (s.occasion == Show::Occasion::Idle) s.note = f % 4000 < 2000 ? "2 computers connected" : "On your phone, join\nDeskGlance-4F2A\nthen open\n192.168.4.1";
    if (argc > 2) { printf("%d\n", f); fflush(stdout); }
    a->frame(s, t); b->frame(s, t);
    for (int top = 0; top < 240; top += glass::Glass::ROWS) {
      a->draw(whole + top * 240, top, true);
      rows[240 * glass::Glass::ROWS] = 0xBEEF;
      auto p = b->draw(rows, top, f == 0);
      if (rows[240 * glass::Glass::ROWS] != 0xBEEF || p.from < 0 || p.to > 240 || p.from > p.to) { puts("wrote outside its rows"); return 1; }
      const uint16_t* c = rows;
      if (p.to > p.from) for (int y = top; y < top + glass::Glass::ROWS; y++) for (int x = p.from; x < p.to; x++) parts[y * 240 + x] = *c++;
      drawn += p.to - p.from;
    }
    frames++;
    int far = 0;  // pixels that are clearly wrong, not just light that will catch up in a moment
    for (int i = 0; i < 240 * 240; i++) {
      int d = abs((whole[i] >> 11) - (parts[i] >> 11)) * 2 + abs((whole[i] >> 5 & 63) - (parts[i] >> 5 & 63)) + abs((whole[i] & 31) - (parts[i] & 31)) * 2;
      far += d > 24;
      age[i] = d > 24 ? age[i] + 1 : 0;
      stuck += age[i] == 4;
    }
    if (far > worst) worst = far;
    // Slowly rippling letters are up to two pictures behind, by less than a pixel. After a long gap that can be many pixels, but for one picture only
    stale += far > 600 && before > 600;
    before = far;
  }
  printf("%d frames, %.0f%% redrawn on average, most wrong pixels %.0f, frames with over 600 wrong twice running %d, pixels left behind %d\n", int(frames), drawn * 100.0 / (frames * 240 * 30), worst, stale, stuck);
  return stale + stuck > 0;
}
