#pragma once
#include <string>
#include <vector>
#include "platform.h"

namespace ms {

struct Computer { std::string id, name, key, machine; Millis seen = -1; };  // seen: -1 if not since the clock started

// The computers allowed to send to this clock, and the one-time code that adds another.
class Computers {
 public:
  static constexpr size_t MOST = 8;
  static constexpr Millis CODE_LIFE = 10 * 60000;

  explicit Computers(Platform& p) : platform_(p) {}
  void begin();
  const std::string& newCode(Millis now);
  Millis codeLeft(Millis now) const;           // 0 when there is no usable code
  bool codeMatches(const std::string& code, Millis now);  // five wrong guesses cancel the code
  // Uses up the code. The same machine connecting again replaces its old entry. nullptr when full or not saved.
  const Computer* add(const std::string& name, const std::string& machine);
  Computer* byKey(const std::string& key);
  bool remove(const std::string& id);  // false when unknown or not saved, and then nothing has changed
  const std::vector<Computer>& all() const { return list_; }

 private:
  bool store();
  std::string randomText(size_t n, const char* letters);
  Platform& platform_;
  std::vector<Computer> list_;
  std::string code_;
  Millis codeAt_ = 0;
  int wrong_ = 0;
};

}  // namespace ms
