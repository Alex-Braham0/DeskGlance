// Draws the Desktop design. "same" plays the mock-up's moments and saves them, for test_desktop.py to compare. A number
// plays random sessions, drawing each picture twice, in full and only where it changed, and compares the two.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include "claude.h"
#include "desktop.h"
using namespace ms;
using desktop::Desktop;
struct Nowhere : Platform {
  std::string load(const char*) override { return ""; }
  bool save(const char*, const std::string&) override { return true; }
  void random(uint8_t*, size_t) override {}
  int minuteOfDay() override { return -1; }
  std::string id() override { return "a"; }
  std::string address() override { return ""; }
} nowhere;

static uint16_t whole[240 * 240], parts[240 * 240], rows[240 * Desktop::ROWS + 1];
static void put(Desktop& d, uint16_t* to, bool all, long* drawn = nullptr) {
  for (int top = 0; top < 240; top += Desktop::ROWS) {
    rows[240 * Desktop::ROWS] = 0xBEEF;
    auto p = d.draw(rows, top, all);
    if (rows[240 * Desktop::ROWS] != 0xBEEF || p.from < 0 || p.to > 240 || p.from > p.to) { puts("wrote outside its rows"); exit(1); }
    const uint16_t* c = rows;
    if (p.to > p.from) for (int y = top; y < top + Desktop::ROWS; y++) for (int x = p.from; x < p.to; x++) to[y * 240 + x] = *c++;
    if (drawn) *drawn += p.to - p.from;
  }
}

static int same(const char* file, int n, char** wanted) {  // each: what@seconds, as in the mock-up
  FILE* out = fopen(file, "wb");
  for (int i = 0; i < n; i++) {
    std::string label = wanted[i]; float want = float(atof(label.substr(label.find('@') + 1).c_str())); bool gentle = label.find("Gentle") != std::string::npos; label = label.substr(0, label.find('@'));
    auto claude = std::make_unique<Claude>();
    claude->begin(nowhere);
    JsonDocument s;
    s["keep_minutes"] = 15;  // the mock-up still shows a session that finished over a minute ago
    if (gentle) s["flash"] = "gentle";
    claude->changeSettings(s.as<JsonObjectConst>());
    auto d = std::make_unique<Desktop>();
    d->begin(false, "Claude");
    Millis t = 10000000;
    auto say = [&](const char* name, const char* event, const char* act, Millis ago) {
      JsonDocument m;
      m["event"] = event; m["at"] = t - ago + 1; m["session"] = name; m["turn"] = "t"; m["project"] = name; m["activity"] = act; m["error"] = "rate_limit"; m["question"] = !strcmp(act, "question");
      claude->message({"1", "Studio PC", "", ""}, m.as<JsonObjectConst>(), t - ago);
    };
    auto work = [&](const char* name, const char* act, int s) { say(name, "prompt", "", s * 1000); if (*act) say(name, "tool", act, s * 1000 - 1); };
    static const std::pair<const char*, const char*> ACTS[] = {{"Editing", "edit"}, {"Reading", "read"}, {"Command", "command"}, {"Web", "web"}, {"Thinking", ""}, {"Helper", "helper"}, {"Tool", "tool"}};
    bool isAlert = label == "Needs you" || label == "Two need you" || label == "Finished" || label == "Error";
    for (auto& a : ACTS) if (label == a.first) work("website", a.second, 754);
    if (label == "Stopped") { work("website", "", 100); say("website", "stopped", "", 0); }
    int lead = isAlert ? 2000 : 0;  // the mock-up's list starts 2 seconds in
    if (label == "Two" || label == "Three" || label == "Six" || isAlert) { work("website", "edit", 754); work("api-server", "command", 95); }
    if (label == "Six") { work("game", "", 41); work("shop", "read", 8); work("blog", "web", 3910); }
    if (label == "Three" || label == "Six" || isAlert) { work("notes", "", 312); say("notes", "finished", "", 61000); }
    int end = int(want * 1000 + .5f) + lead;
    for (int at = 0; at <= end; at += 50, t += 50) {
      if (isAlert && at == 3000) say("website", label == "Finished" ? "finished" : label == "Error" ? "error" : "approval", "command", 0);
      claude->update(t);
      Show s = claude->show();
      if (s.occasion == Show::Occasion::Idle) { s.computers = 2; s.brief = "2 computers"; }
      d->frame(s, t);
    }
    put(*d, whole, true);
    fwrite(whole, 2, 240 * 240, out);
  }
  fclose(out);
  return 0;
}

