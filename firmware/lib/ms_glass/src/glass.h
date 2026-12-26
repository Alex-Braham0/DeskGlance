#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "show.h"

namespace ms {
namespace glass {

struct Glyph { uint16_t cp, offset; uint8_t w, h; int8_t x, y; uint8_t advance; };  // y from the baseline; advance in quarter pixels
struct Tail { uint16_t cp, rest; uint8_t row; };  // from this row on, a letter is the same as another: é ends as e does
struct Face { const Glyph* glyphs; const uint8_t* data; uint16_t count; const Tail* tails; uint16_t tailCount; };

struct Spring {  // everything moves on these, so nothing ever jumps
  float v = 0, to = 0, s = 0;
  Spring(float at = 0) : v(at), to(at) {}
  void step(float dt, float stiff, float damp);
};

// The Liquid Glass design. It draws a Show and knows nothing about where it came from.
// The chip has no floating point and room for only a few rows, so floats are used only once a frame,
// pixels are worked out in whole numbers, and a frame is made in slices from top to bottom.
class Glass {
 public:
  static constexpr int N = 240, ROWS = 8;
  void begin(bool highByteFirst, const char* owner = "");  // the owner's name isn't shown in this design
  void frame(const Show& s, Millis now);  // works out one moment
  struct Part { int from, to; };         // columns; from == to when nothing needs drawing
  // Then its rows, ROWS at a time from the top. Only the columns that have changed are written, close together.
  Part draw(uint16_t* out, int top, bool all = false);

 private:
  static constexpr int BODIES = 6, LAMPS = 4, GRID = 32;
  // Rows of finished words kept above and below the ones being drawn: glass bends them by up to 10, movement by up to 5 more
  static constexpr int ABOVE = 11, BELOW = 21, TALL = ABOVE + ROWS + BELOW;
  struct Body { Spring x{120}, y{120}, w{1}, h{1}, a, tint, lit, r{60}, g{60}, b{200}; };
  struct Lamp { Spring x{120}, y{120}, size{100}, power, r{118}, g{78}, b{255}; };
  struct Shape { int x, y, w, h, r, tint, lit, c[3]; int dy, ay; };  // a body in whole numbers: 1/64 pixel, 1/256 parts
  struct Ink {  // a letter on screen
    const Glyph* g;
    const uint8_t* data;
    int16_t x, y;  // 1/16 pixel
    uint8_t alpha;
    int8_t body;
    uint8_t row, left, value;
    bool low;
    uint8_t join;    // the row where it carries on as another letter, and where that is in sharing_, in half bytes
    uint16_t rest;
  };
  struct Spot { int c[3], d; int16_t dx, dy, split; uint8_t tone, grain; };  // everything about one point except the words
  struct Roll { std::string is, was; Millis at; int still = 0; };  // still: pictures since it stopped rolling

