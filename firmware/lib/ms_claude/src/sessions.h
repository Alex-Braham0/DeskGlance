#pragma once
#include <string>
#include <vector>
#include "platform.h"

namespace ms {

enum class Kind : uint8_t { Prompt, Tool, BatchDone, Question, Approval, Finished, Stopped, Error, HelperDone, Ended };

// One message from a computer. The helpers in ../helper send them.
struct Event {
  Kind kind;
  int64_t at = 0;       // when it happened, by that computer's clock, in milliseconds
  std::string computer, session, turn, agent, project, activity, error;
  int tasks = 0;        // background work still going when a turn finishes
};

struct Wait { std::string agent, activity; bool question; Millis since; int64_t at; };  // something that needs you
struct Session {
  enum class State : uint8_t { Working, Finished, Stopped, Failed };
  std::string computer, id, project, activity, error;  // activity: "" while thinking
  State state = State::Working;
  int tasks = 0;
  bool busy() const { return state == State::Working || (state == State::Finished && tasks > 0); }  // its background work goes on
  Millis since = 0, updated = 0;  // when this state or turn began; when we last heard anything
  std::vector<Wait> waits;

  // For putting late messages in their place
  std::string turn, endedTurn;
  int64_t turnAt = 0, endedAt = 0;
  struct Cleared { std::string agent; int64_t at; };
  std::vector<Cleared> cleared;
};

// Keeps track of every Claude Code session. Messages are sent in the background, so real
// ones arrive late and in the wrong order; the rules here come from recorded sessions.
class Sessions {
 public:
  static constexpr size_t MOST = 12;
  enum class News : uint8_t { None, Finished, Failed, NeedsYou };

  News handle(const Event& e, Millis now);
  void expire(Millis now, Millis keepFinished);
  void forget(const std::string& computer);
  Session* find(const std::string& computer, const std::string& id);
  const std::vector<Session>& all() const { return list_; }

 private:
  struct Gone { std::string computer, id; int64_t at; };
  Session& open(const Event& e, Millis now);
  std::vector<Session> list_;
  std::vector<Gone> gone_;  // recently ended, so a late message can't bring them back
};

}  // namespace ms
