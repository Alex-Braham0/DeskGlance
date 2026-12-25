#pragma once
#include <cstdint>
#include <string>
#include "desktop_art.h"
#include "show.h"

namespace ms {
namespace desktop {

// The Y2K Desktop design: 90s windows on a dotted sky. It draws a Show and knows nothing about where it came from.
// Each moment becomes a short list of steps, back to front. Comparing it with the last list says which columns of
// which rows have changed, and only those are drawn again.
class Desktop {
 public:
  static constexpr int N = 240, ROWS = 8;
  void begin(bool highByteFirst, const char* owner);  // the name on the window when there is nothing to show
  void frame(const Show& s, Millis now);                          // works out one moment
  struct Part { int from, to; };                                 // columns; from == to when nothing needs drawing
  // Then its rows, ROWS at a time from the top. Only the columns that have changed are written, close together.
  Part draw(uint16_t* out, int top, bool all = false);

 private:
  static constexpr int STEPS = 160, WORDS = 720;
  enum Kind : uint8_t { Sky, Box, Raised, Sunken, Window, Words, Pic, Paper, World, Sand, Dots };
  struct Step {
    int16_t x, y, w, h;
    uint16_t color, words;  // where its text is in the list's words
    Kind kind;
    uint8_t a, b, spare;
  };
  struct List { Step steps[STEPS]; char words[WORDS]; int count = 0, used = 0; };
  struct Rect { int x, y, w, h; };

  // Putting a moment together: desktop.cpp
  uint16_t color(uint32_t rgb) const;
  Step* add(Kind k, int x, int y, int w, int h, uint16_t color = 0, int a = 0, int b = 0);
  void rect(float x, float y, float w, float h, uint32_t rgb);
  void frameBox(Rect r, uint32_t rgb, int thick);
  int say(const std::string& s);
  enum At : uint8_t { Left, Middle, Right };
  void text(const std::string& s, int x, int y, int size, uint32_t rgb, At at = Left, int fit = 0);
  void window(int x, int y, int w, int h, const std::string& title, Tone tone);
  void picture(int which, int x, int y);
  void sign(Tone t, int size, int x, int y);
  void small(const Card& c, int size, int x, int y, Millis t);
  void taskbar(const std::string& label, const Card* const* cards = nullptr, int count = 0);
  void sky();
  void message(const Show& s, Millis t);
  void one(const Show& s, Millis t);
  void scene(Act act, float t);
  void list(const Show& s, Millis now);
  void alert(const Show& s, Millis now);
  void zoom(Rect from, Rect to, float p);
  Rect place(const Show& s, const std::string& name) const;  // where a session's window is
  void compare();
  void mark(const List& l, int i);

  // Drawing it: desktop_draw.cpp
  struct Clip { uint16_t* out; int x0, x1, y0, y1; };  // out is the pixel at x0, y0
  void fill(const Clip& c, int x, int y, int w, int h, uint16_t color) const;
  void drawSky(const Clip& c, int shift) const;
  void bevel(const Clip& c, const Step& s) const;
  void drawWindow(const Clip& c, const Step& s, const char* title) const;
  void letters(const Clip& c, const char* s, int x, int y, int z, uint16_t color) const;
  void drawPicture(const Clip& c, const Step& s) const;
  void paper(const Clip& c, const Step& s) const;
  void world(const Clip& c, const Step& s) const;
  void sand(const Clip& c, const Step& s) const;
  void dots(const Clip& c, uint16_t color, int level) const;

  List lists_[2];
  List* now_ = &lists_[0];
  List* was_ = &lists_[1];
  uint8_t from_[N / ROWS], to_[N / ROWS];
  bool swap_ = false, full_ = true;
  std::string owner_;

  enum class Mode : uint8_t { None, Message, One, List, Alert } mode_ = Mode::None;
  Millis last_ = 0, entered_ = 0, skyFor_ = 0;
  std::string shown_[3];        // whose windows are in the list,
  Millis appeared_[3] = {};     // and since when
  // The alert on screen, and the one flying back to its place
  Tone tone_ = Tone::Calm;
  std::string who_;
  Millis alertAt_ = 0, turnAt_ = 0, closeAt_ = -1000;
  Rect opened_{}, closing_{};
  int under_ = 0;               // steps of the picture beneath while its window opens
};

int width(const std::string& s, int size);

}  // namespace desktop
}  // namespace ms
