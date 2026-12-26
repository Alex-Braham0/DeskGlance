#pragma once
// The parts of the firmware that touch hardware. Everything else lives in ../lib and also runs on a PC.
#include <string>
#include "device.h"
#include "show.h"

namespace panel {
void begin();
void brightness(int percent);
constexpr int WIDTH = 240, ROWS = 8;  // every design draws this many rows at a time
uint16_t* buffer();                 // draw the next WIDTH x ROWS here
void send(int top, int from, int to);  // and send off those columns, while the following rows are drawn
}

#ifdef VIRTUAL_CLOCK
void tell(const ms::Show& s);       // prints what is on screen, for the tests
void crashIf(const char* fault);    // breaks on purpose, if the test asked for this fault
#endif

void plain(const std::string& title, const std::string& note);  // white words on black, without any design

namespace wifi {
void begin(bool forceSetup);
void loop();
void join(const std::string& name, const std::string& password);
std::string scan();                 // the networks nearby, as JSON
bool online();
bool setupOpen();
bool trying();                      // joining the network someone just entered
const char* problem();              // why that failed, or ""
void visited();                     // someone is using the setup page: don't disturb them
ms::Millis visitedAt();
std::string setupName();
std::string address();
}

namespace update {
bool begin();                       // call first. True when the owner asked for setup by switching off and on 4 times
void loop();                        // approves a new version once it is really working
const char* previous();             // go back to the other program; returns what went wrong
void installed(int slot);           // a new version was written there and starts next
void approve();                     // it has proved itself: keep it
extern int rescue;                  // above 0: this version keeps crashing and there is none to go back to. 2: leave the screen alone too
bool onTrial();
extern bool undone;                 // we are here because a newer version failed
#ifdef TRIAL
// The trial version: runs once beside the factory's program. "On trial" above is something else: any new version proving itself
bool homeFirst();                   // the original program starts next, whatever happens to us
enum class Home { Next, Unsure, None };  // it starts next; it is there, but couldn't be chosen; there is none to go back to
extern Home home;
#endif
}

#ifdef TRIAL
namespace saved {
bool read(std::string& name, std::string& password);  // the installer's own (firmware/installer/src/saved.cpp). Changes nothing
}
#endif

namespace web {
void begin(ms::Device& device, const ms::Packed& look);  // look: the design's style for the pages
void beginRescue(ms::Door& door, const ms::Packed& look);  // only the Wi-Fi and updates page
bool answers();                     // asks our own page over the network, as a visitor would
}

ms::Millis now();
extern uint32_t frameMs, slowestMs;  // drawing and sending a picture: the usual time, and the slowest since the page last asked
struct Lock { Lock(); ~Lock(); };   // the web server and the screen share the clock's data
