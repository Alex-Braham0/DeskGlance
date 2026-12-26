// Lets Python run the clock's own code. The clock will have its own version of this for real hardware.
#include <map>
#include <random>
#include "claude.h"
#include "desktop_page.h"
#include "device.h"
#include "glass_page.h"
#include "neutral_page.h"
using namespace ms;

struct Simulated : Platform {
  explicit Simulated(const Packed& look) : device(*this, claude, look) {}
  std::map<std::string, std::string> saved;
  std::string id_, address_, out;
  int minute = -1;
  bool full = false;
  std::random_device source;
  std::string load(const char* k) override { auto i = saved.find(k); return i == saved.end() ? "" : i->second; }
  bool save(const char* k, const std::string& v) override { if (full) return false; saved[k] = v; return true; }
  void random(uint8_t* p, size_t n) override { while (n--) *p++ = uint8_t(source()); }
  int minuteOfDay() override { return minute; }
  std::string id() override { return id_; }
  std::string address() override { return address_; }
  Claude claude;
  Device device;
};

#define API extern "C" __declspec(dllexport)
#ifndef _WIN32
#undef API
#define API extern "C" __attribute__((visibility("default")))
#endif

API Simulated* clock_new(const char* id, const char* address, const char* saved, const char* look) {
  const std::string l = look;
  auto* c = new Simulated(l == "glass" ? GLASS_PAGE : l == "desktop" ? DESKTOP_PAGE : NEUTRAL_PAGE);
  c->id_ = id; c->address_ = address;
  JsonDocument doc;
  if (!deserializeJson(doc, saved)) for (JsonPairConst p : doc.as<JsonObjectConst>()) c->saved[p.key().c_str()] = p.value() | "";
  c->device.begin();
  return c;
}
API void clock_free(Simulated* c) { delete c; }
API void clock_set(Simulated* c, int minute, int full) { c->minute = minute; c->full = full; }
static const char* give(Simulated* c, JsonDocument& doc) { c->out.clear(); serializeJson(doc, c->out); return c->out.c_str(); }
API const char* clock_saved(Simulated* c) {
  JsonDocument doc;
  doc.to<JsonObject>();
  for (auto& p : c->saved) doc[p.first] = p.second;
  return give(c, doc);
}
API const char* clock_step(Simulated* c, int64_t now) {
  c->claude.update(now);
  JsonDocument doc;
  c->claude.describe(doc.to<JsonObject>());
  return give(c, doc);
}
// Returns the reply's body; the status and type come back separately because the body can be anything.
API const char* clock_handle(Simulated* c, int64_t now, const char* method, const char* path, const char* argument, const char* authorization,
                             const char* host, const char* origin, const char* body, int size, int* status, int* length, char* type) {
  Request r;
  r.method = method; r.path = path; r.argument = argument; r.authorization = authorization; r.host = host; r.origin = origin;
  r.body.assign(body, size);
  Response a = c->device.handle(r, now);
  *status = a.status;
  snprintf(type, 64, "%s", a.type.c_str());
  c->out = a.body;
  for (const Response::Piece& p : a.rest) {
    c->out += p.text;
    if (p.packed && !unpack(*p.packed, [](void* to, const char* data, size_t size) { static_cast<std::string*>(to)->append(data, size); return true; }, &c->out)) c->out = "damaged";
  }
  *length = int(c->out.size());
  return c->out.c_str();
}
