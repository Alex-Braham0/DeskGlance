#include "computers.h"
#include <ArduinoJson.h>
#include <algorithm>
#include "text.h"

namespace ms {

static const char HEX_LETTERS[] = "0123456789abcdef";
static const char CODE_LETTERS[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // 32 of them, without the look-alikes I, O, 0 and 1

std::string Computers::randomText(size_t n, const char* letters) {
  size_t count = std::char_traits<char>::length(letters);  // 16 or 32, so every letter is equally likely
  std::string s(n, ' ');
  platform_.random(reinterpret_cast<uint8_t*>(&s[0]), n);
  for (char& c : s) c = letters[uint8_t(c) % count];
  return s;
}

void Computers::begin() {
  list_.clear();
  JsonDocument doc;
  if (deserializeJson(doc, platform_.load("computers"))) return;
  for (JsonObjectConst o : doc.as<JsonArrayConst>()) {
    Computer c{o["id"] | "", o["name"] | "", o["key"] | "", o["machine"] | ""};
    if (!c.id.empty() && c.key.size() == 32 && list_.size() < MOST) list_.push_back(c);
  }
}

bool Computers::store() {
  JsonDocument doc;
  JsonArray a = doc.to<JsonArray>();
  for (const Computer& c : list_) {
    JsonObject o = a.add<JsonObject>();
    o["id"] = c.id; o["name"] = c.name; o["key"] = c.key; o["machine"] = c.machine;
  }
  std::string text;
  serializeJson(doc, text);
  return platform_.save("computers", text);
}

const std::string& Computers::newCode(Millis now) {
  code_ = randomText(6, CODE_LETTERS);
  codeAt_ = now;
  wrong_ = 0;
  return code_;
}

Millis Computers::codeLeft(Millis now) const {
  return code_.empty() ? 0 : std::max<Millis>(0, codeAt_ + CODE_LIFE - now);
}

bool Computers::codeMatches(const std::string& given, Millis now) {
  if (!codeLeft(now)) return false;
  std::string code;
  for (char c : given) if (c != ' ' && c != '-') code += char(c >= 'a' && c <= 'z' ? c - 32 : c);
  if (sameSecret(code, code_)) return true;
  if (++wrong_ >= 5) code_.clear();
  return false;
}

const Computer* Computers::add(const std::string& name, const std::string& machine) {
  std::vector<Computer> before = list_;
  if (!machine.empty())
    list_.erase(std::remove_if(list_.begin(), list_.end(), [&](const Computer& c) { return c.machine == machine; }), list_.end());
  if (list_.size() >= MOST) { list_ = before; return nullptr; }
  std::string shown = cleanText(name, 24);
  list_.push_back({randomText(8, HEX_LETTERS), shown.empty() ? "Computer" : shown, randomText(32, HEX_LETTERS), machine});
  if (!store()) { list_ = before; return nullptr; }
  code_.clear();
  return &list_.back();
}

Computer* Computers::byKey(const std::string& key) {
  Computer* found = nullptr;
  for (Computer& c : list_) if (sameSecret(c.key, key)) found = &c;
  return found;
}

bool Computers::remove(const std::string& id) {
  auto it = std::find_if(list_.begin(), list_.end(), [&](const Computer& c) { return c.id == id; });
  if (it == list_.end()) return false;
  std::vector<Computer> before = list_;
  list_.erase(it);
  if (!store()) { list_ = before; return false; }  // or it would be back after a restart, though we had said it was gone
  return true;
}

}  // namespace ms
