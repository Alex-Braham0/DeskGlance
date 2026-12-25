#pragma once
#include <cstdint>
#include <cstring>

namespace ms {

// Says what a DeskGlance program is, always ABOUT_AT bytes into its file. The version number is just before it, in
// Espressif's own record: 32 letters, 48 bytes in. Text is plain letters, ending in a zero.
// Installed programs read this in newer files, so never change or move what is here. Only add to the end, with a new format number.
struct About {
  char mark[15];             // "DESKGLANCE-APP"
  uint8_t format;            // 1
  char board[16];            // which box it is for: "SDC2"
  char integration[24];      // "claude"
  char integrationName[24];  // "Claude"
  char design[24];           // "y2k-desktop"
  char designName[24];       // "Y2K Desktop"
};
static_assert(sizeof(About) == 128);

constexpr size_t ABOUT_AT = 24 + 8 + 256;  // after the chip's two headers and Espressif's record
constexpr char ABOUT_MARK[] = "DESKGLANCE-APP", BOARD[] = "SDC2";

// Is this the start of a DeskGlance program for our box? Needs the first ABOUT_AT + sizeof(About) bytes.
inline bool isOurs(const char* start) {
  About a;
  memcpy(&a, start + ABOUT_AT, sizeof a);
  return !memcmp(a.mark, ABOUT_MARK, sizeof ABOUT_MARK) && a.format >= 1 && !memcmp(a.board, BOARD, sizeof BOARD);
}

}  // namespace ms

extern const ms::About ABOUT;  // this program's own
