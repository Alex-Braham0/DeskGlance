#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace ms {

// A page or program kept compressed to save space, made by tools/make_assets.py (plain "deflate", as in zip files).
struct Packed { const uint8_t* data; size_t packed, size; };
constexpr size_t WINDOW = 2048;  // how far back it may copy from, and so all the memory unpacking takes. The same as in the tool

// Hands it over a piece at a time, as the whole would need too much memory at once. Stops when `to` returns false, and then does too
bool unpack(const Packed& p, bool (*to)(void* with, const char* data, size_t size), void* with);

}  // namespace ms
