#include "Renderer.h"

#include <cmath>
#include <cstring>

#include "FlatJson.h"  // appendUtf8
#include "Keyboard.h"
#include "Layout.h"
#include "TextFold.h"

namespace latido {

using namespace layout;

namespace {
const lgfx::IFont* kSmall = &fonts::efontJA_14;
const lgfx::IFont* kBody = &fonts::efontJA_16;

std::string fmtTime(int ms) {
  int s = ms < 0 ? 0 : (ms + 500) / 1000;
  char b[12];
  snprintf(b, sizeof(b), "%d:%02d", s / 60, s % 60);
  return b;
}

// Uppercases ASCII and Latin-1 letters (á -> Á) so labels match the pixel font.
std::string upper(const std::string& in) {
  std::string out;
  size_t i = 0;
  uint32_t cp;
  while (i < in.size()) {
    size_t st = i;
    if (!decodeUtf8(in, i, cp)) { i = st + 1; continue; }
    if (cp >= 'a' && cp <= 'z') cp -= 32;
    else if (cp >= 0xE0 && cp <= 0xFE && cp != 0xF7) cp -= 0x20;
    appendUtf8(out, cp);
  }
  return out;
}

std::string timeAgoUpper(int64_t s) { return upper(timeAgoEs(s)); }

// First n characters (not bytes), so accents are never cut in half.
std::string clip(const std::string& s, size_t n) {
  size_t i = 0, count = 0;
  uint32_t cp;
  while (i < s.size() && count < n) {
    size_t st = i;
    if (!decodeUtf8(s, i, cp)) i = st + 1;
    ++count;
  }
  return i < s.size() ? s.substr(0, i) + "." : s;
}
}  // namespace

uint16_t Renderer::col(char k) const {
  const char* p = strchr(art::kPaletteKeys, k);
  return p ? pal_[p - art::kPaletteKeys] : 0;
}

bool Renderer::begin() {
  canvas_.setColorDepth(16);
  canvas_.setPsram(true);
  lo_.setColorDepth(16);
  lo_.setPsram(true);
  if (!canvas_.createSprite(kW, kH) || !lo_.createSprite(160, 120)) return false;
  canvas_.setTextWrap(false);
  for (size_t i = 0; i < strlen(art::kPaletteKeys); ++i) {
    uint32_t c = art::kPalette[i];
    pal_[i] = canvas_.color565((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
  }
  for (auto& s : stars_) {
    s.x = static_cast<uint8_t>(rng_.next() % 160);
    s.y = static_cast<uint8_t>(12 + rng_.next() % 70);
    s.p = static_cast<uint8_t>(rng_.next() % 9);
  }
  ready_ = true;
  return true;
}

// ---------------------------------------------------------------- primitives

void Renderer::rect(int x, int y, int w, int h, char k) { lo_.fillRect(x, y, w, h, col(k)); }

void Renderer::circle(int cx, int cy, int r, char k) {
  for (int dy = -r; dy <= r; ++dy) {
    int w = static_cast<int>(std::floor(std::sqrt(static_cast<float>(r * r - dy * dy))));
    rect(cx - w, cy + dy, 2 * w + 1, 1, k);
  }
}

void Renderer::ring(int cx, int cy, int r, char k) {
  for (int a = 0; a < 360; a += 4) {
    float t = a * anim::kPi / 180.f;
    rect(cx + static_cast<int>(std::lround(std::cos(t) * r)), cy + static_cast<int>(std::lround(std::sin(t) * r)), 1, 1, k);
  }
}

void Renderer::line(int x0, int y0, int x1, int y1, char k) {
  int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
  for (int i = 0; i < 400; ++i) {
    if (x0 >= 0 && x0 < 160) rect(x0, y0, 1, 1, k);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void Renderer::sprite(const art::Sprite& s, int x, int y, int scale, bool flip) {
  for (int r = 0; r < s.h; ++r)
    for (int c = 0; c < s.w; ++c) {
      char k = s.px[r * s.w + c];
      int cx = flip ? s.w - 1 - c : c;
      if (k != '.') rect(x + cx * scale, y + r * scale, scale, scale, k);
    }
}

int Renderer::textW(const std::string& s, int scale) {
  int n = static_cast<int>(utf8Length(s));
  return n ? n * 6 * scale - scale : 0;
}

void Renderer::text(const std::string& str, int x, int y, char k, int s, int align) {
  std::string u = upper(str);
  if (align == 1) x -= textW(u, s) / 2;
  if (align == 2) x -= textW(u, s);
  size_t i = 0;
  uint32_t cp;
  while (i < u.size()) {
    size_t st = i;
    if (!decodeUtf8(u, i, cp)) { i = st + 1; continue; }
    const uint8_t* accent = nullptr;
    switch (cp) {
      case 0xC1: cp = 'A'; accent = art::kAcute; break;
      case 0xC9: cp = 'E'; accent = art::kAcute; break;
      case 0xCD: cp = 'I'; accent = art::kAcute; break;
      case 0xD3: cp = 'O'; accent = art::kAcute; break;
      case 0xDA: cp = 'U'; accent = art::kAcute; break;
      case 0xD1: cp = 'N'; accent = art::kTilde; break;
      case 0xDC: cp = 'U'; accent = art::kDiaeresis; break;
    }
    const uint8_t* rows = nullptr;
    for (unsigned g = 0; g < art::kFontCount; ++g) {
      if (art::kFont[g].cp == cp) { rows = art::kFont[g].rows; break; }
      if (art::kFont[g].cp == '?') rows = rows ? rows : art::kFont[g].rows;
    }
    if (rows) {
      for (int r = 0; r < 7; ++r)
        for (int c = 0; c < 5; ++c)
          if (rows[r] & (1 << (4 - c))) rect(x + c * s, y + r * s, s, s, k);
    }
    if (accent) {
      for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 5; ++c)
          if (accent[r] & (1 << (4 - c))) rect(x + c * s, y + (r - 2) * s, s, s, k);
    }
    x += 6 * s;
  }
}

void Renderer::hiText(const std::string& s, int x, int y, const lgfx::IFont* font, char k, int align) {
  canvas_.setFont(font);
  canvas_.setTextDatum(align == 1 ? middle_center : (align == 2 ? middle_right : middle_left));
  canvas_.setTextColor(col(k));
  canvas_.drawString(foldForDisplay(s, false).c_str(), x, y);
}

// ---------------------------------------------------------------- frame

void Renderer::draw(const App& app) {
  if (!ready_) return;
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  float dt = last_ ? static_cast<float>(t - last_) : 16.f;
  if (dt > 100.f) dt = 100.f;
  last_ = t;

  if (v.incomingSeq != seenIncoming_) {
    seenIncoming_ = v.incomingSeq;
    if (v.screen == Screen::Incoming) particles_.burst(80, 56, 26, rng_, 1, 30, 90, 30);
  }
  if (v.lastSend.startMs && v.lastSend.startMs != seenSend_) {
    seenSend_ = v.lastSend.startMs;
    particles_.burst(80, 54, 16, rng_, v.lastSend.kind == Kind::Heart ? 0 : 1, 25, 70, 40);
  }
  if (v.giftMs && v.giftMs != seenGift_) {
    seenGift_ = v.giftMs;
    particles_.burst(80, 100, 20, rng_, 1, 30, 90, 40);
  }
  if (v.screen == Screen::Gift && t - v.screenSinceMs >= 1600 && burstGift_ != v.giftId) {
    burstGift_ = v.giftId;  // the box bursts open
    particles_.burst(80, 52, 40, rng_, 1, 40, 120, 30);
    particles_.burst(80, 52, 14, rng_, 0, 30, 90, 30);
  }
  particles_.update(dt, 70.f);

  background(app);
  switch (v.screen) {
    case Screen::Home: home(app); break;
    case Screen::Recording: recording(app); break;
    case Screen::Incoming: incoming(app); break;
    case Screen::Inbox: inbox(app); break;
    case Screen::Player: player(app); break;
    case Screen::Ask: ask(app); break;
    case Screen::WifiList: wifiList(app); break;
    case Screen::WifiPass: wifiPass(app); break;
    case Screen::WifiJoin: wifiJoin(app); break;
    case Screen::Updating: updating(app); break;
    case Screen::Gift: gift(app); break;
    case Screen::Wallet: walletScreen(app); break;
    case Screen::CouponView: couponView(app); break;
    case Screen::Calling: calling(app); break;
    case Screen::Ringing: ringing(app); break;
    case Screen::InCall: inCall(app); break;
    case Screen::Usage: usageScreen(app); break;
  }
  particles();
  bool setup = v.screen == Screen::WifiList || v.screen == Screen::WifiPass || v.screen == Screen::WifiJoin ||
               v.screen == Screen::Updating || v.screen == Screen::Gift;  // the coupon needs the room
  if (!setup) hud(app);
  toast(app);

  lo_.pushRotateZoom(&canvas_, kW / 2, kH / 2, 0, 2, 2);  // nearest-neighbour 2x: the pixel look
  overlay(app);
  canvas_.pushSprite(0, 0);
}

// ---------------------------------------------------------------- chrome

void Renderer::background(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  rect(0, 0, 160, 120, '0');
  // Chispa lives in open space: no ground, and a second layer of stars fills the lower half.
  bool space = v.screen == Screen::Ask;
  if (!space) {
    rect(0, 84, 160, 36, '1');
    for (int x = 0; x < 160; x += 2) rect(x + ((x / 2) % 2), 82, 1, 1, '1');
  }
  for (int layer = 0; layer < (space ? 2 : 1); ++layer) {
    for (const auto& s : stars_) {
      int sx = layer ? (s.x * 7 + 53) % 160 : s.x, sy = layer ? s.y + 40 : s.y;
      int x = ((sx - static_cast<int>(t / 400)) % 160 + 160) % 160;
      if (sy < 120 && (static_cast<int>(t / 300) + s.p + layer * 4) % 9 > 1) rect(x, sy, 1, 1, s.p % 3 ? 'a' : '7');
    }
  }
  if (v.screen == Screen::Home && !v.quiet) {
    for (int k = -7; k <= 7; ++k) line(80 + k * 6, 84, 80 + k * 34, 120, '2');
    float ph = std::fmod(t / 900.f, 1.f);
    for (int i = 0; i < 6; ++i) {
      float f = (i + ph) / 6.f;
      rect(0, 84 + static_cast<int>(std::lround(36 * f * f)), 160, 1, '2');
    }
  }
  if (v.screen == Screen::Recording && (t / 500) % 2 == 0) {
    rect(0, 11, 160, 1, '3'); rect(0, 109, 160, 1, '3'); rect(0, 11, 1, 99, '3'); rect(159, 11, 1, 99, '3');
  }
}

void Renderer::hud(const App& app) {
  const ViewModel& v = app.view();
  rect(0, 0, 160, 11, 'b');
  rect(3, 4, 3, 3, v.peerOnline ? '5' : 'a');
  std::string name = upper(app.config().peerName);
  text(name, 9, 2, '7');
  int x = 9 + textW(name) + 5;
  if (v.peerMinute >= 0 && x < 70) {
    int h = v.peerMinute / 60;
    bool night = h < 6 || h >= 20;
    if (night) { circle(x + 2, 5, 2, '7'); rect(x + 3, 2, 3, 3, 'b'); } else circle(x + 2, 5, 2, '4');
    char b[8];
    snprintf(b, sizeof(b), "%d:%02d", h % 12 == 0 ? 12 : h % 12, v.peerMinute % 60);
    text(b, x + 7, 2, 'a');
  }
  if (v.bond.enabled && v.bond.known) rect(0, 10, 160 * v.bond.fuel / 100, 1, '4');  // shared fuel
  if (v.volume == 0) {  // silent: a reminder on every screen (the slider is on the home screen)
    rect(112, 4, 2, 3, '7'); rect(114, 3, 1, 5, '7'); rect(115, 2, 1, 7, '7');
    line(117, 3, 121, 7, '3'); line(121, 3, 117, 7, '3');
  }
  if (v.connected) {
    for (int i = 0; i < 3; ++i) rect(128 + i * 3, 8 - (i + 1) * 2, 2, (i + 1) * 2, '7');
  } else {
    text("X", 129, 2, '3');
  }
  rect(141, 2, 14, 7, 'a'); rect(142, 3, 12, 5, 'b'); rect(155, 4, 1, 3, 'a');
  if (v.battery >= 0) rect(142, 3, 12 * v.battery / 100, 5, v.battery <= 15 ? '3' : (v.charging ? '5' : '7'));
}

void Renderer::hints(const char* a, const char* b, const char* c) {
  const char* s[3] = {a, b, c};
  const int xs[3] = {27, 80, 133};
  for (int i = 0; i < 3; ++i)
    if (s[i] && s[i][0]) text(s[i], xs[i], 112, 'a', 1, 1);
}

void Renderer::badge(int x, int n) {
  if (n <= 0) return;
  circle(x, 115, 4, '3');
  text(std::to_string(n > 9 ? 9 : n), x - 2, 112, '7');
}

void Renderer::toast(const App& app) {
  const ViewModel& v = app.view();
  if (v.toast.empty()) return;
  float p = anim::progress(v.toastMs, v.nowMs, 250), out = anim::progress(v.toastMs + 2100, v.nowMs, 400);
  int y = static_cast<int>(std::lround(anim::lerp(-12.f, 14.f, anim::easeOutBack(p)) - 30.f * anim::easeInCubic(out)));
  int w = textW(upper(v.toast)) + 8;
  rect(80 - w / 2, y, w, 11, '4');
  text(v.toast, 80, y + 3, 'b', 1, 1);
}

void Renderer::particles() {
  const char tints[4] = {'3', '4', '6', '5'};
  for (const anim::Particle* p = particles_.begin(); p != particles_.end(); ++p) {
    if (!p->alive) continue;
    char k = p->age / p->life > 0.7f ? 'a' : tints[p->tint];
    int x = static_cast<int>(std::lround(p->x)), y = static_cast<int>(std::lround(p->y));
    if (p->shape == 0) { rect(x - 1, y, 3, 1, k); rect(x, y + 1, 1, 1, k); rect(x - 1, y - 1, 1, 1, k); rect(x + 1, y - 1, 1, 1, k); }
    else if (p->shape == 1) { rect(x - 1, y, 3, 1, k); rect(x, y - 1, 1, 3, k); }
    else rect(x, y, 1, 1, k);
  }
}

// ---------------------------------------------------------------- scenes

void Renderer::home(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  circle(80, 50, 27 + static_cast<int>(std::lround(anim::breathe(t, 2000) * 2)), 'c');
  circle(80, 50, 24, '3');
  circle(74, 43, 6, 'c');
  sprite(art::kMic, 70, 36, 2);
  soundControls(app);
  if (v.lastSend.startMs && t - v.lastSend.startMs < 900) {
    float e = anim::easeInCubic(anim::progress(v.lastSend.startMs, t, 900));
    int y = static_cast<int>(std::lround(anim::lerp(46.f, -20.f, e)));
    if (v.lastSend.kind == Kind::Heart) sprite(art::kHeart, 76, y); else sprite(art::kEnvelope, 66, y);
  }
  const char* status = nullptr;
  char k = 'a';
  const SendFx& ls = v.lastSend;
  bool pending = ls.state == SendState::Queued || ls.state == SendState::Uploading;
  if (ls.startMs && (t - ls.startMs <= 7000 || pending)) {
    switch (ls.state) {
      case SendState::Queued: status = "SE ENVIAR\xC3\x81 AL CONECTAR"; break;
      case SendState::Uploading:
      case SendState::Sent: status = "ENVIANDO..."; break;
      case SendState::Relayed: status = "ENVIADO"; k = '7'; break;
      case SendState::Delivered: status = "ENTREGADO"; k = '5'; break;
      case SendState::Seen: status = ls.kind == Kind::Voice ? "\xC2\xA1LO ESCUCH\xC3\x93!" : "\xC2\xA1LO VIO!"; k = '4'; break;
      default: break;
    }
  }
  if (!status && !v.connected && t > 20000) {  // offline for a while: say how to pick another network
    status = (t / 2500) % 2 ? "SIN CONEXI\xC3\x93N" : "TOCA LA SE\xC3\x91AL PARA CAMBIAR WI-FI";
    k = '3';
  }
  if (status) text(status, 80, 82, k, 1, 1);
  else if ((t / 700) % 4 != 3) text("MANT\xC3\x89N PARA HABLAR", 80, 82, '7', 1, 1);
  if (v.bond.enabled) strip(app);
  bool papa = app.config().role == Role::Papa;
  hints("BUZ\xC3\x93N", v.bond.enabled ? "PREMIOS" : "",
        papa ? "USO" : (v.aiEnabled ? upper(v.aiName).c_str() : ""));
  badge(27 + textW("BUZ\xC3\x93N") / 2 + 6, app.unread());
}

// Volume slider right of the mic: a speaker with waves on top (loud), a crossed-out
// one at the bottom (silent). Geometry from Layout.h, halved.
void Renderer::soundControls(const App& app) {
  const ViewModel& v = app.view();
  const int tx = kVolX / 2, y0 = kVolY0 / 2, y1 = kVolY1 / 2;
  int ky = y1 - v.volume * (y1 - y0) / kVolumeSteps;
  bool silent = v.volume == 0;
  rect(tx - 2, y0, 4, y1 - y0 + 1, '1');
  if (!silent) rect(tx - 2, ky, 4, y1 - ky + 1, '4');
  circle(tx, ky, 5, 'b');
  circle(tx, ky, 4, silent ? 'a' : '7');
  // loud end, beside the top of the track
  int sx = tx + 7, sy = y0 - 2;
  rect(sx, sy + 1, 2, 3, '7'); rect(sx + 2, sy, 1, 5, '7'); rect(sx + 3, sy - 1, 1, 7, '7');
  rect(sx + 5, sy + 1, 1, 3, 'a'); rect(sx + 7, sy, 1, 5, 'a');
  // silent end, beside the bottom
  sy = y1 - 2;
  rect(sx, sy + 1, 2, 3, 'a'); rect(sx + 2, sy, 1, 5, 'a'); rect(sx + 3, sy - 1, 1, 7, 'a');
  line(sx + 5, sy, sx + 8, sy + 3, silent ? '3' : 'a'); line(sx + 8, sy, sx + 5, sy + 3, silent ? '3' : 'a');
}

void Renderer::recording(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs, held = t - v.recStartMs;
  if ((t / 400) % 2 == 0) circle(8, 18, 2, '3');
  text("REC", 13, 15, '3');
  text(fmtTime(static_cast<int>(held)), 80, 15, '7', 1, 1);
  text("0:30", 154, 15, 'a', 1, 2);
  const auto& lv = v.levels;
  for (int i = 0; i < 40; ++i) {
    int idx = static_cast<int>(lv.size()) - 40 + i;
    float l = idx >= 0 ? lv[static_cast<size_t>(idx)] : 0.f;
    int h = 1 + static_cast<int>(std::lround(l * 28));
    rect(20 + i * 3, 50 - h / 2, 2, h, l > 0.6f ? '4' : '3');
  }
  rect(20, 76, 120, 4, '1');
  rect(20, 76, static_cast<int>(120 * anim::clamp01(held / static_cast<float>(kMaxNoteMs))), 4, '4');
  text("SUELTA PARA ENVIAR", 80, 88, '7', 1, 1);
  text("BOT\xC3\x93N: CANCELAR", 80, 112, 'a', 1, 1);
}

void Renderer::incoming(const App& app) {
  const ViewModel& v = app.view();
  if (app.inbox().empty()) return;
  const InboxItem& m = app.inbox()[0];
  uint32_t t = v.nowMs;
  int y = static_cast<int>(std::lround(anim::lerp(-16.f, 14.f, anim::easeOutBack(anim::progress(v.screenSinceMs, t, 350)))));
  rect(14, y, 132, 13, '3');
  text(m.kind == Kind::Heart ? "\xC2\xA1UN CORAZ\xC3\x93N!" : "\xC2\xA1NUEVO MENSAJE!", 80, y + 4, '4', 1, 1);
  text("DE " + upper(app.config().peerName), 80, 32, 'a', 1, 1);
  int bob = static_cast<int>(std::lround(std::sin(t / 220.f) * 2));
  if (m.kind == Kind::Heart) {
    int s = 3 + static_cast<int>((t / 300) % 2);
    sprite(art::kHeart, 80 - 9 * s / 2, 52 - 8 * s / 2 + bob, s);
  } else {
    sprite(art::kEnvelope, 59, 44 + bob, 3);
  }
  if (m.kind == Kind::Voice) {
    if ((t / 600) % 3 != 2) text("TOCA PARA ESCUCHAR", 80, 92, '7', 1, 1);
    text(fmtTime(m.ms), 80, 102, 'a', 1, 1);
  } else {
    text("TOCA PARA CERRAR", 80, 96, '7', 1, 1);
  }
}

void Renderer::player(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  int ms = 0;
  bool tts = false;
  for (const auto& m : app.inbox())
    if (m.blob == v.playBlob) { ms = m.ms; tts = m.tts; }
  text(upper(app.config().peerName) + (tts ? " (ESCRITO)" : ""), 80, 16, '7', 1, 1);
  sprite(art::kSpeaker, 24, 34, 3);
  for (int i = 0; i < 10; ++i) {
    int h = v.playLoading ? 2 : 3 + static_cast<int>(std::lround(std::fabs(std::sin(t / (90.f + i * 23) + i * 1.7f)) * 22));
    rect(72 + i * 7, 52 - h / 2, 5, h, i % 2 ? '5' : '6');
  }
  rect(20, 82, 120, 4, '1');
  rect(20, 82, static_cast<int>(120 * v.playProgress), 4, '5');
  text(v.playLoading ? std::string("CARGANDO...") : fmtTime(static_cast<int>(ms * v.playProgress)) + " / " + fmtTime(ms), 80, 92, 'a', 1, 1);
  text("TOCA PARA PARAR", 80, 112, 'a', 1, 1);
}

void Renderer::inbox(const App& app) {
  const ViewModel& v = app.view();
  const auto& items = app.inbox();
  for (int r = 0; r < kInboxRows; ++r) {
    int i = v.inboxPage * kInboxRows + r;
    if (i >= static_cast<int>(items.size())) break;
    const InboxItem& m = items[static_cast<size_t>(i)];
    int y = 13 + r * 23;
    rect(3, y, 154, 21, v.pressedRow == i ? '2' : '1');
    if (m.kind == Kind::Heart) sprite(art::kHeart, 8, y + 6); else sprite(art::kEnvelope, 6, y + 5);
    std::string label = m.kind == Kind::Voice ? "MENSAJE " + fmtTime(m.ms)
                        : m.kind == Kind::Heart ? std::string("CORAZ\xC3\x93N") : clip(m.txt, 19);
    text(label, 25, y + 4, m.seen ? 'a' : '7');
    std::string ago = (m.ts > 0 && v.nowEpoch > 0) ? timeAgoUpper(v.nowEpoch - m.ts) : std::string();
    text(ago + (m.tts ? " - ESCRITO" : ""), 25, y + 13, 'a');
    if (!m.seen) rect(149, y + 8, 4, 4, '3');
  }
  int pages = app.inboxPages();
  if (pages > 1)
    for (int p = 0; p < pages; ++p) rect(80 - pages * 3 + p * 6, 106, 3, 2, p == v.inboxPage ? '4' : 'a');
  hints(v.inboxPage > 0 ? "< ANTES" : "", "VOLVER", v.inboxPage + 1 < pages ? "M\xC3\x81S >" : "");
}

void Renderer::ask(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  AskPhase ph = v.askPhase;
  if (askConversation(v)) {  // the chat fills the screen (drawn in overlay); only the button labels here
    bool scroll = askLines_ > askVisible_;
    hints(scroll ? "SUBIR" : "", "SALIR", scroll ? "BAJAR" : "");
    return;
  }
  int bob = static_cast<int>(std::lround(std::sin(t / 400.f) * 2)), rx = 56, ry = 12 + bob, s = 3;
  if (ph == AskPhase::Thinking && (t / 150) % 2) sprite(art::kSpark, rx + 22, ry - 5);
  sprite(art::kRobot, rx, ry, s);
  int vx = rx + 4 * s, vy = ry + 8 * s;  // visor interior
  const int eyes[2] = {1, 5};
  if (ph == AskPhase::Idle || ph == AskPhase::Answer) {
    bool blink = t % 3000 < 120;
    for (int ex : eyes) rect(vx + ex * s, vy + (blink ? s : 0), 2 * s, (blink ? 1 : 2) * s, '6');
  } else if (ph == AskPhase::Recording) {
    for (int ex : eyes) rect(vx + ex * s, vy, 2 * s, 3 * s, '4');
    ring(80, ry + 24, 30 + static_cast<int>((t / 120) % 4) * 3, '4');
  } else if (ph == AskPhase::Thinking) {
    int pos = static_cast<int>(std::lround((std::sin(t / 180.f) + 1) * 3));
    rect(vx + pos * s, vy + s, 2 * s, s, '8');
  } else if (ph == AskPhase::Speaking) {
    for (int ex : eyes) { rect(vx + ex * s, vy + s, 2 * s, s, '5'); rect(vx + ex * s + (ex == 1 ? 0 : s), vy, s, s, '5'); }
    if ((t / 110) % 2) rect(rx + 6 * s, ry + 13 * s, 4 * s, s, 'c');
  } else {
    for (int ex : eyes) {
      rect(vx + ex * s, vy, s, s, '3'); rect(vx + (ex + 1) * s, vy + s, s, s, '3'); rect(vx + ex * s, vy + 2 * s, s, s, '3');
      rect(vx + (ex + 1) * s, vy, s, s, '3'); rect(vx + (ex + 1) * s, vy + 2 * s, s, s, '3');
    }
  }
  std::string name = upper(v.aiName);
  if (ph == AskPhase::Idle) {
    text("PREG\xC3\x9ANTALE A " + name, 80, 68, '7', 1, 1);
    text("MANT\xC3\x89N Y HABLA", 80, 80, 'a', 1, 1);
  } else if (ph == AskPhase::Recording) {
    text("TE ESCUCHO...", 80, 70, '4', 1, 1);
  } else if (ph == AskPhase::Thinking) {
    text("PENSANDO" + std::string((t / 300) % 4, '.'), 50, 70, '8');
  }
  hints("", "SALIR", "");
}

// The rocket between the two cities. Fuel = flame size; position = trip progress.
void Renderer::strip(const App& app) {
  const ViewModel& v = app.view();
  const BondView& b = v.bond;
  uint32_t t = v.nowMs;
  rect(0, 93, 160, 15, '0');
  rect(0, 93, 160, 1, '2');
  sprite(art::kCity, 2, 98);
  sprite(art::kMountains, 146, 100);
  bool toBogota = b.trips % 2 == 0;
  float p = b.pos / 1000.f;
  int rx = static_cast<int>(std::lround(toBogota ? anim::lerp(14.f, 134.f, p) : anim::lerp(134.f, 14.f, p)));
  for (int x = 15; x < 144; x += 3) {
    bool done = toBogota ? x < rx : x > rx + 10;
    rect(x, 101, 1, 1, done ? '4' : '2');
  }
  if (app.giftsToReveal() > 0) {
    int bob = static_cast<int>((t / 250) % 2);
    sprite(art::kGift, 74, 94 - bob);
    if ((t / 400) % 2) text("\xC2\xA1" "ABRE!", 98, 97, '4');
    return;
  }
  int y = 99 + static_cast<int>(std::lround(std::sin(t / 300.f)));
  if (b.mode == BondMode::Paused) {
    sprite(art::kRocket, rx, y, 1, !toBogota);
    text("PAUSA", 80, 95, 'a', 1, 1);
    return;
  }
  int flame = 1 + b.fuel / 25 + static_cast<int>((t / 90) % 2);
  for (int i = 0; i < flame; ++i)
    rect(toBogota ? rx + 1 - i : rx + 10 + i, y + 2, 1, 1, i < 2 ? '4' : '9');
  sprite(art::kRocket, rx, y, 1, !toBogota);
  if (b.mode == BondMode::Visit) text("\xE2\x99\xA5", rx + 3, y - 8, '3');
  if (b.waiting && (t / 500) % 2) text("\xC2\xA1" "LISTO!", 80, 95, '4', 1, 1);
}

void Renderer::gift(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs, e = t - v.screenSinceMs;
  if (e < 1600) {
    int y = static_cast<int>(std::lround(anim::lerp(-40.f, 34.f, anim::easeOutBack(anim::progress(v.screenSinceMs, t, 600)))));
    int shake = e > 600 ? static_cast<int>(std::lround(std::sin(t / 25.f) * (1 + (e - 600) / 300.f))) : 0;
    sprite(art::kGift, 58 + shake, y, 4);
    text("\xC2\xA1UN REGALO!", 80, 16, '4', 1, 1);
    return;
  }
  if (e < 1800) {
    for (int r = 4; r < 70; r += 9) ring(80, 52, r + static_cast<int>((e - 1600) / 6), '4');
  }
  text("\xC2\xA1GANASTE UN VALE!", 80, 4, '4', 1, 1);
  if (e >= 1800 && (t / 600) % 3 != 2) text("TOCA PARA GUARDARLO", 80, 106, '7', 1, 1);
}

void Renderer::walletScreen(const App& app) {
  const ViewModel& v = app.view();
  auto w = app.wallet();
  if (w.empty()) {
    sprite(art::kGift, 69, 30, 2);
    text("A\xC3\x9AN NO HAY VALES", 80, 60, '7', 1, 1);
    text("CUANDO EL COHETE LLEGUE", 80, 74, 'a', 1, 1);
    text("TRAER\xC3\x81 UN VALE AQU\xC3\x8D", 80, 84, 'a', 1, 1);
    hints("", "VOLVER", "");
    return;
  }
  for (int r = 0; r < kInboxRows; ++r) {
    int i = v.walletPage * kInboxRows + r;
    if (i >= static_cast<int>(w.size())) break;
    const Coupon& c = *w[static_cast<size_t>(i)];
    int y = 13 + r * 23;
    bool used = c.state == CouponState::Used;
    rect(3, y, 154, 21, v.pressedRow == i ? '2' : '1');
    sprite(art::kGift, 6, y + 6);
    text(clip(c.title, 21), 21, y + 4, used ? 'a' : '7');
    const char* state = used ? "USADO" : (c.state == CouponState::Pending ? "ESPERANDO" : "LISTO");
    text(std::string(c.tagAbuela ? "CON LA ABUELA" : "CON PAP\xC3\x81") + " - " + state, 21, y + 13,
         used ? 'a' : (c.state == CouponState::Pending ? '4' : '5'));
  }
  int pages = app.walletPages();
  if (pages > 1)
    for (int p = 0; p < pages; ++p) rect(80 - pages * 3 + p * 6, 106, 3, 2, p == v.walletPage ? '4' : 'a');
  hints(v.walletPage > 0 ? "< ANTES" : "", "VOLVER", v.walletPage + 1 < pages ? "M\xC3\x81S >" : "");
}

void Renderer::couponView(const App& app) {
  const ViewModel& v = app.view();
  const Coupon* c = app.coupon(v.couponId);
  if (!c) return;
  if (c->state == CouponState::Pending) {
    if ((v.nowMs / 500) % 2) text("ESPERANDO A " + upper(app.config().peerName) + "...", 80, 98, '4', 1, 1);
  } else if (c->state == CouponState::Used) {
    text("\xC2\xA1YA LO USASTE!", 80, 98, 'a', 1, 1);
  }
  hints("", "VOLVER", "");
}

// ---------------------------------------------------------------- calls

void Renderer::calling(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs, e = t - v.screenSinceMs;
  for (int i = 0; i < 3; ++i) {
    int r = 24 + static_cast<int>((e / 40 + i * 12) % 36);
    ring(80, 50, r, r < 44 ? '5' : '2');
  }
  circle(80, 50, 22, '5');
  sprite(art::kPhone, 68, 38, 2);
  text("LLAMANDO A " + upper(app.config().peerName) + std::string((t / 400) % 4, '.'), 80, 82, '7', 1, 1);
  hints("", "COLGAR", "");
}

void Renderer::ringing(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  int y = static_cast<int>(std::lround(anim::lerp(-12.f, 14.f, anim::easeOutBack(anim::progress(v.screenSinceMs, t, 350)))));
  text("\xC2\xA1" + upper(app.config().peerName) + " TE LLAMA!", 80, y, '4', 1, 1);
  int pulse = static_cast<int>(std::lround(anim::breathe(t, 700) * 3));
  circle(80, 50, 25 + pulse, '2');
  circle(80, 50, 23, '5');
  int shake = static_cast<int>(std::lround(std::sin(t / 30.f) * ((t / 600) % 2 ? 2 : 0)));
  sprite(art::kPhone, 68 + shake, 38, 2);
  if ((t / 500) % 3 != 2) text("TOCA PARA CONTESTAR", 80, 82, '7', 1, 1);
  hints("", "NO CONTESTAR", "");
}

void Renderer::inCall(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  std::string peer = upper(app.config().peerName);
  int secs = static_cast<int>((t - v.callConnectedMs) / 1000);
  char clock[12];
  snprintf(clock, sizeof(clock), "%d:%02d", secs / 60, secs % 60);
  text("EN LLAMADA", 6, 14, '5');
  text(clock, 154, 14, 'a', 1, 2);
  switch (v.floor) {
    case Floor::None:
      circle(80, 50, 24, '5');
      sprite(art::kMic, 70, 36, 2);
      text("MANT\xC3\x89N PARA HABLAR", 80, 82, '7', 1, 1);
      break;
    case Floor::Requested:
      circle(80, 50, 24, '4');
      sprite(art::kMic, 70, 36, 2);
      text("UN MOMENTO...", 80, 82, '4', 1, 1);
      break;
    case Floor::Mine: {
      circle(80, 50, 26 + static_cast<int>(std::lround(anim::breathe(t, 600) * 2)), 'c');
      circle(80, 50, 24, '3');
      sprite(art::kMic, 70, 36, 2);
      text("SUELTA PARA ESCUCHAR", 80, 82, '7', 1, 1);
      const auto& lv = v.levels;
      for (int i = 0; i < 20; ++i) {
        int idx = static_cast<int>(lv.size()) - 20 + i;
        int h = 1 + static_cast<int>(std::lround((idx >= 0 ? lv[static_cast<size_t>(idx)] : 0.f) * 10));
        rect(40 + i * 4, 98 - h / 2, 2, h, '3');
      }
      break;
    }
    case Floor::Theirs: {
      sprite(art::kSpeaker, 30, 34, 3);
      for (int i = 0; i < 8; ++i) {
        float l = v.peerLevel * (0.6f + 0.4f * std::fabs(std::sin(t / (80.f + i * 17) + i)));
        int h = 2 + static_cast<int>(std::lround(anim::clamp01(l) * 30));
        rect(78 + i * 7, 50 - h / 2, 5, h, i % 2 ? '5' : '6');
      }
      text(peer + " EST\xC3\x81 HABLANDO", 80, 82, '5', 1, 1);
      break;
    }
  }
  hints("", "COLGAR", "");
}

void Renderer::setupTitle(const char* s) {
  rect(0, 0, 160, 11, 'b');
  text(s, 80, 2, '4', 1, 1);
}

void Renderer::wifiList(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  setupTitle("ELIGE TU WI-FI");
  if (v.scanning) {
    for (int i = 0; i < 8; ++i) {
      float a = i / 8.f * 2 * anim::kPi + t / 200.f;
      rect(80 + static_cast<int>(std::lround(std::cos(a) * 8)), 50 + static_cast<int>(std::lround(std::sin(a) * 8)), 2, 2, i == 0 ? '4' : 'a');
    }
    text("BUSCANDO REDES...", 80, 70, '7', 1, 1);
    return;
  }
  for (int r = 0; r < kWifiRows; ++r) {
    int i = v.wifiPage * kWifiRows + r;
    if (i >= static_cast<int>(v.networks.size())) break;
    const WifiNet& n = v.networks[static_cast<size_t>(i)];
    int y = 13 + r * 18;
    rect(3, y, 154, 16, v.pressedRow == i ? '2' : '1');
    int bars = n.rssi > -60 ? 3 : (n.rssi > -75 ? 2 : 1);
    for (int b = 0; b < 3; ++b) rect(144 + b * 3, y + 12 - (b + 1) * 3, 2, (b + 1) * 3, b < bars ? '7' : '2');
    if (n.secure) sprite(art::kLock, 134, y + 5);
    if (!v.wifiCurrent.empty() && n.ssid == v.wifiCurrent) {  // the network it's on now
      line(124, y + 8, 126, y + 10, '5'); line(126, y + 10, 130, y + 5, '5');
    }
  }
  if (v.networks.empty()) text("NO HAY REDES", 80, 50, 'a', 1, 1);
  hints("BUSCAR", "SALIR", app.wifiPages() > 1 ? "M\xC3\x81S" : "");
}

void Renderer::wifiPass(const App&) {}  // the keyboard fills the screen (drawn in overlay)

void Renderer::wifiJoin(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  setupTitle("WI-FI");
  if (v.join == JoinState::Joining) {
    for (int i = 0; i < 8; ++i) {
      float a = i / 8.f * 2 * anim::kPi + t / 200.f;
      rect(80 + static_cast<int>(std::lround(std::cos(a) * 10)), 46 + static_cast<int>(std::lround(std::sin(a) * 10)), 2, 2, i == 0 ? '4' : 'a');
    }
    text("CONECTANDO...", 80, 70, '7', 1, 1);
  } else if (v.join == JoinState::Ok) {
    circle(80, 46, 14, '5');
    line(73, 46, 78, 52, 'b'); line(78, 52, 88, 40, 'b'); line(73, 47, 78, 53, 'b'); line(78, 53, 88, 41, 'b');
    text("\xC2\xA1" "CONECTADO!", 80, 70, '5', 1, 1);
  } else {
    circle(80, 46, 14, '3');
    line(74, 40, 86, 52, '7'); line(86, 40, 74, 52, '7');
    text("NO SE PUDO CONECTAR", 80, 70, '3', 1, 1);
    text("TOCA PARA REVISAR LA CLAVE", 80, 84, '7', 1, 1);
  }
}

void Renderer::usageScreen(const App& app) {
  const ViewModel& v = app.view();
  text("USO DE LA IA HOY", 80, 14, '4', 1, 1);
  if (!v.usage.loaded) text(v.usage.failed ? "NO SE PUDO LEER" : "CARGANDO...", 80, 56, v.usage.failed ? '3' : '7', 1, 1);
  hints("RECARGAR", "SALIR", "");
}

void Renderer::updating(const App& app) {
  setupTitle("ACTUALIZANDO");
  rect(20, 56, 120, 6, '1');
  rect(20, 56, static_cast<int>(120 * app.view().updateProgress), 6, '5');
  text("NO LO APAGUES", 80, 72, '7', 1, 1);
}

// ---------------------------------------------------------------- full-res overlays

bool Renderer::askConversation(const ViewModel& v) {
  return !v.askLog.empty() || v.askPhase == AskPhase::Speaking || v.askPhase == AskPhase::Answer ||
         v.askPhase == AskPhase::Error;
}

// The conversation with Chispa: every question and answer since the screen opened,
// in rows of equal height between the status bar and the button labels. The App
// owns the scroll position (askTop); this reports the layout back through
// askLines()/askVisible()/askLastStart() so it can follow the voice and clamp.
void Renderer::askChat(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  auto measure = [this](const std::string& s) { return static_cast<int>(canvas_.textWidth(s.c_str())); };
  struct Row { std::string s; const lgfx::IFont* f; char k; };
  std::vector<Row> rows;
  const int textW = 272;
  int lastStart = 0;
  auto add = [&](const std::string& s, const lgfx::IFont* f, char k) {
    canvas_.setFont(f);
    for (auto& l : wrapText(foldForDisplay(s, false), textW, measure)) rows.push_back({l, f, k});
  };
  for (size_t i = 0; i < v.askLog.size(); ++i) {
    if (i) rows.push_back({"", kSmall, 'a'});  // gap between turns
    lastStart = static_cast<int>(rows.size());
    const auto& turn = v.askLog[i];
    add("T\xC3\xBA: " + (turn.q.empty() ? std::string("...") : turn.q), kSmall, 'a');
    add(turn.a, kBody, turn.failed ? '3' : 'b');
  }
  if (v.askPhase == AskPhase::Recording || v.askPhase == AskPhase::Thinking) {
    rows.push_back({"", kSmall, 'a'});
    lastStart = static_cast<int>(rows.size());
    rows.push_back({v.askPhase == AskPhase::Recording ? "Te escucho..." : "Pensando" + std::string((t / 300) % 4, '.'),
                    kSmall, v.askPhase == AskPhase::Recording ? '4' : '8'});
  } else if (v.askPhase == AskPhase::Answer || v.askPhase == AskPhase::Error) {
    rows.push_back({"", kSmall, 'a'});
    rows.push_back({"Mant\xC3\xA9n la pantalla para preguntar m\xC3\xA1s", kSmall, 'a'});
  }

  const int top = kAskTextTop, rowH = 19;
  const int visible = (kAskTextBottom - top) / rowH;
  askLines_ = static_cast<int>(rows.size());
  askVisible_ = visible;
  askLastStart_ = lastStart;

  canvas_.fillRoundRect(6, top - 4, 308, kAskTextBottom - top + 8, 10, col('7'));
  for (int i = 0; i < visible; ++i) {
    int r = v.askTop + i;
    if (r < 0 || r >= askLines_) continue;
    const Row& row = rows[static_cast<size_t>(r)];
    if (!row.s.empty()) hiText(row.s, 18, top + i * rowH + rowH / 2, row.f, row.k);
  }
  if (askLines_ > visible) {  // scrollbar
    int trackH = kAskTextBottom - top, barH = std::max(12, trackH * visible / askLines_);
    int barY = top + (trackH - barH) * v.askTop / std::max(1, askLines_ - visible);
    canvas_.fillRoundRect(304, top, 4, trackH, 2, col('a'));
    canvas_.fillRoundRect(304, barY, 4, barH, 2, col('2'));
  }
}

void Renderer::overlay(const App& app) {
  const ViewModel& v = app.view();
  uint32_t t = v.nowMs;
  auto measure = [this](const std::string& s) { return static_cast<int>(canvas_.textWidth(s.c_str())); };

  if (v.screen == Screen::Incoming && !app.inbox().empty() && app.inbox()[0].kind == Kind::Text) {
    canvas_.fillRoundRect(24, 120, 272, 56, 10, col('7'));
    canvas_.setFont(kBody);
    auto lines = wrapText(foldForDisplay(app.inbox()[0].txt, false), 252, measure);
    for (size_t i = 0; i < lines.size() && i < 2; ++i) hiText(lines[i], 160, 138 + static_cast<int>(i) * 20, kBody, 'b', 1);
  }

  if (v.screen == Screen::Ask && askConversation(v)) askChat(app);

  if (v.screen == Screen::WifiList && !v.scanning) {
    for (int r = 0; r < kWifiRows; ++r) {
      int i = v.wifiPage * kWifiRows + r;
      if (i >= static_cast<int>(v.networks.size())) break;
      hiText(v.networks[static_cast<size_t>(i)].ssid.substr(0, 26), 16, (13 + r * 18) * 2 + 16, kBody, '7');
    }
  }

  if (v.screen == Screen::WifiPass) {
    const Keyboard& kb = app.keyboard();
    canvas_.fillRect(0, 0, kW, kH, col('0'));
    canvas_.fillRoundRect(4, 3, 312, 38, 8, col('7'));
    if (kb.text().empty()) {
      hiText("Clave de " + v.wifiSsid.substr(0, 22), 14, 22, kBody, 'a');
    } else {
      std::string shown = kb.text().size() > 22 ? "..." + kb.text().substr(kb.text().size() - 21) : kb.text();
      hiText(shown + ((t / 500) % 2 ? "|" : ""), 14, 22, &fonts::efontJA_24, 'b');
    }
    const int kh = Keyboard::kRowH - 4;
    for (int r = 0; r < 4; ++r) {
      const char* row = kb.row(r);
      int n = static_cast<int>(strlen(row)), x0 = Keyboard::rowX(n);
      int y = Keyboard::kTop + r * Keyboard::kRowH + 2;
      for (int i = 0; i < n; ++i) {
        bool pressed = v.pressedRow == static_cast<unsigned char>(row[i]);
        canvas_.fillRoundRect(x0 + i * Keyboard::kKeyW + 1, y, Keyboard::kKeyW - 2, kh, 5, col(pressed ? '4' : '2'));
        hiText(std::string(1, row[i]), x0 + i * Keyboard::kKeyW + Keyboard::kKeyW / 2, y + kh / 2,
               &fonts::efontJA_24, pressed ? 'b' : '7', 1);
      }
    }
    const int codes[5] = {Keyboard::kShift, Keyboard::kPage, ' ', Keyboard::kDel, Keyboard::kOk};
    for (int code : codes) {
      int a, b;
      Keyboard::specialSpan(code, a, b);
      const char* label = code == Keyboard::kShift ? (kb.page() == 1 ? "abc" : "ABC")
                          : code == Keyboard::kPage ? (kb.page() == 2 ? "abc" : "#+=")
                          : code == ' ' ? "espacio" : code == Keyboard::kDel ? "borrar" : "OK";
      bool ok = code == Keyboard::kOk;
      canvas_.fillRoundRect(a + 1, Keyboard::kBottomY + 1, b - a - 2, Keyboard::kBottomH - 4, 5,
                            col(ok ? '5' : (code != Keyboard::kShift && v.pressedRow == code ? '4' : '1')));
      hiText(label, (a + b) / 2, Keyboard::kBottomY + Keyboard::kBottomH / 2 - 1, kBody, ok ? 'b' : '7', 1);
    }
  }

  if (v.screen == Screen::Usage && v.usage.loaded) usagePanel(app);

  if (v.screen == Screen::WifiJoin) hiText(v.wifiSsid, 160, 186, kBody, 'a', 1);

  if (v.screen == Screen::Gift && t - v.screenSinceMs >= 1800) {
    const Coupon* c = app.coupon(v.giftId);
    if (c) {
      int y = static_cast<int>(std::lround(anim::lerp(240.f, 24.f, anim::easeOutBack(anim::progress(v.screenSinceMs + 1800, t, 450)))));
      couponCard(*c, y);
    }
  }
  if (v.screen == Screen::CouponView) {
    const Coupon* c = app.coupon(v.couponId);
    if (c) {
      couponCard(*c, 26);
      if (c->state == CouponState::Wallet) {
        bool pressed = v.pressedRow == -3;
        canvas_.fillRoundRect(kUseX0, kUseY0, kUseX1 - kUseX0, kUseY1 - kUseY0, 10, col(pressed ? 'c' : '3'));
        hiText("USAR ESTE VALE", 160, (kUseY0 + kUseY1) / 2, kBody, '7', 1);
      }
      if (c->state == CouponState::Used) {
        canvas_.drawRect(200, 120, 90, 30, col('3'));
        canvas_.drawRect(201, 121, 88, 28, col('3'));
        hiText("USADO", 245, 135, kBody, '3', 1);
      }
    }
  }
}

// Thousands with a dot, as in Colombia/Spain: 10.000
static std::string grouped(int n) {
  std::string d = std::to_string(n < 0 ? 0 : n), out;
  for (size_t i = 0; i < d.size(); ++i) {
    if (i && (d.size() - i) % 3 == 0) out.push_back('.');
    out.push_back(d[i]);
  }
  return out;
}

void Renderer::usagePanel(const App& app) {
  const ViewModel& v = app.view();
  const UsageInfo& u = v.usage;
  const int x = 14, w = 292;
  canvas_.fillRoundRect(8, 46, 304, 154, 10, col('1'));
  hiText(grouped(u.today), x + 6, 64, &fonts::efontJA_24, '7');
  hiText("de " + grouped(u.free) + " gratis", x + 6 + static_cast<int>(canvas_.textWidth(grouped(u.today).c_str())) + 8, 66, kBody, 'a');
  // bar: today against the free allowance, with the line where Chispa stops
  int bx = x + 4, by = 80, bw = w - 8, bh = 14;
  float f = u.free > 0 ? static_cast<float>(u.today) / u.free : 0.f;
  if (f > 1.f) f = 1.f;
  char k = f < 0.6f ? '5' : (f < 0.86f ? '4' : '3');
  canvas_.fillRoundRect(bx, by, bw, bh, 5, col('b'));
  if (f > 0) canvas_.fillRoundRect(bx, by, std::max(8, static_cast<int>(bw * f)), bh, 5, col(k));
  if (u.free > 0 && u.reserve > 0) {
    int sx = bx + bw * (u.free - u.reserve) / u.free;
    canvas_.fillRect(sx, by - 3, 2, bh + 6, col('7'));
  }
  char b[64];
  snprintf(b, sizeof(b), "%d%% de lo gratis de hoy", static_cast<int>(std::lround(f * 100)));
  hiText(b, x + 6, 106, kSmall, '7');
  snprintf(b, sizeof(b), "Chispa hoy: %d de %d preguntas", u.questions, u.dailyLimit);
  hiText(b, x + 6, 126, kBody, '7');
  snprintf(b, sizeof(b), "Este mes: US$%d.%02d", u.monthCents / 100, u.monthCents % 100);
  hiText(b, x + 6, 146, kBody, u.monthCents > 500 ? '4' : '5');
  hiText(u.monthCents > 500 ? "(m\xC3\xA1s de los 5 del plan)" : "(solo el plan)", x + 172, 147, kSmall, 'a');
  int64_t left = u.resetsAt > 0 && v.nowEpoch > 0 ? u.resetsAt - v.nowEpoch : -1;
  if (left >= 0) {
    snprintf(b, sizeof(b), "Se renueva en %d h %02d min", static_cast<int>(left / 3600), static_cast<int>(left / 60 % 60));
    hiText(b, x + 6, 166, kSmall, 'a');
  }
  hiText("Chispa para antes de la l\xC3\xADnea blanca", x + 6, 184, kSmall, 'a');
}

// A ticket: cream card with notches, "VALE POR:", the title, who it's with, and rarity dots.
void Renderer::couponCard(const Coupon& c, int y) {
  const int x = 20, w = 280, h = 148;
  canvas_.fillRoundRect(x, y, w, h, 10, col('7'));
  canvas_.fillCircle(x, y + h / 2, 10, col('0'));
  canvas_.fillCircle(x + w, y + h / 2, 10, col('0'));
  for (int dx = x + 16; dx < x + w - 16; dx += 8) canvas_.fillRect(dx, y + 30, 4, 1, col('a'));
  hiText("VALE POR:", x + 16, y + 17, kSmall, 'a');
  for (int i = 0; i <= c.tier; ++i) canvas_.fillCircle(x + w - 18 - i * 12, y + 17, 4, col('4'));
  auto measure = [this](const std::string& s) { return static_cast<int>(canvas_.textWidth(s.c_str())); };
  canvas_.setFont(&fonts::efontJA_24);
  auto lines = wrapText(foldForDisplay(c.title, false), w - 32, measure);
  if (lines.size() > 3) lines.resize(3);
  int top = y + 74 - static_cast<int>(lines.size()) * 14 + 14;
  for (size_t i = 0; i < lines.size(); ++i) hiText(lines[i], x + w / 2, top + static_cast<int>(i) * 28, &fonts::efontJA_24, 'b', 1);
  hiText(c.tagAbuela ? "Con la abuela" : "Con Pap\xC3\xA1", x + w / 2, y + h - 18, kSmall, 'c', 1);
  if (!c.note.empty() && c.state == CouponState::Wallet) hiText("Pap\xC3\xA1: " + c.note, 160, y + h + 2 > 182 ? 182 : y + h + 2, kSmall, 'a', 1);
}

}  // namespace latido
