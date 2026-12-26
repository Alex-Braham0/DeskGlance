#pragma once
#include <map>
#include "device.h"
#include "sessions.h"
#include "show.h"

namespace ms {

enum class Scene : uint8_t { Idle, Working, Finished, NeedsYou, Error, Test, Left };

// The one thing that matters most right now, for the web page and the tests. The screen itself draws show().
struct View {
  Scene scene = Scene::Idle;
  std::string title, project, computer, detail;  // plain words, ready to show
  Millis elapsed = -1;     // how long this has been going on, or -1
  int index = 0, count = 0;  // which session of how many
  int waiting = 0;         // how many requests need you
  float flash = 0;         // 0 to 1
  bool alert = false;      // it is asking for attention
  bool dim = false;
};

class Claude : public Product {
 public:
  const char* name() const override { return "claude"; }
  void begin(Platform& p) override;
  bool message(const Computer& from, JsonObjectConst m, Millis now) override;
  void forget(const std::string& computer) override;
  void left(const std::string& name, Millis now) override;
  void test(const std::string& from, Millis now) override;
  void readSettings(JsonObject out) const override;
  const char* changeSettings(JsonObjectConst in) override;
  void describe(JsonObject out) const override;
  const Packed& pageSection() const override;
  const Packed& helper(bool windows) const override;

  const View& update(Millis now);  // call for every frame, and at least ten times a second
  const Show& show() const { return show_; }  // everything active, as of the last update

 private:
  struct Moment { std::string computer, id; Millis at; };  // a finish or error waiting for its turn on screen
  struct Settings { FlashStyle flash = FlashStyle::On; bool quiet = false; int from = 22 * 60, to = 7 * 60, keep = 1; };
  bool quietNow() const;
  std::string nameOf(const std::string& computer) const;
  void fill(const Session& s, Millis now);
  void lay(const Session* main, Millis now);

  Platform* platform_ = nullptr;
  Settings settings_;
  Sessions sessions_;
  Flasher flasher_;
  std::map<std::string, std::string> names_;
  std::vector<Moment> moments_;
  Moment shown_{"", "", 0};       // the one on screen now
  Millis askedAt_ = 0, testAt_ = 0, tourAt_ = 0, leftAt_ = 0;
  bool tested_ = false;
  std::string testFrom_, tourComputer_, tourId_, left_;  // left_: a computer that has just disconnected itself
  View view_;
  Show show_;
};

}  // namespace ms
