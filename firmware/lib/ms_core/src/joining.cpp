#include "joining.h"

namespace ms {

void Joining::begin(bool known, bool ownerAsked, Millis now) {
  known_ = known;
  want_ = ownerAsked || !known;
  since_ = now;
  if (ownerAsked) visited(now);  // or it would join the old network again and close setup straight away
}

void Joining::chosen(Millis now) {
  known_ = asked_ = true;
  online_ = trying_ = false;
  want_ = !setup_;  // so there is a way back in if it doesn't work
  problem_ = Problem::None;
  since_ = now;
  triedAt_ = NEVER;
  visited(now);
}

void Joining::joined(Millis now) {
  if (online_) return;
  online_ = true;
  trying_ = asked_ = want_ = false;
  problem_ = Problem::None;
  since_ = now;
  patience_ = AFTER_LOSS;
}

void Joining::lost(Problem why) {
  online_ = false;
  if (why == Problem::None) return;  // we left the old network ourselves, to join another
  if (trying_ && asked_) { problem_ = why; asked_ = false; }
  trying_ = false;
}

Joining::Do Joining::next(Millis now) {
  if (online_) {
    if (setup_ && now - since_ > LINGER && now - visitedAt_ > LINGER) { setup_ = false; return Do::CloseSetup; }
    if (!setup_) since_ = now;
    return Do::Nothing;
  }
  if (!setup_ && (want_ || now - since_ > patience_)) { setup_ = true; want_ = false; return Do::OpenSetup; }
  if (trying_ && asked_ && now - triedAt_ > GIVE_UP) { trying_ = asked_ = false; problem_ = Problem::Other; }
  bool first = triedAt_ == NEVER && (asked_ || !setup_);
  if (known_ && (first || (now - triedAt_ > RETRY && now - visitedAt_ > QUIET))) {
    triedAt_ = now;
    trying_ = true;
    return Do::Connect;
  }
  return Do::Nothing;
}

}  // namespace ms
