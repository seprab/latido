#include "TextFold.h"

#include "FlatJson.h"  // appendUtf8

namespace latido {

bool decodeUtf8(const std::string& s, size_t& i, uint32_t& cp) {
  if (i >= s.size()) return false;
  unsigned char c = static_cast<unsigned char>(s[i]);
  int extra;
  if (c < 0x80) {
    cp = c;
    extra = 0;
  } else if ((c & 0xE0) == 0xC0) {
    cp = c & 0x1F;
    extra = 1;
  } else if ((c & 0xF0) == 0xE0) {
    cp = c & 0x0F;
    extra = 2;
  } else if ((c & 0xF8) == 0xF0) {
    cp = c & 0x07;
    extra = 3;
  } else {
    return false;
  }
  if (i + extra >= s.size()) return false;  // continuation bytes must exist
  for (int k = 1; k <= extra; ++k) {
    unsigned char cc = static_cast<unsigned char>(s[i + k]);
    if ((cc & 0xC0) != 0x80) return false;
    cp = (cp << 6) | (cc & 0x3F);
  }
  // Reject overlong encodings and surrogates.
  if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) ||
      cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
    return false;
  }
  i += extra + 1;
  return true;
}

bool utf8Valid(const std::string& s) {
  size_t i = 0;
  uint32_t cp;
  while (i < s.size()) {
    if (!decodeUtf8(s, i, cp)) return false;
  }
  return true;
}

size_t utf8Length(const std::string& s) {
  size_t i = 0, n = 0;
  uint32_t cp;
  while (i < s.size()) {
    if (!decodeUtf8(s, i, cp)) {
      ++i;  // count stray bytes as one char so callers never loop forever
    }
    ++n;
  }
  return n;
}

namespace {

// Latin-1 letter -> ASCII base letter (0 = drop).
char foldLatin1(uint32_t cp) {
  if (cp >= 0xC0 && cp <= 0xC5) return 'A';
  if (cp == 0xC7) return 'C';
  if (cp >= 0xC8 && cp <= 0xCB) return 'E';
  if (cp >= 0xCC && cp <= 0xCF) return 'I';
  if (cp == 0xD1) return 'N';
  if ((cp >= 0xD2 && cp <= 0xD6) || cp == 0xD8) return 'O';
  if (cp >= 0xD9 && cp <= 0xDC) return 'U';
  if (cp == 0xDD) return 'Y';
  if (cp >= 0xE0 && cp <= 0xE5) return 'a';
  if (cp == 0xE7) return 'c';
  if (cp >= 0xE8 && cp <= 0xEB) return 'e';
  if (cp >= 0xEC && cp <= 0xEF) return 'i';
  if (cp == 0xF1) return 'n';
  if ((cp >= 0xF2 && cp <= 0xF6) || cp == 0xF8) return 'o';
  if (cp >= 0xF9 && cp <= 0xFC) return 'u';
  if (cp == 0xFD || cp == 0xFF) return 'y';
  if (cp == 0xA1) return '!';
  if (cp == 0xBF) return '?';
  if (cp == 0xAB || cp == 0xBB) return '"';
  return 0;
}

}  // namespace

std::string foldForDisplay(const std::string& in, bool asciiOnly) {
  std::string out;
  out.reserve(in.size());
  size_t i = 0;
  uint32_t cp;
  while (i < in.size()) {
    if (!decodeUtf8(in, i, cp)) {
      ++i;  // skip invalid byte
      continue;
    }
    if (cp == '\n') {
      out.push_back('\n');
    } else if (cp == '\t' || cp == 0xA0) {
      out.push_back(' ');
    } else if (cp < 0x20 || cp == 0x7F) {
      // drop other control characters
    } else if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp == 0x2018 || cp == 0x2019) {
      out.push_back('\'');
    } else if (cp == 0x201C || cp == 0x201D) {
      out.push_back('"');
    } else if (cp == 0x2013 || cp == 0x2014) {
      out.push_back('-');
    } else if (cp == 0x2026) {
      out += "...";
    } else if (cp >= 0xA1 && cp <= 0xFF) {
      if (asciiOnly) {
        char f = foldLatin1(cp);
        if (f) out.push_back(f);
      } else {
        appendUtf8(out, cp);
      }
    }
    // everything else (emoji, variation selectors, ZWJ, CJK...) is dropped
  }

  // Collapse runs of spaces, trim spaces around newlines and at the ends.
  std::string clean;
  clean.reserve(out.size());
  for (char c : out) {
    if (c == ' ') {
      if (clean.empty() || clean.back() == ' ' || clean.back() == '\n') continue;
      clean.push_back(' ');
    } else if (c == '\n') {
      while (!clean.empty() && clean.back() == ' ') clean.pop_back();
      clean.push_back('\n');
    } else {
      clean.push_back(c);
    }
  }
  while (!clean.empty() && (clean.back() == ' ' || clean.back() == '\n')) clean.pop_back();
  size_t start = 0;
  while (start < clean.size() && clean[start] == '\n') ++start;
  return clean.substr(start);
}

std::vector<std::string> wrapText(const std::string& in, int maxWidth,
                                  const std::function<int(const std::string&)>& measure) {
  std::vector<std::string> lines;
  std::string line;

  auto flush = [&]() {
    lines.push_back(line);
    line.clear();
  };

  // Splits a single over-long word into chunks that fit.
  auto breakWord = [&](const std::string& word) {
    std::string chunk;
    size_t i = 0;
    while (i < word.size()) {
      size_t start = i;
      uint32_t cp;
      if (!decodeUtf8(word, i, cp)) i = start + 1;
      std::string ch = word.substr(start, i - start);
      if (!chunk.empty() && measure(chunk + ch) > maxWidth) {
        lines.push_back(chunk);
        chunk.clear();
      }
      chunk += ch;
    }
    line = chunk;
  };

  size_t pos = 0;
  while (pos <= in.size()) {
    size_t nl = in.find('\n', pos);
    std::string para = in.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    size_t w = 0;
    bool any = false;
    while (w <= para.size()) {
      size_t sp = para.find(' ', w);
      std::string word = para.substr(w, sp == std::string::npos ? std::string::npos : sp - w);
      if (!word.empty()) {
        any = true;
        std::string candidate = line.empty() ? word : line + " " + word;
        if (measure(candidate) <= maxWidth) {
          line = candidate;
        } else {
          if (!line.empty()) flush();
          if (measure(word) <= maxWidth) {
            line = word;
          } else {
            breakWord(word);
          }
        }
      }
      if (sp == std::string::npos) break;
      w = sp + 1;
    }
    if (!line.empty() || !any) flush();
    if (nl == std::string::npos) break;
    pos = nl + 1;
  }
  // Drop a trailing empty line produced by an empty input.
  if (lines.size() == 1 && lines[0].empty()) lines.clear();
  return lines;
}

std::string timeAgoEs(int64_t s) {
  if (s < 60) return "hace un momento";
  if (s < 3600) return "hace " + std::to_string(s / 60) + " min";
  if (s < 86400) return "hace " + std::to_string(s / 3600) + " h";
  if (s < 2 * 86400) return "ayer";
  return "hace " + std::to_string(s / 86400) + " d\xC3\xAD" "as";
}

}  // namespace latido
