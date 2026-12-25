#pragma once
#include "platform.h"

namespace ms {

// Decides when to look for Wi-Fi and when to offer the setup network. It touches no radio, so it can be tested on a PC.
class Joining {
 public:
  enum class Do { Nothing, Connect, OpenSetup, CloseSetup };
  enum class Problem { None, Password, NotFound, Other };
  static constexpr Millis FIRST = 45000, AFTER_LOSS = 180000,  // how long to be without Wi-Fi before offering setup
      RETRY = 20000, QUIET = 120000,  // trying to join drops phones off the setup network, so not while someone is using it
      GIVE_UP = 30000,                // no answer from a network someone entered
      LINGER = 30000;                 // keep the setup network this long after joining, so the phone can read the new address

  void begin(bool known, bool ownerAsked, Millis now);  // is a network saved? Did the owner ask for setup?
  void chosen(Millis now);                              // someone entered a network
  void visited(Millis now) { visitedAt_ = now; }        // someone is using the setup page
  void joined(Millis now);
  void lost(Problem why);
  void refused() { asked_ = false; problem_ = Problem::Other; }  // the details couldn't even be saved
  Do next(Millis now);                                  // call often, and do what it says

  bool online() const { return online_; }
  bool setupOpen() const { return setup_; }
  bool trying() const { return trying_ && asked_; }     // joining the network someone just entered
  Problem problem() const { return problem_; }          // why that didn't work
  Millis visitedAt() const { return visitedAt_; }

 private:
  static constexpr Millis NEVER = -1000000000;
  bool known_ = false, online_ = false, setup_ = false, want_ = false, trying_ = false, asked_ = false;
  Problem problem_ = Problem::None;
  Millis since_ = 0, triedAt_ = NEVER, visitedAt_ = NEVER, patience_ = FIRST;  // since_: when it was last online, or came online
};

inline const char* trouble(Joining::Problem p) {
  return p == Joining::Problem::Password ? "Wrong password" : p == Joining::Problem::NotFound ? "Network not found" : p == Joining::Problem::Other ? "Couldn't join" : "";
}

}  // namespace ms
