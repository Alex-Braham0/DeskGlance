#pragma once
#include <algorithm>
#include "platform.h"

namespace ms {

enum class FlashStyle : uint8_t { Off, Gentle, On };

struct Pulse {
  float fill = 0;     // how far the alert has poured over the screen, 0 to 1: this is the flash
  float ring = -1;    // between flashes, how far a ring of light has travelled, 0 to 1, or -1
  bool gentle = false;
  static constexpr float SOFT = .45f;  // how strong a gentle flash is
};

// Flashes the screen for attention, and is the only thing allowed to.
// Never more than two flashes in any second: faster flashing can trigger seizures.
class Flasher {
 public:
  static constexpr Millis SHORTEST = 640, REST = 3000, RING = 1700;

  void ask(int beats, Millis beat = SHORTEST) { wanted_ = beats; wantedBeat_ = std::max(beat, SHORTEST); }
  void cancel() { wanted_ = 0; }  // the reason has gone; a flash already under way still finishes
  bool waiting() const { return wanted_ > 0; }  // flashes were asked for but haven't begun
  Millis quietFor(Millis now) const { return used_ ? now - at_ : 1 << 30; }  // since the last flashes began

  Pulse at(Millis now, FlashStyle style, bool allowed) {
    Pulse p;
    p.gentle = style == FlashStyle::Gentle;
    if (!allowed || style == FlashStyle::Off) { wanted_ = 0; used_ = used_ && now < end_; if (used_) end_ = now; return p; }
    if (wanted_ && (!used_ || now >= end_ + REST)) {
      at_ = now; used_ = true;
      beat_ = p.gentle ? std::max<Millis>(wantedBeat_, 1000) : wantedBeat_;
      end_ = at_ + (p.gentle ? std::min(wanted_, 2) : wanted_) * beat_;
      wanted_ = 0;
    }
    if (!used_ || now < at_) return p;
    if (now >= end_) { p.ring = float((now - end_) % RING) / RING; return p; }
    float q = float((now - at_) % beat_) / beat_;
    bool last = now >= end_ - beat_;
    p.fill = std::min(ease(q / .3f), 1 - ease((q - .46f) / (last ? .54f : .5f)));
    return p;
  }

 private:
  static float ease(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * t * (t * (6 * t - 15) + 10); }
  Millis at_ = 0, end_ = 0, beat_ = SHORTEST, wantedBeat_ = SHORTEST;
  int wanted_ = 0;
  bool used_ = false;
};

}  // namespace ms