int main(int argc, char** argv) {
  if (argc > 3 && !strcmp(argv[1], "same")) return same(argv[2], argc - 3, argv + 3);
  int seed = argc > 1 ? atoi(argv[1]) : 5;
  static const char* NAMES[] = {"deskglance", "caf\u00e9", "a-very-long-project-name-that-cannot-fit", "\xff\xfe broken", "x", "\u65e5\u672c", "home assistant", "{~}|"};
  auto claude = std::make_unique<Claude>();
  claude->begin(nowhere);
  auto a = std::make_unique<Desktop>();
  a->begin(seed & 1, "Claude");
  Millis t = 10000000;
  srand(unsigned(seed));
  long drawn = 0; int wrong = 0;
  for (int f = 0; f < 6000; f++) {
    t += seed % 2 ? (f % 97 == 0 ? 400 : 50) : 20 + rand() % (rand() % 8 ? 60 : 900);
    if (rand() % 45 == 0) {
      static const char* EVENTS[] = {"prompt", "prompt", "tool", "tool", "approval", "approval", "batch_done", "finished", "error", "stopped", "ended", "ended"};
      static const char* ACTS[] = {"command", "read", "edit", "web", "helper", "other", ""};
      JsonDocument m;
      int who = rand() % (seed % 3 ? 4 : 20); char id[2] = {char('a' + who), 0};
      m["event"] = EVENTS[rand() % 12]; m["at"] = t; m["session"] = id; m["turn"] = "t" + std::to_string(f); m["project"] = NAMES[who % 8]; m["activity"] = ACTS[rand() % 7]; m["error"] = rand() % 2 ? "rate_limit" : "server_error";
      claude->message({"1", "Laptop", "", ""}, m.as<JsonObjectConst>(), t);
    }
    if (f % 1500 == 1499) for (int i = 0; i < 20; i++) { char id[2] = {char('a' + i), 0}; JsonDocument m; m["event"] = "ended"; m["at"] = t; m["session"] = id; m["turn"] = "e"; m["project"] = "x"; claude->message({"1", "Laptop", "", ""}, m.as<JsonObjectConst>(), t); }
    claude->update(t);
    Show s = claude->show();
    if (s.occasion == Show::Occasion::Idle) {
      int k = f / 100 % 6;
      s.computers = k < 3 ? k * 3 - 1 : -1;
      s.brief = std::to_string(s.computers) + " computers";
      if (k > 3) s.occasion = Show::Occasion::None;
      if (k == 3) s.note = "Open 192.168.100.200";
      if (k == 4) { s.title = "Wi-Fi setup"; s.note = "On your phone, join\nDeskGlance-4F2A\nthen open\n192.168.4.1"; }
      if (k == 5) { s.title = "Update undone"; s.note = "The new version failed,\nso the old one is back.\n192.168.100.200"; }
    }
    a->frame(s, t);
    put(*a, parts, f == 0, &drawn);
    put(*a, whole, true);
    if (memcmp(whole, parts, sizeof whole)) { if (!wrong++) printf("picture %d, %s, differs; ", f, s.cards.empty() ? s.title.c_str() : s.cards[0].title.c_str()); memcpy(parts, whole, sizeof whole); }
  }
  printf("6000 pictures, %.1f%% of the screen redrawn on average, %d with something left behind, %d bytes of memory\n", double(drawn) * 100 / (6000 * 240 * 30), wrong, int(sizeof(Desktop)));
  return wrong > 0;
}
