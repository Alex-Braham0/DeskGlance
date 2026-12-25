#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace ms {

using Millis = int64_t;  // milliseconds since the clock started

// Everything the shared code needs from the hardware. The pretend screen in tests/ has its own version.
class Platform {
 public:
  virtual ~Platform() = default;
  virtual std::string load(const char* key) = 0;                     // "" when nothing is saved
  virtual bool save(const char* key, const std::string& value) = 0;  // must survive a power cut. Keys: 15 letters at most
  virtual void random(uint8_t* out, size_t n) = 0;                   // must be unpredictable
  virtual int minuteOfDay() = 0;                                     // local time, or -1 until it is known
  virtual std::string id() = 0;                                      // six letters and digits, never changes
  virtual std::string address() = 0;                                 // where other computers reach us, such as 192.168.1.20
};

}  // namespace ms
