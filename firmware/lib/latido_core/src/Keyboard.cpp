#include "Keyboard.h"

#include <cstdlib>
#include <cctype>
#include <cstring>

namespace latido {

namespace {
const char* const kRows[3][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm-_."},
    {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM@#!"},
    {"!@#$%&*()?", "-_=+;:'\",.", "/\\|<>[]{}", "~`^$*"},
};
}

const char* Keyboard::row(int r) const { return (r >= 0 && r < 4) ? kRows[page_][r] : ""; }

void Keyboard::specialSpan(int code, int& x0, int& x1) {
  switch (code) {
    case kShift: x0 = 0; x1 = 56; break;
    case kPage: x0 = 56; x1 = 112; break;
    case ' ': x0 = 112; x1 = 208; break;
    case kDel: x0 = 208; x1 = 264; break;
    default: x0 = 264; x1 = 320; break;  // kOk
  }
}

int Keyboard::keyAt(int x, int y) const {
  if (y >= kBottomY && y < kBottomY + kBottomH) {
    const int codes[5] = {kShift, kPage, ' ', kDel, kOk};
    for (int c : codes) {
      int x0, x1;
      specialSpan(c, x0, x1);
      if (x >= x0 && x < x1) return c;
    }
    return 0;
  }
  if (y < kTop || y >= kTop + 4 * kRowH) return 0;
  const char* r = row((y - kTop) / kRowH);
  int n = static_cast<int>(strlen(r));
  int x0 = rowX(n);
  if (x < x0 || x >= x0 + n * kKeyW) return 0;
  return static_cast<unsigned char>(r[(x - x0) / kKeyW]);
}

Keyboard::Result Keyboard::press(int code) {
  switch (code) {
    case 0: return Result::None;
    case kShift: page_ = page_ == 0 ? 1 : 0; return Result::None;
    case kPage: page_ = page_ == 2 ? 0 : 2; return Result::None;
    case kDel:
      if (!text_.empty()) text_.pop_back();
      return Result::Typed;
    case kOk: return Result::Done;
    default:
      if (text_.size() < kMaxLen && code >= 32 && code < 127) text_.push_back(static_cast<char>(code));
      return Result::Typed;
  }
}

int compareVersions(const std::string& a, const std::string& b) {
  size_t i = 0, j = 0;
  while (i < a.size() || j < b.size()) {
    long x = 0, y = 0;
    while (i < a.size() && a[i] != '.') x = x * 10 + (isdigit(static_cast<unsigned char>(a[i])) ? a[i] - '0' : 0), ++i;
    while (j < b.size() && b[j] != '.') y = y * 10 + (isdigit(static_cast<unsigned char>(b[j])) ? b[j] - '0' : 0), ++j;
    if (x != y) return x < y ? -1 : 1;
    ++i;
    ++j;
  }
  return 0;
}

}  // namespace latido
