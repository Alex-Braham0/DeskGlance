// The screen's own Claude and Y2K Desktop code, running in a web page. Built by desktop_web.py.
#include <map>
#include "claude.h"
#include "desktop.h"
using namespace ms;

struct Page : Platform {
  std::map<std::string, std::string> saved;
  std::string load(const char* k) override { return saved[k]; }
  bool save(const char* k, const std::string& v) override { saved[k] = v; return true; }
  void random(uint8_t* p, size_t n) override { while (n--) *p++ = 0; }
  int minuteOfDay() override { return -1; }
  std::string id() override { return "a00001"; }
  std::string address() override { return "192.168.1.50"; }
};
static Page page;
static Claude* claude;
static desktop::Desktop design;
static uint16_t rows[240 * desktop::Desktop::ROWS];
static uint8_t picture[240 * 240 * 4];
static Millis now = 10000000;
static int computers = 2;

#define API(name) extern "C" __attribute__((export_name(#name)))
static void say(const char* session, const char* project, const char* event, const char* activity, int secondsAgo) {
  Computer pc{"1", "Laptop", "", ""};
  JsonDocument m;
  m["event"] = event; m["at"] = now - secondsAgo * 1000 + 1; m["session"] = session; m["turn"] = "t"; m["project"] = project; m["activity"] = activity;
  if (std::string(event) == "error") m["error"] = "rate_limit";
  claude->message(pc, m.as<JsonObjectConst>(), now - secondsAgo * 1000);
}
API(begin) void begin() { design.begin(false, "Claude"); claude = new Claude; claude->begin(page); }
API(start) void start(int n) {  // the approved preview's sessions
  static const struct { const char *name, *does; int ago; } S[] = {{"deskglance", "command", 272}, {"website", "edit", 64}, {"api-server", "", 733},
      {"home-assistant-config", "read", 21}, {"photos", "web", 3910}, {"notes", "helper", 140}};
  bool gentle = page.saved["claude"].find("gentle") != std::string::npos;
  delete claude; claude = new Claude; claude->begin(page); (void)gentle;
  for (int i = 0; i < n; i++) { char id[2] = {char('a' + i), 0}; say(id, S[i].name, "prompt", "", S[i].ago); if (*S[i].does) say(id, S[i].name, "tool", S[i].does, S[i].ago); }
}
API(tell) void tell(int session, int what, int ago) {
  static const char* EVENTS[] = {"approval", "finished", "error", "batch_done", "stopped"};
  static const char* NAMES[] = {"deskglance", "website", "api-server", "home-assistant-config", "photos", "notes"};
  char id[2] = {char('a' + session), 0};
  say(id, NAMES[session], EVENTS[what], "command", ago);
}
API(gentle) void gentle(int on) { JsonDocument d; d["flash"] = on ? "gentle" : "on"; claude->changeSettings(d.as<JsonObjectConst>()); }
API(pc) void pc(int n) { computers = n; }
API(test) void test() { claude->test("Laptop", now); }
API(frame) uint8_t* frame(int ms) {
  now += ms;
  claude->update(now);
  Show s = claude->show();
  if (s.occasion == Show::Occasion::Idle) { s.computers = computers; s.brief = std::to_string(computers) + (computers == 1 ? " computer" : " computers"); if (!computers) s.note = "Open " + page.address(); }
  if (computers < 0) { s = Show(); s.title = "Wi-Fi setup"; s.note = "On your phone, join\nDeskGlance-4F2A\nthen open\n192.168.4.1"; }
  design.frame(s, now);
  static bool first = true;
  for (int top = 0; top < 240; top += desktop::Desktop::ROWS) {
    desktop::Desktop::Part part = design.draw(rows, top, first);
    const uint16_t* c = rows;
    for (int y = top; y < top + desktop::Desktop::ROWS && part.to > part.from; y++) for (int x = part.from; x < part.to; x++, c++) {
      uint8_t* p = picture + (y * 240 + x) * 4;
      p[0] = uint8_t((*c >> 11) * 255 / 31); p[1] = uint8_t((*c >> 5 & 63) * 255 / 63); p[2] = uint8_t((*c & 31) * 255 / 31); p[3] = 255;
    }
  }
  first = false;
  return picture;
}
