// UTF-8 helpers for showing messages on a bitmap font.
// The device font covers Latin-1 (á é í ó ú ñ ¡ ¿), not emoji. Messages are
// "folded" before drawing: smart punctuation becomes ASCII, emoji and other
// unsupported characters are dropped, and (optionally) accents are removed.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace latido {

bool decodeUtf8(const std::string& s, size_t& i, uint32_t& cp);
bool utf8Valid(const std::string& s);
size_t utf8Length(const std::string& s);

// asciiOnly=false keeps Latin-1 letters; true folds them to plain ASCII.
std::string foldForDisplay(const std::string& in, bool asciiOnly);

// Word-wraps `in` so each line measures <= maxWidth using `measure`.
// Words longer than a line are broken by character. '\n' forces a break.
std::vector<std::string> wrapText(const std::string& in, int maxWidth,
                                  const std::function<int(const std::string&)>& measure);

// "hace un momento", "hace 5 min", "hace 2 h", "ayer", "hace 3 días".
std::string timeAgoEs(int64_t seconds);

}  // namespace latido