  static const uint8_t* const sharing_;  // the one face where letters share
  void arrange(const Show& s, Millis now);
  void lampsFor(const Show& s, Millis now);
  void write(const Show& s, Millis now);
  void put(const Face& f, uint32_t cp, float x, float y, float alpha, int body);
  void text(const Face& f, const std::string& s, float x, float y, float align, float alpha, int body);
  void number(int slot, const Face& f, const std::string& s, float x, float y, float align, int size, int body, Millis now);
  void fillLight(bool shade);
  void light(int x, int y, int* c) const;
  void inkRows(int top);
  Part moving(int top) const;
  void setRow(int y);
  Spot spot(int x) const;
  static Spot between(const Spot& a, const Spot& b, int eighths);
  int stride(const Spot& a, int x) const;
  int inkAt(int x, int y) const;
  // Two colours share one number, so that both move with one sum: red (or nothing) above, blue (or green) below, in 1/64 parts
  struct Paint { uint32_t rb, g, grainRb, grainG; };
  static Paint paint(const Spot& s);
  uint16_t screen(int r, int g, int b) const {  // from 1/64 parts to the screen's own colours. Red and blue have the same steps
    return uint16_t(swap_ ? redBlue_[r >> 6] | green_[g >> 6] | redBlue_[b >> 6] << 5 : redBlue_[r >> 6] << 8 | green_[g >> 6] | redBlue_[b >> 6] >> 3);
  }
  uint16_t dot(uint32_t rb, uint32_t g) const { return screen(int(rb >> 16), int(g), int(rb & 0xFFFF)); }
  // All three colours in one number, for the smooth parts: red, green and blue, each with 5 more bits than the screen shows
  struct Smooth { int up[3], down[3]; };
  struct Block { uint32_t left, right, downLeft, downRight, grain; };
  static Smooth level(const Spot& a, const Spot& b);
  void fill(uint16_t* o, const uint8_t* noise, uint32_t v, uint32_t step, uint32_t grain) const;
  void inked(uint16_t* out, int x, int n, Paint p, uint32_t drb, uint32_t dg, int tone) const;
  void run(uint16_t* out, int x, int n, const Spot& a, const Spot& b) const;

  Body bodies_[BODIES];
  Lamp lamps_[LAMPS];
  Spring melt_{4};
  float stir_ = 0;
  uint32_t shape_ = 0, who_ = 0;
  Millis last_ = -1, changed_ = -10000;
  std::vector<Ink> old_, new_, ink_;
  Roll rolls_[4];

  // This moment, in whole numbers
  Shape shapes_[BODIES];
  int count_ = 0, k_ = 64, ik_ = 0, hot_[3] = {0, 0, 0};
  int fill_ = 0, reach_ = 0, power_ = 256, ring_ = -1, ringWidth_ = 0, ringPower_ = 0;
  bool wavy_ = false;
  int amp_ = 0;
  int8_t rowShift_[N + 32], columnShift_[N];  // the ripple, in 1/16 pixel
  int16_t grid_[GRID * GRID * 3];  // the light, every 8 pixels, in 1/16 parts

  // This row
  int y_ = 0, base_ = 0, bodyLight_ = 0;
  int near_[GRID * 3];
  const Shape* here_[BODIES];
  int hereCount_ = 0;
  uint32_t rowInk_ = 0, bentInk_ = 0;  // where there may be words, straight on and through bent glass
  static constexpr int EDGES = 48;
  Spot up_[GRID], down_[GRID], edge_[2][EDGES];
  uint8_t edgeAt_[EDGES];
  int gridRow_ = -1;
  Part gridPart_{0, 0};
  uint32_t frame_ = 0;
  bool settling_ = true, flood_ = true;   // everything is moving; the flash is
  bool tidy_ = false;                      // that has just ended, so draw one whole careful picture
  Part digits_[4];                         // where digits are rolling
  int digitsTop_[4], digitsEnd_[4], rolling_ = 0;
  int16_t shown_[N / ROWS][9][3] = {};     // the light in each slice when last drawn, every 32 pixels
  uint8_t inkFrom_[N / ROWS], inkTo_[N / ROWS];  // the columns with rippling words, in eighths of 8 pixels
  uint32_t glowed_ = 0;                    // slices that had a ring of light in them last time
  float before_[BODIES][8] = {};           // where each body was when last drawn
  bool moved_[BODIES] = {};
  int fillBefore_ = 0;
  const uint8_t* grain_ = nullptr;  // 0 to 15
  alignas(4) uint8_t words_[TALL][N];
  uint8_t* line_[TALL];   // the rows of words_ in order, so that they can move up without being copied
  uint32_t cells_[TALL];  // which 8-pixel cells of each row have any words

  bool swap_ = false;
  uint16_t green_[400];
  uint8_t redBlue_[400];  // 0 to 31, times 8
  uint8_t shine_[52];
};

}  // namespace glass
}  // namespace ms
