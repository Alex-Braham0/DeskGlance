#include <algorithm>
#include <cstring>
#include "hardware.h"
#include "letters.h"

// Rescue mode's own lettering: slow and simple, and it uses nothing of any design.
static int width(const std::string& s) {
  int w = -1;
  for (char c : s) w += LETTERS[c - ' ' + 1] - LETTERS[c - ' '] + 1;
  return w;
}

void plain(const std::string& title, const std::string& note) {
  struct Line { std::string words; int size, y; } lines[8];
  int count = 0, y = 0;
  for (const std::string* text : {&title, &note}) {
    for (size_t at = 0; at < text->size() && count < 8;) {
      size_t end = std::min(text->find('\n', at), text->size());
      Line& l = lines[count++];
      l.words = text->substr(at, end - at);
      for (char& c : l.words) if (c < ' ' || c > '~') c = '?';
      l.size = text == &title ? 3 : 2;
      while (l.size > 1 && width(l.words) * l.size > panel::WIDTH - 8) l.size--;
      l.y = y;
      y += l.size * 11;
      at = end + 1;
    }
    y += 12;
  }
  int start = (panel::WIDTH - y + 12) / 2;
  for (int top = 0; top < panel::WIDTH; top += panel::ROWS) {
    uint16_t* out = panel::buffer();
    memset(out, 0, panel::WIDTH * panel::ROWS * 2);
    for (int i = 0; i < count; i++) {
      const Line& l = lines[i];
      int x = (panel::WIDTH - width(l.words) * l.size) / 2;
      for (char c : l.words) {
        for (int g = LETTERS[c - ' ']; g < LETTERS[c - ' ' + 1]; g++, x += l.size)
          for (int row = 0; row < panel::ROWS; row++) {
            int down = top + row - start - l.y;
            if (down >= 0 && down < 8 * l.size && FONT[g] >> (down / l.size) & 1) std::fill_n(out + row * panel::WIDTH + x, l.size, 0xFFFF);
          }
        x += l.size;
      }
    }
    panel::send(top, 0, panel::WIDTH);
  }
}
