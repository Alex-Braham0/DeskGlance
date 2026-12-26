#pragma once
#include <ArduinoJson.h>
#include <initializer_list>
#include <string>
#include <vector>
#include "computers.h"
#include "platform.h"
#include "unpack.h"

namespace ms {

struct Request {
  std::string method, path, body;
  std::string argument;                 // whatever followed "?id="
  std::string authorization, host, origin;  // headers
};
struct Response {
  int status = 200;
  std::string body, type = "application/json";
  struct Piece { std::string text; const Packed* packed = nullptr; };  // one or the other
  std::vector<Piece> rest;  // comes after the body. Kept packed, so that it is only unpacked as it is sent
};

// A web page: its top, the shared layout, how the design wants it to look, and the rest. Each look is a style sheet, <design>_page.css
Response styledPage(const Packed& top, const Packed& look, std::initializer_list<const Packed*> rest);

// One version of the firmware: Claude, Spotify or Linked. It supplies its own data, rules and settings.
class Product {
 public:
  virtual ~Product() = default;
  virtual const char* name() const = 0;
  virtual void begin(Platform& p) = 0;
  // A message from a connected computer. Returns false if it makes no sense.
  virtual bool message(const Computer& from, JsonObjectConst m, Millis now) = 0;
  virtual void forget(const std::string& computer) = 0;           // that computer was disconnected
  virtual void left(const std::string& name, Millis now) = 0;     // by itself, so say so on the screen
  virtual void test(const std::string& from, Millis now) = 0;     // show a test alert
  virtual void readSettings(JsonObject out) const = 0;
  virtual const char* changeSettings(JsonObjectConst in) = 0;     // nullptr, or what is wrong in plain words
  virtual void describe(JsonObject out) const = 0;                // what is on screen
  virtual const Packed& pageSection() const = 0;                  // its part of the settings page
  virtual const Packed& helper(bool windows) const = 0;           // the program a computer runs to talk to us
};

// Who may use the pages: only someone who came to our own address, with the password if there is one.
class Door {
 public:
  explicit Door(Platform& p) : platform_(p) {}
  void begin();           // reads the password
  void forgetPassword();  // needs no begin()
  int refuses(const Request& r) const { return !ownPage(r) ? 403 : signedIn(r) ? 0 : 401; }  // for pages the hardware adds itself
  std::string host() const { return "deskglance-" + platform_.id() + ".local"; }

 protected:
  bool ownPage(const Request& r) const;
  bool signedIn(const Request& r) const;

  Platform& platform_;
  std::string password_;
};

// What every version shares: the clock's web address handling, settings and connected computers.
class Device : public Door {
 public:
  Device(Platform& p, Product& product, const Packed& look) : Door(p), product_(product), look_(look), computers_(p) {}
  void begin();
  Response handle(const Request& r, Millis now);
  const std::string& timezone() const { return timezone_; }
  int brightness() const { return brightness_; }
  const std::string& name() const { return name_; }
  int computers() const { return int(computers_.all().size()); }
  static constexpr size_t LARGEST_BODY = 2048;  // refuse anything bigger before reading it

 private:
  Response page() const;
  Response status(Millis now) const;
  Response change(const std::string& body);
  Response code(Millis now);
  Response connector(const std::string& file, Millis now);
  Response pair(const std::string& body, Millis now);
  Response fromComputer(const Request& r, Millis now);
  Response fail(int status, const char* error, const char* words) const;

  Product& product_;
  const Packed& look_;
  Computers computers_;
  std::string name_ = "DeskGlance", timezone_ = "UTC0";
  int brightness_ = 80;
};

}  // namespace ms
