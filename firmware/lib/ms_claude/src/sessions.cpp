#include "sessions.h"
#include <algorithm>

namespace ms {

constexpr int64_t JITTER = 1000;   // messages sent together can be stamped this far out of order
constexpr int64_t LATEST = 15000;  // nothing arrives later than this; a bigger gap means the computer's clock was changed
constexpr Millis HOUR = 3600000;

static bool before(int64_t at, int64_t mark) { return at <= mark && at > mark - LATEST; }

Session* Sessions::find(const std::string& computer, const std::string& id) {
  for (Session& s : list_) if (s.id == id && s.computer == computer) return &s;
  return nullptr;
}

Session& Sessions::open(const Event& e, Millis now) {
  if (list_.size() >= MOST)  // drop the quietest, but one that needs you only as a last resort
    list_.erase(std::min_element(list_.begin(), list_.end(), [](const Session& a, const Session& b) {
      return a.waits.empty() != b.waits.empty() ? a.waits.empty() : a.updated < b.updated;
    }));
  Session s;
  s.computer = e.computer; s.id = e.session;
  s.since = now;
  list_.push_back(s);
  return list_.back();
}

Sessions::News Sessions::handle(const Event& e, Millis now) {
  Session* s = find(e.computer, e.session);
  auto gone = std::find_if(gone_.begin(), gone_.end(), [&](const Gone& g) { return g.id == e.session && g.computer == e.computer; });
  if (e.kind == Kind::Ended) {
    if (s) list_.erase(list_.begin() + (s - list_.data()));
    if (gone != gone_.end()) gone_.erase(gone);
    if (gone_.size() >= 8) gone_.erase(gone_.begin());
    gone_.push_back({e.computer, e.session, e.at});
    return News::None;
  }
  if (gone != gone_.end()) {
    if (before(e.at, gone->at + JITTER)) return News::None;
    gone_.erase(gone);  // the session was resumed
  }

  bool helper = !e.agent.empty(), asks = e.kind == Kind::Question || e.kind == Kind::Approval;
  if (s) {
    s->updated = now;
    if (!e.project.empty()) s->project = e.project;
  }

  // --- A helper (subagent) can ask for things and be answered, but its work never changes the session's own state.
  if (helper && !asks) {
    if (!s || (e.kind != Kind::BatchDone && e.kind != Kind::HelperDone)) return News::None;
    auto& w = s->waits;
    w.erase(std::remove_if(w.begin(), w.end(), [&](const Wait& x) {
      return x.agent == e.agent && (e.kind == Kind::HelperDone || x.at <= e.at);
    }), w.end());
    auto& c = s->cleared;
    c.erase(std::remove_if(c.begin(), c.end(), [&](const Session::Cleared& x) { return x.agent == e.agent; }), c.end());
    if (c.size() >= 6) c.erase(c.begin());
    c.push_back({e.agent, e.at});
    return News::None;
  }

  // --- Late messages from a turn that is already over
  if (s && !helper && !e.turn.empty()) {
    if (e.turn == s->endedTurn && before(e.at, s->endedAt + JITTER)) return News::None;
    if (e.turn != s->turn && !s->turn.empty() && e.at < s->turnAt && before(e.at, s->turnAt)) return News::None;
  }
  if (!s) {
    s = &open(e, now);
    s->project = e.project;
  }
  s->updated = now;
  if (!helper && e.turn != s->turn) {
    s->turn = e.turn;
    s->turnAt = e.at;
    s->since = now;
  }

  if (asks) {
    for (const Session::Cleared& c : s->cleared) if (c.agent == e.agent && before(e.at, c.at)) return News::None;
    for (Wait& w : s->waits) if (w.agent == e.agent) {  // a question is announced twice; the first one counts
      w.question = e.kind == Kind::Question;
      w.activity = e.activity;
      w.at = std::max(w.at, e.at);
      return News::None;
    }
    if (!helper && s->state != Session::State::Working) { s->state = Session::State::Working; s->since = now; }
    if (s->waits.size() < 4) s->waits.push_back({e.agent, e.activity, e.kind == Kind::Question, now, e.at});
    return News::NeedsYou;
  }

  auto clearOwn = [&](bool andHelpers) {
    auto& w = s->waits;
    w.erase(std::remove_if(w.begin(), w.end(), [&](const Wait& x) { return andHelpers || x.agent.empty(); }), w.end());
  };
  auto rest = [&](Session::State state) {
    bool changed = s->state != state || s->endedTurn != e.turn || e.turn.empty();
    if (changed) s->since = now;
    s->state = state;
    s->activity.clear();
    s->tasks = e.tasks;
    s->endedTurn = e.turn;
    s->endedAt = e.at;
    return changed;
  };
  switch (e.kind) {
    case Kind::Prompt:
      clearOwn(true);
      s->state = Session::State::Working;
      s->activity.clear();
      s->since = now;
      return News::None;
    case Kind::Tool: case Kind::BatchDone:
      // Starting a tool doesn't answer a request: Claude runs several side by side.
      if (e.kind == Kind::BatchDone) {
        auto& w = s->waits;
        w.erase(std::remove_if(w.begin(), w.end(), [&](const Wait& x) { return x.agent.empty() && x.at <= e.at; }), w.end());
      }
      if (s->state != Session::State::Working) { s->state = Session::State::Working; s->since = now; }
      s->activity = e.kind == Kind::Tool ? e.activity : "";
      return News::None;
    case Kind::Finished:
      clearOwn(e.tasks == 0);
      return rest(Session::State::Finished) ? News::Finished : News::None;
    case Kind::Stopped:
      clearOwn(true);
      rest(Session::State::Stopped);  // not news: you did it
      return News::None;
    default:
      clearOwn(true);
      s->error = e.error;
      return rest(Session::State::Failed) ? News::Failed : News::None;
  }
}

void Sessions::expire(Millis now, Millis keepFinished) {
  list_.erase(std::remove_if(list_.begin(), list_.end(), [&](const Session& s) {
    // What needs you stays. A crashed session never says goodbye, and some background work never ends, so silence has to do.
    if (!s.waits.empty()) return now - s.updated >= 8 * HOUR;
    if (s.busy()) return now - s.updated >= HOUR / 2;
    // The rest is news, and goes by itself. Counted from when it happened: a late message from a helper mustn't keep it.
    return now - s.since >= (s.state == Session::State::Finished ? keepFinished : s.state == Session::State::Stopped ? 10000 : HOUR / 4);
  }), list_.end());
}

void Sessions::forget(const std::string& computer) {
  list_.erase(std::remove_if(list_.begin(), list_.end(), [&](const Session& s) { return s.computer == computer; }), list_.end());
}

}  // namespace ms
