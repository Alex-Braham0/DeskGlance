#pragma once
#include <string>
#include <vector>
#include "flasher.h"

namespace ms {

// What to show, in terms any integration can fill in and any design can draw. Neither needs to know the other.
enum class Tone : uint8_t { Calm, Busy, Ask, Good, Bad };
enum class Icon : uint8_t { Dots, Ask, Tick, Cross, Stop };
enum class Act : uint8_t { Think, Command, Read, Edit, Web, Helper, Tool };  // what something busy is doing

struct Card {
  std::string name;    // what it is, such as a project
  std::string title;   // its state in a word or two: "Needs you"
  std::string note;    // more about it: "Running a command"
  std::string brief;   // the same in one word
  std::string number;  // a changing number such as how long, or ""
  Tone tone = Tone::Busy;
  Icon icon = Icon::Dots;
  Act act = Act::Think;
};

struct Show {
  // Message: title and note. One: the first card alone. Alert: the first card large, the rest small. List: all of them
  enum class Layout : uint8_t { Message, One, Alert, List } layout = Layout::Message;
  std::string title, note;  // the note may have several lines
  std::vector<Card> cards;  // most important first
  Pulse pulse;
  // Moments a design may have a picture of its own for. Idle: nothing is going on. Linked: the alert says a computer has just connected
  enum class Occasion : uint8_t { None, Idle, Linked } occasion = Occasion::None;
  int computers = -1;       // how many are connected, when there is nothing else to show
  // Ready-made words, because only the integration knows what its cards are. "" when there is nothing to say
  std::string count;        // how many cards there are: "3 sessions"
  std::string brief;        // the note in two or three words: "2 computers"
};

}  // namespace ms
