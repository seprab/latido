// On-screen keyboard for typing a Wi-Fi password on the Core2 itself.
// Pure logic + geometry so it's unit tested; Renderer draws it from the same numbers.
#pragma once

#include <string>

namespace latido {

class Keyboard {
 public:
  static const int kShift = -1, kPage = -2, kDel = -3, kOk = -4;
  // Full screen: the typed text on top, then four 40 px rows and the bottom row.
  static const int kTop = 46, kRowH = 40, kKeyW = 32, kBottomY = 206, kBottomH = 34;
  static const size_t kMaxLen = 64;

  enum class Result { None, Typed, Done };

  void reset() { text_.clear(); page_ = 0; }
  int page() const { return page_; }  // 0 = abc, 1 = ABC, 2 = symbols
  const std::string& text() const { return text_; }

  // Characters of row r (0..3) on the current page.
  const char* row(int r) const;
  static int rowX(int keys) { return (320 - keys * kKeyW) / 2; }

  // Key code under (x, y): a printable char, one of the k* specials, or 0.
  int keyAt(int x, int y) const;
  Result press(int code);

  // Bottom-row specials: x range for drawing.
  static void specialSpan(int code, int& x0, int& x1);

 private:
  std::string text_;
  int page_ = 0;
};

// Compares dotted versions numerically ("0.10.0" > "0.9.3"). Returns -1, 0 or 1.
int compareVersions(const std::string& a, const std::string& b);

}  // namespace latido
