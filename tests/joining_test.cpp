// The Wi-Fi decisions, with a pretend radio, router and phone, and pretend time.
#include <cstdio>
#include <random>
#include "joining.h"
using namespace ms;
using Do = Joining::Do;
using P = Joining::Problem;

static int failed = 0, total = 0;
static void check(const char* what, bool ok) { total++; if (!ok) { failed++; printf("FAILED: %s\n", what); } }

struct Home {
  Joining j;
  Millis t = 1000;
  bool router = true, right = true, silent = false;  // is it on, is the password right, does it never answer
  int connects = 0, opens = 0, closes = 0;
  Millis answer = -1;
  void step() {
    t += 50;
    if (answer >= 0 && t >= answer) {
      answer = -1;
      if (silent) {} else if (!router) j.lost(P::NotFound); else if (!right) j.lost(P::Password); else j.joined(t);
    }
    switch (j.next(t)) {
      case Do::Connect: connects++; answer = t + 3000; break;
      case Do::OpenSetup: opens++; break;
      case Do::CloseSetup: closes++; break;
      case Do::Nothing: break;
    }
  }
  void run(int seconds, bool phone = false) { for (int i = 0; i < seconds * 20; i++) { if (phone && i % 400 == 0) j.visited(t); step(); } }
  void drop() { router = false; j.lost(P::Other); }
};

int main() {
  { Home h; h.j.begin(false, false, h.t); h.step();
    check("a new box offers setup at once", h.j.setupOpen() && h.opens == 1);
    h.run(600); check("and never tries a network it doesn't have", h.connects == 0 && h.j.setupOpen());
    h.right = false; h.j.chosen(h.t); h.step();
    check("a chosen network is tried at once", h.connects == 1 && h.j.trying());
    h.run(5); check("a wrong password is reported, with setup still open", h.j.problem() == P::Password && h.j.setupOpen() && !h.j.trying());
    h.run(60, true); check("it leaves someone who is typing alone", h.connects == 1);
    h.right = true; h.j.chosen(h.t); check("the old problem is cleared", h.j.problem() == P::None);
    h.run(5); check("the right password joins", h.j.online());
    h.run(20); check("setup stays a moment, so the phone sees the address", h.j.setupOpen());
    h.run(20); check("then closes", !h.j.setupOpen() && h.closes == 1); }
  { Home h; h.j.begin(true, false, h.t); h.run(5);
    check("a known network is joined without setup", h.j.online() && h.opens == 0);
    h.drop(); h.run(100); check("a short outage doesn't open setup", !h.j.setupOpen());
    h.run(100); check("a long one does", h.j.setupOpen());
    int n = h.connects; h.run(120); check("and it keeps trying, though nobody asked", h.connects > n + 3);
    h.router = true; h.run(30); check("it comes back by itself", h.j.online());
    h.run(60); check("and setup closes", !h.j.setupOpen()); }
  { Home h; h.router = false; h.j.begin(true, false, h.t); h.run(50); check("no router at the start: setup after 45 s", h.j.setupOpen());
    h.run(600, true); int n = h.connects; h.run(300); check("once the phone has gone it tries again", h.connects > n); }
  { Home h; h.j.begin(true, true, h.t); h.run(60);
    check("setup the owner asked for isn't closed by joining the old network", h.j.setupOpen() && !h.j.online());
    h.run(150); check("unless nobody uses it", h.j.online()); }
  { Home h; h.j.begin(true, false, h.t); h.run(60); h.right = false; h.j.lost(P::None); h.j.chosen(h.t); h.run(6);
    check("changing network with a wrong password leaves a way back in", h.j.setupOpen() && h.j.problem() == P::Password); }
  { Home h; h.silent = true; h.j.begin(false, false, h.t); h.j.chosen(h.t); h.j.lost(P::None); h.run(5);
    check("leaving the old network isn't a failure", h.j.trying()); h.run(35);
    check("a router that never answers is reported", !h.j.trying() && h.j.problem() == P::Other); }
  // Whatever happens, there is always a way in: online, or setup open, or still within the waiting time
  for (int seed = 1; seed <= 200; seed++) {
    std::mt19937 r(seed); Home h; h.j.begin(r() % 2, r() % 4 == 0, h.t);
    Millis shut = 0; bool ok = true;
    for (int i = 0; i < 40000; i++) {
      int what = r() % 4000;
      if (what == 0) h.drop(); else if (what == 1) h.router = true; else if (what == 2) { h.right = r() % 2; h.j.lost(P::None); h.j.chosen(h.t); }
      else if (what == 3) h.right = true; else if (what == 4) h.silent = !h.silent; else if (what < 20) h.j.visited(h.t);
      h.step();
      shut = h.j.online() || h.j.setupOpen() ? 0 : shut + 50;
      ok &= shut <= Joining::AFTER_LOSS + 1000;
    }
    h.router = h.right = true; h.silent = false; h.j.chosen(h.t); h.run(200);
    if (!ok || !h.j.online() || h.j.setupOpen()) { check("random events: always a way in, and always recovers", false); break; }
    if (seed == 200) check("random events: always a way in, and always recovers", true);
  }
  printf("%d of %d checks passed\n", total - failed, total);
  return failed != 0;
}
