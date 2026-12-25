#pragma once
// Only for the simulated screen: the integration and the design, made to crash on purpose. See FAULT in virtual.cpp.
#include "claude.h"
#include "design.h"
#include "hardware.h"

struct Integration : ms::Claude {
  Integration() { crashIf("claude-made"); }
  auto update(ms::Millis t) { if (t > 4000) crashIf("claude-work"); return ms::Claude::update(t); }
};
struct Look : Design {
  Look() { crashIf("design-made"); }
  Part draw(uint16_t* out, int top, bool all = false) { if (now() > 4000) crashIf("design-draw"); return Design::draw(out, top, all); }
};
