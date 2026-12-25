#include "unpack.h"

namespace ms {
namespace {

struct Bits {
  const uint8_t *at, *end;
  uint32_t held = 0;
  int count = 0;
  int take(int n) {
    while (count < n) { held |= uint32_t(at < end ? *at++ : 0) << count; count += 8; }
    int v = int(held & ((1u << n) - 1));
    held >>= n; count -= n;
    return v;
  }
};

struct Codes {  // a set of codes, given only how long each is
  uint16_t count[16], symbol[288];
  void make(const uint8_t* lengths, int n) {
    uint16_t first[16] = {};
    for (uint16_t& c : count) c = 0;
    for (int i = 0; i < n; i++) count[lengths[i]]++;
    count[0] = 0;
    for (int i = 1; i < 16; i++) first[i] = uint16_t(first[i - 1] + count[i - 1]);
    for (int i = 0; i < n; i++) if (lengths[i]) symbol[first[lengths[i]]++] = uint16_t(i);
  }
  int read(Bits& in) const {
    int code = 0, first = 0, index = 0;
    for (int i = 1; i < 16; i++) {
      code |= in.take(1);
      if (code - count[i] < first) return symbol[index + code - first];
      index += count[i];
      first = (first + count[i]) << 1;
      code <<= 1;
    }
    return 256;  // damaged: stop
  }
};

int extra(Bits& in, int s, int step, int base) {  // lengths and distances grow in steps, each with more bits to say exactly which
  if (s < 2 * step) return base + s;
  int bits = s / step - 1;
  return base + ((step + s % step) << bits) + in.take(bits);
}

}  // namespace

void unpack(const Packed& p, std::string& to) {
  static const uint8_t ORDER[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  Bits in{p.data, p.data + p.packed};
  const size_t start = to.size(), most = start + p.size;
  to.reserve(most);
  Codes text, back;
  for (bool last = false; !last && to.size() < most;) {
    last = in.take(1);
    if (in.take(2) != 2) return;  // the packing tool checks that only this kind is used
    uint8_t lengths[320] = {};
    int texts = in.take(5) + 257, backs = in.take(5) + 1, n = in.take(4) + 4;
    for (int i = 0; i < n; i++) lengths[ORDER[i]] = uint8_t(in.take(3));
    text.make(lengths, 19);
    for (int i = 0; i < texts + backs;) {
      int s = text.read(in), times = 1;
      uint8_t v = uint8_t(s);
      if (s == 16) { v = i ? lengths[i - 1] : 0; times = 3 + in.take(2); }
      else if (s > 16) { v = 0; times = s == 17 ? 3 + in.take(3) : 11 + in.take(7); }
      while (times-- && i < texts + backs) lengths[i++] = v;
    }
    back.make(lengths + texts, backs);
    text.make(lengths, texts);
    while (to.size() < most) {
      int s = text.read(in);
      if (s < 256) { to += char(s); continue; }
      if (s == 256) break;
      int length = s == 285 ? 258 : extra(in, s - 257, 4, 3);
      size_t distance = size_t(extra(in, back.read(in), 2, 1));
      if (distance > to.size() - start) return;
      while (length-- && to.size() < most) to += to[to.size() - distance];
    }
  }
}

}  // namespace ms
