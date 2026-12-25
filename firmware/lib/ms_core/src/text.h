#pragma once
#include <string>

namespace ms {

// Makes text from outside safe to keep and show: valid UTF-8, no control characters, at most `limit` letters.
std::string cleanText(const std::string& in, size_t limit);
bool sameSecret(const std::string& a, const std::string& b);  // takes as long whether or not they match
std::string decodeBase64(const std::string& in);

}  // namespace ms
