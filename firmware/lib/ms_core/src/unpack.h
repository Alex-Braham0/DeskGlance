#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace ms {

// A page or program kept compressed to save space, made by tools/make_assets.py (plain "deflate", as in zip files).
struct Packed { const uint8_t* data; size_t packed, size; };
void unpack(const Packed& p, std::string& to);  // adds it to the end

}  // namespace ms
