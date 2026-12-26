#pragma once
// The parts of the installer. The normal firmware in ../../device is separate: what is shared is in ../../lib.
#include <cstddef>
#include <cstdint>
#include <string>
#include "platform.h"

ms::Millis now();

namespace panel {  // the same as the normal firmware's
void begin();
void brightness(int percent);
constexpr int WIDTH = 240, ROWS = 8;
uint16_t* buffer();
void send(int top, int from, int to);
}

namespace screen {
void show(const std::string& title, const std::string& note, int percent = -1);  // draws only when something changed
}

namespace saved {
bool read(std::string& name, std::string& password);  // the Wi-Fi details the factory program kept. Changes nothing
}

namespace wifi {
void begin();
void loop();
void join(const std::string& name, const std::string& password);
std::string scan();                 // the networks nearby, as JSON
bool online();
bool setupOpen();
bool trying();
const char* problem();
void visited();                     // someone is using the setup page: don't disturb them
std::string setupName();
std::string address();
void finish();                      // keeps details typed in here for the next program, then switches the radio off
}

// Everything that touches the storage outside our own program
namespace change {
enum class Layout { Factory, New, Other };
enum class Phase { Idle, Receiving, Checking, Ready, Changing, Leaving };
struct File { bool ready = false, ours = false; size_t size = 0; std::string sha256, version; };

#ifdef REHEARSAL
bool homeFirst();                   // the earlier program starts next, whatever happens to us. False if it can't
#endif
void begin();                       // call first: counts crashes, and finishes or undoes what an earlier start began
void loop();                        // goes back to the factory program when nobody uses the installer
void used();                        // somebody is
Layout layout();
Phase phase();
int percent();
bool canTake();                     // is there somewhere safe for a new firmware?
size_t room();                      // the largest it may be
const File& file();                 // the one waiting to be installed. Only the web server may ask
// Each returns what went wrong, or nullptr
const char* start(const uint8_t* first, size_t size, size_t total);  // the first part decides whether anything is written
const char* write(const uint8_t* data, size_t size);
const char* finish(const std::string& sha256);  // reads it all back. sha256: what it should be, or ""
void stopped();                     // the upload broke off
const char* install(const std::string& sha256, bool anyway);
bool canLeave();                    // is the program we came from still there?
const char* leave();
}

namespace web {
void begin();
std::string quoted(const std::string& s);  // as JSON
}

#ifdef VIRTUAL
void step(const char* name);        // tells the test how far it got, and can stop there for ever so that the test cuts the power
bool fault(const char* name);
#else
inline void step(const char*) {}
#endif
