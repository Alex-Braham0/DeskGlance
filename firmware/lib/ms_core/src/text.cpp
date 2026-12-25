#include "text.h"
#include <cstdint>

namespace ms {

std::string cleanText(const std::string& in, size_t limit) {
  std::string out;
  size_t letters = 0;
  for (size_t i = 0; i < in.size() && letters < limit;) {
    uint8_t c = in[i];
    size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
    bool good = n && i + n <= in.size();
    for (size_t k = 1; good && k < n; k++) good = (uint8_t(in[i + k]) & 0xC0) == 0x80;
    if (!good) { i++; continue; }
    if (n > 1 || (c >= 0x20 && c != 0x7F)) {
      out.append(in, i, n);
      letters++;
    }
    i += n;
  }
  size_t from = out.find_first_not_of(' '), to = out.find_last_not_of(' ');
  return from == std::string::npos ? "" : out.substr(from, to - from + 1);
}

bool sameSecret(const std::string& a, const std::string& b) {
  if (a.empty() || a.size() != b.size()) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < a.size(); i++) diff |= uint8_t(a[i] ^ b[i]);
  return diff == 0;
}

std::string decodeBase64(const std::string& in) {
  std::string out;
  uint32_t bits = 0;
  int have = 0;
  for (char c : in) {
    int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (v < 0) break;
    bits = bits << 6 | uint32_t(v);
    if ((have += 6) >= 8) out += char(bits >> (have -= 8) & 255);
  }
  return out;
}

}  // namespace ms
