#include "App.h"

#include <algorithm>
#include <cstdlib>

#include "FlatJson.h"
#include "Layout.h"
#include "TextFold.h"

namespace latido {

using namespace layout;

namespace {
SendState fromAck(AckState a) {
  switch (a) {
    case AckState::Relayed: return SendState::Relayed;
    case AckState::Delivered: return SendState::Delivered;
    default: return SendState::Seen;
  }
}
const char* kDemoId = "demo";
const char* kNoMessages = "A\xC3\xBAn no hay mensajes";        // Aún no hay mensajes
const char* kHoldToRecord = "Mant\xC3\xA9n presionado para grabar";  // Mantén presionado...
}  // namespace

App::App(const AppConfig& cfg, uint32_t seed) : cfg_(cfg), rng_(seed ? seed : 0x9E3779B9u) {}

// ================================================================ helpers

uint32_t App::mono(uint32_t now) {
  if (!clockSet_ || static_cast<int32_t>(now - clockMs_) > 0) clockMs_ = now;
  clockSet_ = true;
  return clockMs_;
}

void App::go(Screen s, uint32_t now) {
  if (vm_.demo && s != Screen::Gift && s != Screen::Wallet && s != Screen::CouponView) endDemo();
  vm_.screen = s;
  vm_.screenSinceMs = now;
  vm_.pressedRow = -1;
}

void App::emit(EffectType t, uint8_t arg, const std::string& a, const std::string& b) {
  Effect e;
  e.type = t;
  e.arg = arg;
  if (t == EffectType::SendFrame) e.frame = a; else { e.a = a; e.b = b; }
  fx_.push_back(e);
}

bool App::popEffect(Effect& out) {
  if (fx_.empty()) return false;
  out = fx_.front();
  fx_.pop_front();
  return true;
}

void App::toast(const std::string& s, uint32_t now) {
  vm_.toast = s;
  vm_.toastMs = now;
}

std::string App::newId() {
  static const char* digits = "0123456789abcdefghijklmnopqrstuvwxyz";
  auto next = [this]() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
  };
  uint32_t a = next(), b = next() ^ (++idCounter_ * 2654435761u);
  std::string id;
  for (int i = 0; i < 5; ++i) { id.push_back(digits[a % 36]); a /= 36; }
  for (int i = 0; i < 5; ++i) { id.push_back(digits[b % 36]); b /= 36; }
  return id;
}

int App::unread() const {
  int n = 0;
  for (const auto& m : inbox_) n += m.seen ? 0 : 1;
  return n;
}

int App::inboxPages() const {
  int n = static_cast<int>(inbox_.size());
  return n == 0 ? 1 : (n + kInboxRows - 1) / kInboxRows;
}

int App::wifiPages() const {
  int n = static_cast<int>(vm_.networks.size());
  return n == 0 ? 1 : (n + kWifiRows - 1) / kWifiRows;
}

bool App::inHomeButton(int x, int y) {
  int dx = x - kBtnX, dy = y - kHomeBtnY;
  return dx * dx + dy * dy <= kHomeBtnHitR * kHomeBtnHitR;
}

bool App::inButton(int x, int y) {
  int dx = x - kBtnX, dy = y - kBtnY;
  return dx * dx + dy * dy <= kBtnHitR * kBtnHitR;
}

bool App::inVolumeSlider(int x, int y) {
  return x >= kVolTrackX0 - kVolHitPadX && x < kVolTrackX1 + kVolHitPadX &&
         y >= kVolTrackY - kVolHitPadY && y < kVolTrackY + kVolHitPadY;
}

int App::volumeAt(int x) {
  if (x <= kVolTrackX0) return 0;
  if (x >= kVolTrackX1) return kVolumeSteps;
  int span = kVolTrackX1 - kVolTrackX0;
  return ((x - kVolTrackX0) * kVolumeSteps + span / 2) / span;  // nearest notch
}

// tick: a light vibration when the level moves (each notch while dragging).
void App::setVolumeLevel(int level, bool tick) {
  if (level < 0) level = 0;
  if (level > kVolumeSteps) level = kVolumeSteps;
  if (level == vm_.volume) return;
  vm_.volume = level;
  emit(EffectType::SetVolume, static_cast<uint8_t>(level));
  if (tick) emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
}

// dir +1: next page (comes in from the right), -1: previous. Wraps around.
void App::turnPage(int dir, uint32_t now) {
  vm_.homePageFrom = vm_.homePage;
  vm_.homePage = (vm_.homePage + dir + kHomePages) % kHomePages;
  vm_.homePageDir = dir;
  vm_.homePageMs = now;
  vm_.pressedRow = -1;
  emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
}

int App::inboxRowAt(int x, int y) const {
  if (x < 6 || x >= kW - 6 || y < kListTop || y >= kListTop + kInboxRows * kInboxRowH) return -1;
  int idx = vm_.inboxPage * kInboxRows + (y - kListTop) / kInboxRowH;
  return idx < static_cast<int>(inbox_.size()) ? idx : -1;
}

int App::wifiRowAt(int x, int y) const {
  if (x < 6 || x >= kW - 6 || y < kListTop || y >= kListTop + kWifiRows * kWifiRowH) return -1;
  int idx = vm_.wifiPage * kWifiRows + (y - kListTop) / kWifiRowH;
  return idx < static_cast<int>(vm_.networks.size()) ? idx : -1;
}

bool App::inStrip(int, int y) { return y >= kStripY0 && y < kStripY1; }
bool App::inUseButton(int x, int y) { return x >= kUseX0 && x < kUseX1 && y >= kUseY0 && y < kUseY1; }

std::vector<const Coupon*> App::wallet() const {
  std::vector<const Coupon*> out;
  for (const auto& c : coupons_) if (c.state != CouponState::Used) out.push_back(&c);
  for (const auto& c : coupons_) if (c.state == CouponState::Used) out.push_back(&c);
  return out;
}

const Coupon* App::coupon(const std::string& id) const {
  for (const auto& c : coupons_) if (c.id == id) return &c;
  return nullptr;
}

int App::walletPages() const {
  int n = static_cast<int>(coupons_.size());
  return n == 0 ? 1 : (n + kInboxRows - 1) / kInboxRows;
}

int App::walletRowAt(int x, int y) const {
  if (x < 6 || x >= kW - 6 || y < kListTop || y >= kListTop + kInboxRows * kInboxRowH) return -1;
  int idx = vm_.walletPage * kInboxRows + (y - kListTop) / kInboxRowH;
  return idx < static_cast<int>(coupons_.size()) ? idx : -1;
}

bool App::isQuietAt(int m) const {
  if (m < 0) return false;
  int s = cfg_.quietStartMin, e = cfg_.quietEndMin;
  if (s == e) return false;
  return s < e ? (m >= s && m < e) : (m >= s || m < e);
}

// Screens where a new message must not take over the display.
bool App::interruptible() const {
  switch (vm_.screen) {
    case Screen::Home:
    case Screen::Inbox:
    case Screen::Incoming:
    case Screen::Wallet:
    case Screen::CouponView:
      return true;
    case Screen::Ask:
      return vm_.askPhase == AskPhase::Idle || vm_.askPhase == AskPhase::Answer ||
             vm_.askPhase == AskPhase::Error;
    default:
      return false;
  }
}

// Screens the display may fall asleep on. Anything in progress (recording, playback,
// calls, Chispa thinking or speaking, an update, joining Wi-Fi) keeps it awake.
bool App::sleepable() const {
  return interruptible() || vm_.screen == Screen::Gift || vm_.screen == Screen::WifiList ||
         vm_.screen == Screen::WifiPass;
}

void App::wake(uint32_t now) {
  vm_.asleep = false;
  lastActivityMs_ = now;
}

void App::upgradeSend(SendState s, uint32_t now) {
  if (static_cast<uint8_t>(s) <= static_cast<uint8_t>(vm_.lastSend.state)) return;
  vm_.lastSend.state = s;
  if (s == SendState::Seen && !vm_.quiet) {
    toast(vm_.lastSend.kind == Kind::Voice ? "\xC2\xA1Lo escuch\xC3\xB3!" : "\xC2\xA1Lo vio!", now);
    emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Seen));
  }
}

// ================================================================ recording

void App::startRecording(RecPurpose p, uint32_t now) {
  vm_.recPurpose = p;
  vm_.recStartMs = now;
  vm_.levels.clear();
  emit(EffectType::StartRec, static_cast<uint8_t>(p));
  emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
  if (p == RecPurpose::Note) {
    go(Screen::Recording, now);
  } else {
    vm_.askPhase = AskPhase::Recording;
    vm_.askPhaseMs = now;
  }
}

void App::cancelRecording(uint32_t now) {
  emit(EffectType::StopRec, static_cast<uint8_t>(vm_.recPurpose), std::string());
  if (vm_.recPurpose == RecPurpose::Note) {
    go(Screen::Home, now);
  } else {
    vm_.askPhase = AskPhase::Idle;
    vm_.askPhaseMs = now;
  }
}

void App::stopRecording(uint32_t now) {
  uint32_t held = now - vm_.recStartMs;
  if (held < kMinRecMs) {
    cancelRecording(now);
    toast(kHoldToRecord, now);
    return;
  }
  std::string id = newId();
  emit(EffectType::StopRec, static_cast<uint8_t>(vm_.recPurpose), id,
       vm_.recPurpose == RecPurpose::Ask ? vm_.askSession : std::string());
  if (vm_.recPurpose == RecPurpose::Note) {
    SendFx s;
    s.startMs = now;
    s.id = id;
    s.kind = Kind::Voice;
    s.ms = static_cast<int>(held);
    s.state = SendState::Uploading;
    vm_.lastSend = s;
    go(Screen::Home, now);
    emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
    if (!vm_.quiet) emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Sent));
  } else {
    vm_.askId = id;
    vm_.askTimedOut = false;
    vm_.askPhase = AskPhase::Thinking;
    vm_.askPhaseMs = now;
    vm_.question.clear();
    vm_.answer.clear();
  }
}

void App::onMicLevel(float level) {
  if (level < 0.f) level = 0.f;
  if (level > 1.f) level = 1.f;
  vm_.levels.push_back(level);
  if (vm_.levels.size() > 40) vm_.levels.erase(vm_.levels.begin());
}

void App::onUploadDone(const std::string& id, bool ok, uint32_t now) {
  now = mono(now);
  if (vm_.lastSend.id != id) return;
  if (ok) {
    upgradeSend(SendState::Relayed, now);
  } else if (vm_.lastSend.state == SendState::Uploading) {
    vm_.lastSend.state = SendState::Queued;  // main.cpp keeps it and retries
  }
}

// ================================================================ input

void App::onButton(Btn b, uint32_t now) {
  now = mono(now);
  if (vm_.asleep) { wake(now); return; }  // first press only turns the screen on
  if (vm_.screen == Screen::PowerOff) return;
  lastActivityMs_ = now;
  if (vm_.screen == Screen::Boot) { go(afterBoot_, now); return; }  // any button skips the intro
  switch (vm_.screen) {
    case Screen::Home:
      if (b == Btn::A) {
        if (inbox_.empty()) { toast(kNoMessages, now); return; }
        vm_.inboxPage = 0;
        go(Screen::Inbox, now);
      } else if (b == Btn::B && cfg_.calls) {
        startCall(now);
      } else if (b == Btn::B) {  // the prizes from the rocket
        if (!vm_.bond.enabled) return;
        if (!reveal_.empty()) { showNextGift(now); return; }
        vm_.walletPage = 0;
        go(Screen::Wallet, now);
      } else if (cfg_.role == Role::Papa) {  // Papá's C: how much of the free AI allowance is used
        vm_.usage.loaded = false;
        vm_.usage.failed = false;
        emit(EffectType::FetchUsage);
        go(Screen::Usage, now);
      } else {
        if (!vm_.aiEnabled) return;
        if (vm_.quiet) { toast(vm_.aiName + " est\xC3\xA1 dormido", now); return; }  // está
        if (!vm_.connected) { toast("Sin conexi\xC3\xB3n", now); return; }        // conexión
        vm_.askPhase = AskPhase::Idle;
        vm_.askPhaseMs = now;
        vm_.askLog.clear();
        vm_.askSession = newId();
        vm_.askTop = 0;
        vm_.askScrollManual = false;
        go(Screen::Ask, now);
      }
      break;
    case Screen::Usage:
      // Read fresh each time the screen opens; B is the only button here.
      if (b == Btn::B) go(Screen::Home, now);
      else return;
      break;
    case Screen::Recording:
      cancelRecording(now);
      break;
    case Screen::Incoming:
      openItem(0, now);
      break;
    case Screen::Inbox:
      if (b == Btn::A && vm_.inboxPage > 0) --vm_.inboxPage;
      else if (b == Btn::C && vm_.inboxPage + 1 < inboxPages()) ++vm_.inboxPage;
      else if (b == Btn::B) go(Screen::Home, now);
      else return;
      break;
    case Screen::Player:
      leavePlayer(now);
      break;
    case Screen::Ask:
      if (b == Btn::A || b == Btn::C) {  // scroll the conversation
        if (vm_.askLines <= vm_.askVisible) return;
        vm_.askScrollManual = true;
        vm_.askTop += b == Btn::A ? -2 : 2;
        updateAskScroll();
        return;
      }
      if (vm_.askPhase == AskPhase::Recording) cancelRecording(now);
      if (vm_.askPhase == AskPhase::Speaking) emit(EffectType::StopPlay);
      vm_.askPhase = AskPhase::Idle;
      go(Screen::Home, now);
      break;
    case Screen::WifiList:
      if (b == Btn::A) { vm_.scanning = true; vm_.networks.clear(); vm_.wifiPage = 0; emit(EffectType::ScanWifi); }
      else if (b == Btn::C) vm_.wifiPage = (vm_.wifiPage + 1) % wifiPages();
      else go(Screen::Home, now);
      break;
    case Screen::WifiPass:
      if (b != Btn::B) return;
      go(Screen::WifiList, now);
      break;
    case Screen::WifiJoin:
      if (vm_.join == JoinState::Failed) go(Screen::WifiPass, now);
      else return;
      break;
    case Screen::Updating:
      return;
    case Screen::Gift:
      if (now - vm_.screenSinceMs < kGiftRevealMs) vm_.screenSinceMs = now - kGiftRevealMs;
      else if (!reveal_.empty()) showNextGift(now);
      else { vm_.walletPage = 0; go(Screen::Wallet, now); }  // saved: show where it went
      break;
    case Screen::Wallet:
      if (b == Btn::A && vm_.walletPage > 0) --vm_.walletPage;
      else if (b == Btn::C && vm_.walletPage + 1 < walletPages()) ++vm_.walletPage;
      else if (b == Btn::B) go(Screen::Home, now);
      else return;
      break;
    case Screen::CouponView:
      if (b != Btn::B) return;
      go(Screen::Wallet, now);
      break;
    case Screen::Calling:
      if (b != Btn::B) return;
      sendCall(CallAction::End, vm_.callId);
      go(Screen::Home, now);
      toast("Llamada cancelada", now);
      break;
    case Screen::Ringing:
      if (b != Btn::B) return;
      sendCall(CallAction::Decline, vm_.callId);
      go(Screen::Home, now);
      break;
    case Screen::InCall:
      if (b != Btn::B) return;
      sendCall(CallAction::End, vm_.callId);
      endCallLocal("Llamada terminada", now);
      break;
    case Screen::Boot:
    case Screen::PowerOff:
      break;  // handled above
  }
  emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
}

void App::onTouch(Touch phase, int x, int y, uint32_t now) {
  now = mono(now);
  if (vm_.screen == Screen::PowerOff) return;
  if (phase == Touch::Move) {
    // A finger that went down on the home screen turns the page once it has moved
    // kSwipeMinPx sideways (more sideways than up/down). If that press started a
    // voice note, the note is dropped silently: it is too short to send anyway.
    if (vm_.asleep || !tracking_ || swiped_) return;
    if (vm_.screen == Screen::Home && vm_.pressedRow == kPressVolSlider) {  // dragging the knob, not the page
      setVolumeLevel(volumeAt(x), true);
      return;
    }
    int dx = x - touchX0_, dy = y - touchY0_;
    if (std::abs(dx) < kSwipeMinPx || std::abs(dx) <= std::abs(dy)) return;
    if (vm_.screen == Screen::Recording && now - vm_.recStartMs < kMinRecMs) cancelRecording(now);
    if (vm_.screen != Screen::Home) { tracking_ = false; return; }
    swiped_ = true;
    lastActivityMs_ = now;
    turnPage(dx < 0 ? 1 : -1, now);  // finger moves left: the next page comes in from the right
    return;
  }
  if (vm_.asleep) {  // first touch only turns the screen on; its release is ignored too
    if (phase == Touch::Down) { wake(now); swallowTouchUp_ = true; }
    return;
  }
  if (swallowTouchUp_) {
    swallowTouchUp_ = false;
    if (phase == Touch::Up) return;
  }
  lastActivityMs_ = now;
  if (vm_.screen == Screen::Boot) {  // a tap skips the intro; its release does nothing
    if (phase == Touch::Down) { go(afterBoot_, now); swallowTouchUp_ = true; }
    return;
  }
  if (vm_.screen != Screen::Home && vm_.screen != Screen::Recording) tracking_ = false;
  switch (vm_.screen) {
    case Screen::Home:
      homeTouch(phase, x, y, now);
      break;
    case Screen::Gift:
      if (phase == Touch::Up) {
        if (now - vm_.screenSinceMs < kGiftRevealMs) vm_.screenSinceMs = now - kGiftRevealMs;  // skip to the coupon
        else if (!reveal_.empty()) showNextGift(now);
        else { vm_.walletPage = 0; go(Screen::Wallet, now); }  // saved: show where it went
      }
      break;
    case Screen::Wallet: {
      int row = walletRowAt(x, y);
      if (phase == Touch::Down) { vm_.pressedRow = row; break; }
      if (row < 0 || row != vm_.pressedRow) { vm_.pressedRow = -1; break; }
      vm_.couponId = wallet()[static_cast<size_t>(row)]->id;
      go(Screen::CouponView, now);
      break;
    }
    case Screen::CouponView:
      if (phase == Touch::Down && inUseButton(x, y)) { vm_.pressedRow = kPressUse; break; }
      if (phase == Touch::Up && vm_.pressedRow == kPressUse) {
        vm_.pressedRow = -1;
        if (inUseButton(x, y)) redeem(vm_.couponId, now);
      }
      break;
    case Screen::Recording:
      if (phase == Touch::Up) { tracking_ = false; stopRecording(now); }
      break;
    case Screen::Incoming:
      if (phase == Touch::Up) openItem(0, now);
      break;
    case Screen::Inbox: {
      int row = inboxRowAt(x, y);
      if (phase == Touch::Down) vm_.pressedRow = row;
      else if (row >= 0 && row == vm_.pressedRow) openItem(row, now);
      else vm_.pressedRow = -1;
      break;
    }
    case Screen::Player:
      if (phase == Touch::Up) leavePlayer(now);
      break;
    case Screen::Ask:
      // First question: hold the big button. Follow-ups: hold anywhere on the conversation.
      if (phase == Touch::Down &&
          ((vm_.askPhase == AskPhase::Idle && inButton(x, y)) ||
           vm_.askPhase == AskPhase::Answer || vm_.askPhase == AskPhase::Error)) {
        if (vm_.quiet || !vm_.aiEnabled) { go(Screen::Home, now); return; }
        vm_.askScrollManual = false;
        startRecording(RecPurpose::Ask, now);
      } else if (phase == Touch::Up && vm_.askPhase == AskPhase::Recording) {
        stopRecording(now);
      }
      break;
    case Screen::WifiList: {
      int row = wifiRowAt(x, y);
      if (phase == Touch::Down) { vm_.pressedRow = row; break; }
      if (row < 0 || row != vm_.pressedRow) { vm_.pressedRow = -1; break; }
      const WifiNet& n = vm_.networks[static_cast<size_t>(row)];
      vm_.wifiSsid = n.ssid;
      kb_.reset();
      if (n.secure) {
        go(Screen::WifiPass, now);
      } else {
        vm_.join = JoinState::Joining;
        emit(EffectType::JoinWifi, 0, n.ssid, std::string());
        go(Screen::WifiJoin, now);
      }
      break;
    }
    case Screen::WifiPass: {
      int key = kb_.keyAt(x, y);
      if (phase == Touch::Down) { vm_.pressedRow = key; break; }
      if (key == 0 || key != vm_.pressedRow) { vm_.pressedRow = -1; break; }
      vm_.pressedRow = -1;
      emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
      if (kb_.press(key) == Keyboard::Result::Done) {
        vm_.join = JoinState::Joining;
        emit(EffectType::JoinWifi, 0, vm_.wifiSsid, kb_.text());
        go(Screen::WifiJoin, now);
      }
      break;
    }
    case Screen::WifiJoin:
      if (phase == Touch::Up && vm_.join == JoinState::Failed) go(Screen::WifiPass, now);
      break;
    case Screen::Ringing:
      if (phase == Touch::Down && inButton(x, y)) {
        sendCall(CallAction::Accept, vm_.callId);
        vm_.floor = Floor::None;
        vm_.callConnectedMs = now;
        go(Screen::InCall, now);
      }
      break;
    case Screen::InCall:
      if (phase == Touch::Down && inButton(x, y)) {
        if (vm_.floor == Floor::Theirs) { toast(cfg_.peerName + " est\xC3\xA1 hablando", now); break; }
        if (vm_.floor != Floor::None) break;
        vm_.floor = Floor::Requested;
        vm_.floorMs = now;
        vm_.levels.clear();
        emit(EffectType::StartRec, static_cast<uint8_t>(RecPurpose::Call));  // starts buffering at once
        sendCall(CallAction::Talk, vm_.callId);
        emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
      } else if (phase == Touch::Up) {
        releaseFloor(now);
      }
      break;
    default:
      break;
  }
}

// The home screen. A press picks its target by position (Down); the release acts on
// whatever the press grabbed, unless the finger swiped to another page meanwhile.
// Only the record button acts on Down: push-to-talk must start at once.
void App::homeTouch(Touch phase, int x, int y, uint32_t now) {
  if (phase == Touch::Down) {
    tracking_ = true;
    swiped_ = false;
    touchX0_ = x;
    touchY0_ = y;
    int press = -1;
    if (x >= kWifiTapX0 && y < kWifiTapY1) press = kPressStatusWifi;  // signal + battery, every page
    else if (vm_.bond.enabled && inStrip(x, y)) press = kPressStrip;
    else if (y >= kPeekY0 && y < kPeekY1 && x < kPeekW) press = kPressPeekPrev;
    else if (y >= kPeekY0 && y < kPeekY1 && x >= kW - kPeekW) press = kPressPeekNext;
    else if (vm_.homePage == kPageRecord) {
      if (inHomeButton(x, y)) { startRecording(RecPurpose::Note, now); return; }
      if (offlineHint() && y >= kOfflineTapY0 && y < kStripY0) press = kPressOffline;
    } else if (vm_.homePage == kPageVolume) {
      if (inVolumeSlider(x, y)) {  // the knob jumps to the finger at once
        press = kPressVolSlider;
        emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
        setVolumeLevel(volumeAt(x), false);
      }
    } else if (vm_.homePage == kPageWifi) {
      if (y >= kPageTapY0 && y < kStripY0) press = kPressWifiPage;
    } else if (vm_.homePage == kPagePower) {
      if (inHomeButton(x, y)) { press = kPressPower; vm_.holdStartMs = now; }
    }
    vm_.pressedRow = press;
    return;
  }
  // Up
  int press = vm_.pressedRow;
  vm_.pressedRow = -1;
  bool swiped = swiped_;
  tracking_ = swiped_ = false;
  if (swiped || press == -1) return;
  switch (press) {
    case kPressStatusWifi:
    case kPressOffline:
    case kPressWifiPage:
      emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
      enterWifiSetup(now);
      break;
    case kPressStrip:
      if (!reveal_.empty()) showNextGift(now);
      else { vm_.walletPage = 0; go(Screen::Wallet, now); }
      emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
      break;
    case kPressPeekPrev: turnPage(-1, now); break;
    case kPressPeekNext: turnPage(1, now); break;
    case kPressVolSlider:  // let go: a beep at the new level (except at bedtime) so he hears how loud it is
      setVolumeLevel(volumeAt(x), true);
      if (vm_.volume > 0 && !vm_.quiet) emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::RecStart));
      break;
    case kPressPower:  // let go before the ring filled up
#ifdef LATIDO_LAUNCHER
      // Launcher builds (papá's device under the M5 Launcher): a tap goes back to the
      // Launcher, a hold still powers off. A hold given up halfway only shows the hint.
      if (now - vm_.holdStartMs < kLauncherTapMs) {
        emit(EffectType::StopPlay);
        emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Tap));
        emit(EffectType::Launcher);
        break;
      }
#endif
      toast("Mant\xC3\xA9n presionado para apagar", now);  // Mantén
      break;
    default:
      break;
  }
}

void App::onConnection(bool up, uint32_t now) {
  now = mono(now);
  vm_.connected = up;
  if (!up) {
    if (vm_.screen == Screen::Calling || vm_.screen == Screen::Ringing || vm_.screen == Screen::InCall)
      endCallLocal("Se cort\xC3\xB3 la llamada", now);
    vm_.peerOnline = false;
    for (auto& o : outbox_) o.sent = false;
    return;
  }
  Frame hello;
  hello.type = FrameType::Hello;
  hello.from = cfg_.role;
  hello.fw = cfg_.fw;
  emit(EffectType::SendFrame, 0, encodeFrame(hello));
  flushOutbox(now);
}

void App::onFrame(const std::string& json, uint32_t now) {
  now = mono(now);
  Frame f;
  if (!decodeFrame(json, f)) return;
  switch (f.type) {
    case FrameType::Msg: handleMsg(f, now); break;
    case FrameType::Ack: handleAck(f, now); break;
    case FrameType::Presence:
      if (f.role == peerOf(cfg_.role)) {
        vm_.peerOnline = f.online;
        if (f.seen > 0) vm_.peerSeen = f.seen;
      }
      break;
    case FrameType::Bond: handleBond(f, now); break;
    case FrameType::Coupon: handleCoupon(f, now); break;
    case FrameType::Redeem: break;
    case FrameType::Call: handleCall(f, now); break;
    case FrameType::Cfg:
      vm_.bond.enabled = f.bond;
      if (!f.bond && (vm_.screen == Screen::Wallet || vm_.screen == Screen::CouponView || vm_.screen == Screen::Gift))
        go(Screen::Home, now);
      vm_.aiEnabled = f.ai;
      if (!f.aiName.empty()) vm_.aiName = f.aiName;
      if (!f.ai && vm_.screen == Screen::Ask) {
        if (vm_.askPhase == AskPhase::Recording) cancelRecording(now);
        go(Screen::Home, now);
      }
      break;
    case FrameType::Wifi:
      emit(EffectType::SaveWifi, 0, f.ssid, f.pass);
      toast("Nueva red: " + f.ssid, now);
      break;
    case FrameType::Hello:
      break;
  }
}

// ================================================================ messaging

void App::queueAck(const std::string& id, Role to, AckState st) {
  Frame a;
  a.type = FrameType::Ack;
  a.id = id;
  a.from = cfg_.role;
  a.to = to;
  a.state = st;
  OutItem o;
  o.id = id;
  o.frame = encodeFrame(a);
  o.isAck = true;
  outbox_.push_back(o);
}

void App::flushOutbox(uint32_t now) {
  if (!vm_.connected) return;
  for (auto& o : outbox_) {
    if (o.sent) continue;
    emit(EffectType::SendFrame, 0, o.frame);
    o.sent = true;
    o.lastTryMs = now;
    if (!o.isAck && o.id == vm_.lastSend.id && vm_.lastSend.state == SendState::Queued) {
      vm_.lastSend.state = SendState::Sent;
    }
  }
  for (size_t i = outbox_.size(); i-- > 0;) {
    if (outbox_[i].isAck && outbox_[i].sent) outbox_.erase(outbox_.begin() + static_cast<long>(i));
  }
}

void App::handleMsg(const Frame& f, uint32_t now) {
  if (f.to != cfg_.role || f.from != peerOf(cfg_.role)) return;
  for (const auto& m : inbox_) {
    if (m.id == f.id) {  // relay redelivery: confirm again, show nothing
      queueAck(f.id, f.from, AckState::Delivered);
      flushOutbox(now);
      return;
    }
  }

  InboxItem item;
  item.id = f.id;
  item.from = f.from;
  item.kind = f.kind;
  item.lvl = f.lvl > 0 ? f.lvl : 1;
  item.txt = f.txt;
  item.blob = f.blob;
  item.ms = f.ms;
  item.tts = f.tts;
  item.ts = f.ts;
  item.rx = vm_.nowEpoch > 0 ? vm_.nowEpoch : f.ts;
  inbox_.insert(inbox_.begin(), item);
  while (inbox_.size() > cfg_.inboxCap) inbox_.pop_back();
  ++vm_.incomingSeq;

  if (f.kind == Kind::Voice) emit(EffectType::Fetch, 0, f.blob);  // download now, play instantly later
  queueAck(f.id, f.from, AckState::Delivered);
  flushOutbox(now);

  if (vm_.quiet || !interruptible()) return;  // badge only
  go(Screen::Incoming, now);
  lastActivityMs_ = now;
  emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Heartbeat));
  emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Incoming));
}

void App::handleAck(const Frame& f, uint32_t now) {
  if (f.state == AckState::Seen && f.from == cfg_.role) {  // heard on Papá's phone app
    heardElsewhere(f.id, now);
    return;
  }
  for (size_t i = outbox_.size(); i-- > 0;) {
    if (!outbox_[i].isAck && outbox_[i].id == f.id) outbox_.erase(outbox_.begin() + static_cast<long>(i));
  }
  if (vm_.lastSend.id == f.id) upgradeSend(fromAck(f.state), now);
}

void App::markSeen(int index, uint32_t now) {
  if (index < 0 || index >= static_cast<int>(inbox_.size())) return;
  InboxItem& m = inbox_[static_cast<size_t>(index)];
  if (m.seen) return;
  m.seen = true;
  queueAck(m.id, m.from, AckState::Seen);
  flushOutbox(now);
  emit(EffectType::Persist);
}

// The relay says this message was already heard on another of our endpoints (Papá's phone
// app): it stops counting as new here. No ack goes back (the other side already has it).
void App::heardElsewhere(const std::string& id, uint32_t now) {
  for (auto& m : inbox_) {
    if (m.id != id || m.seen) continue;
    m.seen = true;
    emit(EffectType::Persist);
    // Its "new message" screen has nothing left to announce.
    if (vm_.screen == Screen::Incoming && !inbox_.empty() && inbox_.front().id == id) go(Screen::Home, now);
    return;
  }
}

void App::openItem(int index, uint32_t now) {
  if (index < 0 || index >= static_cast<int>(inbox_.size())) return;
  const InboxItem& m = inbox_[static_cast<size_t>(index)];
  Screen from = vm_.screen;
  markSeen(index, now);
  if (m.kind != Kind::Voice) {
    if (from == Screen::Incoming) go(Screen::Home, now);
    return;
  }
  vm_.returnTo = (from == Screen::Inbox) ? Screen::Inbox : Screen::Home;
  vm_.playBlob = m.blob;
  vm_.playLoading = true;
  vm_.playProgress = 0.f;
  emit(EffectType::Play, 0, m.blob);
  go(Screen::Player, now);
}

void App::leavePlayer(uint32_t now) {
  emit(EffectType::StopPlay);
  vm_.playBlob.clear();
  go(vm_.returnTo, now);
}

void App::onPlayProgress(float p) {
  vm_.playLoading = false;
  vm_.playProgress = p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
  if (vm_.screen == Screen::Ask) updateAskScroll();
}

void App::onPlayDone(bool ok, uint32_t now) {
  now = mono(now);
  if (vm_.screen == Screen::Player) {
    vm_.playBlob.clear();
    go(vm_.returnTo, now);
    if (!ok) toast("No se pudo reproducir", now);
  } else if (vm_.screen == Screen::Ask && vm_.askPhase == AskPhase::Speaking) {
    vm_.askPhase = AskPhase::Answer;
    vm_.askPhaseMs = now;
  }
}

// ================================================================ rocket & coupons

void App::handleBond(const Frame& f, uint32_t now) {
  BondView& b = vm_.bond;
  bool newGift = b.known && f.gifts > b.gifts;
  b.known = true;
  b.fuel = f.fuel;
  b.pos = f.pos;
  b.trips = f.trips;
  b.gifts = f.gifts;
  b.waiting = f.waiting;
  b.mode = f.mode;
  if (newGift && cfg_.role == Role::Papa) {  // his coupons arrive as their own frames
    vm_.giftMs = now;
    toast("\xC2\xA1Nuevo regalo para " + cfg_.peerName + "!", now);
    if (!vm_.quiet) emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::LevelUp));
  }
}

void App::handleCoupon(const Frame& f, uint32_t now) {
  if (f.couponState == CouponState::Removed) { removeCoupon(f.id, now); return; }
  Coupon* c = nullptr;
  for (auto& x : coupons_) if (x.id == f.id) c = &x;
  bool fresh = c == nullptr;
  CouponState before = fresh ? CouponState::Wallet : c->state;
  if (fresh) {
    coupons_.insert(coupons_.begin(), Coupon());
    c = &coupons_.front();
    c->id = f.id;
  }
  c->title = f.title;
  c->tagAbuela = f.tagAbuela;
  c->tier = f.tier;
  c->note = f.note;
  c->state = f.couponState == CouponState::New ? CouponState::Wallet : f.couponState;
  // The relay has the redeem request: stop retrying it.
  for (size_t i = outbox_.size(); i-- > 0;)
    if (!outbox_[i].isAck && outbox_[i].id == f.id && f.couponState != CouponState::Wallet)
      outbox_.erase(outbox_.begin() + static_cast<long>(i));
  emit(EffectType::Persist);

  if (cfg_.role == Role::Papa) {  // read-only copy of his wallet; the bond frame celebrates new ones
    if (before != CouponState::Pending && c->state == CouponState::Pending) {
      toast(cfg_.peerName + " quiere usar un vale", now);
      if (!vm_.quiet) emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::LevelUp));
    }
    return;
  }
  if (f.couponState == CouponState::New && fresh) {
    reveal_.push_back(f.id);
    vm_.giftMs = now;
    if (!vm_.quiet && interruptible()) {
      showNextGift(now);
      emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Strong));
    }
  } else if (before == CouponState::Pending && c->state == CouponState::Used) {
    toast("\xC2\xA1Vale canjeado!", now);  // ¡Vale canjeado!
    if (!vm_.quiet) emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Seen));
  } else if (before == CouponState::Pending && c->state == CouponState::Wallet) {
    toast(c->note.empty() ? std::string("Ahora no, gu\xC3\xA1rdalo") : "Ahora no: " + c->note, now);
  }
}

// Messages leave the inbox 3 days after they arrived (the relay deletes the audio then too).
// Not while the inbox or player is open, so rows don't shift under a finger.
void App::expireInbox() {
  if (vm_.nowEpoch <= 0 || inbox_.empty()) return;
  Screen s = vm_.screen;
  if (s == Screen::Inbox || s == Screen::Player || s == Screen::Incoming) return;
  size_t before = inbox_.size();
  for (size_t i = inbox_.size(); i-- > 0;) {
    int64_t at = inbox_[i].rx > 0 ? inbox_[i].rx : inbox_[i].ts;
    if (at > 0 && vm_.nowEpoch - at >= kInboxKeepS) inbox_.erase(inbox_.begin() + static_cast<long>(i));
  }
  if (inbox_.size() != before) {
    vm_.inboxPage = 0;
    emit(EffectType::Persist);
  }
}

void App::clearInbox(uint32_t now) {
  now = mono(now);
  inbox_.clear();
  vm_.inboxPage = 0;
  Screen s = vm_.screen;
  if (s == Screen::Inbox || s == Screen::Player || s == Screen::Incoming) {
    emit(EffectType::StopPlay);
    go(Screen::Home, now);
  }
  emit(EffectType::Persist);
}

void App::previewGift(const std::string& title, int tier, uint32_t now) {
  now = mono(now);
  endDemo();
  Coupon c;
  c.id = kDemoId;
  c.title = title;
  c.tier = tier;
  coupons_.insert(coupons_.begin(), c);
  vm_.demo = true;
  vm_.giftMs = now;
  vm_.giftId = kDemoId;
  lastActivityMs_ = now;
  go(Screen::Gift, now);
  emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::LevelUp));
}

void App::endDemo() {
  for (size_t i = coupons_.size(); i-- > 0;)
    if (coupons_[i].id == kDemoId) coupons_.erase(coupons_.begin() + static_cast<long>(i));
  vm_.demo = false;
}

void App::showNextGift(uint32_t now) {
  if (reveal_.empty()) return;
  vm_.giftId = reveal_.front();
  reveal_.pop_front();
  go(Screen::Gift, now);
  emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::LevelUp));
}

// Papá took a coupon back from the phone app: it quietly leaves the wallet, any
// unopened gift box for it and any redeem request still being retried.
void App::removeCoupon(const std::string& id, uint32_t now) {
  bool had = false;
  for (size_t i = coupons_.size(); i-- > 0;)
    if (coupons_[i].id == id) { coupons_.erase(coupons_.begin() + static_cast<long>(i)); had = true; }
  for (size_t i = reveal_.size(); i-- > 0;)
    if (reveal_[i] == id) reveal_.erase(reveal_.begin() + static_cast<long>(i));
  for (size_t i = outbox_.size(); i-- > 0;)
    if (!outbox_[i].isAck && outbox_[i].id == id) outbox_.erase(outbox_.begin() + static_cast<long>(i));
  if ((vm_.screen == Screen::Gift && vm_.giftId == id) || (vm_.screen == Screen::CouponView && vm_.couponId == id)) {
    vm_.walletPage = 0;
    go(Screen::Wallet, now);
  }
  if (vm_.screen == Screen::Wallet && vm_.walletPage >= walletPages()) vm_.walletPage = walletPages() - 1;
  if (had) emit(EffectType::Persist);
}

void App::redeem(const std::string& id, uint32_t now) {
  if (cfg_.role == Role::Papa) return;  // only his device asks; Papá answers in the phone app
  Coupon* c = nullptr;
  for (auto& x : coupons_) if (x.id == id) c = &x;
  if (!c || c->state != CouponState::Wallet) return;
  if (vm_.demo && id == kDemoId) { toast("Es solo un ejemplo", now); return; }
  c->state = CouponState::Pending;
  c->note.clear();
  Frame f;
  f.type = FrameType::Redeem;
  f.id = id;
  OutItem o;
  o.id = id;
  o.frame = encodeFrame(f);
  outbox_.push_back(o);  // retried until the relay confirms with a "pending" coupon frame
  flushOutbox(now);
  toast("\xC2\xA1Pedido enviado a " + cfg_.peerName + "!", now);  // ¡Pedido enviado a Papá!
  emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Sent));
  emit(EffectType::Persist);
}

// ================================================================ live calls
// Half-duplex: the Core2's mic and speaker can't run at the same time, so a call
// works like a live walkie-talkie. The relay grants "the floor" to one side.

void App::sendCall(CallAction a, const std::string& id, const std::string& reason) {
  Frame f;
  f.type = FrameType::Call;
  f.id = id;
  f.action = a;
  f.from = cfg_.role;
  f.reason = reason;
  emit(EffectType::SendFrame, 0, encodeFrame(f));
}

void App::startCall(uint32_t now) {
  if (!vm_.connected) { toast("Sin conexi\xC3\xB3n", now); return; }
  vm_.callId = newId();
  vm_.floor = Floor::None;
  lastRingMs_ = 0;
  sendCall(CallAction::Ring, vm_.callId);
  go(Screen::Calling, now);
}

void App::releaseFloor(uint32_t now) {
  if (vm_.floor != Floor::Requested && vm_.floor != Floor::Mine) return;
  emit(EffectType::StopRec, static_cast<uint8_t>(RecPurpose::Call), std::string());
  sendCall(CallAction::Listen, vm_.callId);
  vm_.floor = Floor::None;
  vm_.floorMs = now;
}

void App::endCallLocal(const std::string& message, uint32_t now) {
  if (vm_.floor == Floor::Requested || vm_.floor == Floor::Mine)
    emit(EffectType::StopRec, static_cast<uint8_t>(RecPurpose::Call), std::string());
  emit(EffectType::StopPlay);
  vm_.floor = Floor::None;
  vm_.peerLevel = 0.f;
  go(Screen::Home, now);
  if (!message.empty()) toast(message, now);
}

void App::handleCall(const Frame& f, uint32_t now) {
  const std::string& peer = cfg_.peerName;
  bool mine = f.id == vm_.callId;
  Screen s = vm_.screen;
  switch (f.action) {
    case CallAction::Ring: {
      bool busy = s == Screen::Calling || s == Screen::Ringing || s == Screen::InCall || s == Screen::Recording ||
                  s == Screen::Updating || s == Screen::Boot || s == Screen::PowerOff ||
                  (s == Screen::Ask && vm_.askPhase != AskPhase::Idle);
      if (busy) { sendCall(CallAction::Decline, f.id, "busy"); return; }
      if (!cfg_.calls) { sendCall(CallAction::Decline, f.id, "off"); return; }  // calls are off on the devices
      if (vm_.quiet) { sendCall(CallAction::Decline, f.id, "sleep"); return; }
      vm_.callId = f.id;
      lastRingMs_ = 0;
      lastActivityMs_ = now;
      go(Screen::Ringing, now);
      return;
    }
    case CallAction::Accept:
      if (s == Screen::Calling && mine) {
        vm_.floor = Floor::None;
        vm_.callConnectedMs = now;
        go(Screen::InCall, now);
        emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Seen));
      }
      return;
    case CallAction::Decline:
      if (s == Screen::Calling && mine) {
        go(Screen::Home, now);
        toast(f.reason == "sleep" ? peer + " est\xC3\xA1 durmiendo"
              : f.reason == "busy" ? peer + " est\xC3\xA1 ocupado"
              : peer + " no puede contestar ahora", now);
      }
      return;
    case CallAction::Offline:
      if (s == Screen::Calling && mine) {
        go(Screen::Home, now);
        toast(peer + " no est\xC3\xA1 conectado", now);
      }
      return;
    case CallAction::Busy:
      if (s == Screen::Calling && mine) { go(Screen::Home, now); toast("Ya hay una llamada", now); }
      return;
    case CallAction::Taken:
      if (s == Screen::Ringing && mine) go(Screen::Home, now);
      return;
    case CallAction::End:
      if (!mine) return;
      if (s == Screen::Ringing) {
        go(Screen::Home, now);
        toast("Llamada perdida de " + peer, now);
      } else if (s == Screen::Calling || s == Screen::InCall) {
        endCallLocal(f.reason == "dropped" ? "Se cort\xC3\xB3 la llamada" : "Llamada terminada", now);
      }
      return;
    case CallAction::FloorOk:
      if (s == Screen::InCall && mine && vm_.floor == Floor::Requested) { vm_.floor = Floor::Mine; vm_.floorMs = now; }
      return;
    case CallAction::FloorBusy:
      if (s == Screen::InCall && mine && vm_.floor == Floor::Requested) {
        emit(EffectType::StopRec, static_cast<uint8_t>(RecPurpose::Call), std::string());
        vm_.floor = Floor::Theirs;
        toast(peer + " est\xC3\xA1 hablando", now);
      }
      return;
    case CallAction::Talk:
      if (s == Screen::InCall && mine) { vm_.floor = Floor::Theirs; vm_.floorMs = now; }
      return;
    case CallAction::Listen:
      if (s == Screen::InCall && mine && vm_.floor == Floor::Theirs) { vm_.floor = Floor::None; vm_.peerLevel = 0.f; vm_.floorMs = now; }
      return;
  }
}

// ================================================================ AI

bool App::onAskResult(const std::string& id, bool ok, const std::string& question,
                      const std::string& answer, uint32_t now) {
  now = mono(now);
  if (vm_.screen != Screen::Ask || id != vm_.askId) return false;
  bool late = vm_.askPhase == AskPhase::Error && vm_.askTimedOut;
  if (vm_.askPhase != AskPhase::Thinking && !late) return false;
  if (late) {  // the "no responde" turn makes way for the real answer
    vm_.askTimedOut = false;
    if (!vm_.askLog.empty()) vm_.askLog.pop_back();
  }
  vm_.question = question;
  vm_.answer = answer;
  vm_.askPhaseMs = now;
  if (ok) {
    vm_.askPhase = AskPhase::Speaking;  // main.cpp starts the spoken answer and reports progress
    vm_.playProgress = 0.f;
  } else {
    vm_.askPhase = AskPhase::Error;
    if (vm_.answer.empty()) vm_.answer = "Algo fall\xC3\xB3. Intenta otra vez.";
    emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Error));
  }
  ViewModel::AskTurn turn;
  turn.q = vm_.question;
  turn.a = vm_.answer;
  turn.failed = !ok;
  vm_.askLog.push_back(turn);
  if (vm_.askLog.size() > kAskTurnsKept) vm_.askLog.erase(vm_.askLog.begin());
  vm_.askScrollManual = false;
  return true;
}

void App::setAskLayout(int lines, int visible, int lastStart) {
  vm_.askLines = lines < 0 ? 0 : lines;
  vm_.askVisible = visible < 1 ? 1 : visible;
  vm_.askLastStart = lastStart < 0 ? 0 : lastStart;
  updateAskScroll();
}

// Unless the child scrolled by hand, keep the newest question at the top and,
// while a long answer is spoken, follow it down in step with the voice.
void App::updateAskScroll() {
  int maxTop = vm_.askLines > vm_.askVisible ? vm_.askLines - vm_.askVisible : 0;
  if (!vm_.askScrollManual) {
    int top = vm_.askLastStart;
    if (vm_.askPhase == AskPhase::Speaking && maxTop > top)
      top += static_cast<int>(vm_.playProgress * static_cast<float>(maxTop - top) + 0.5f);
    vm_.askTop = top;
  }
  if (vm_.askTop > maxTop) vm_.askTop = maxTop;
  if (vm_.askTop < 0) vm_.askTop = 0;
}

// ================================================================ Wi-Fi & updates

void App::enterWifiSetup(uint32_t now) {
  now = mono(now);
  if (vm_.screen == Screen::PowerOff) return;
  if (vm_.screen == Screen::Recording) cancelRecording(now);
  vm_.networks.clear();
  vm_.scanning = true;
  vm_.wifiPage = 0;
  emit(EffectType::ScanWifi);
  if (vm_.screen == Screen::Boot) afterBoot_ = Screen::WifiList;  // scan meanwhile, show it after the intro
  else go(Screen::WifiList, now);
}

void App::onWifiScan(const std::vector<WifiNet>& nets, uint32_t now) {
  now = mono(now);
  (void)now;
  vm_.scanning = false;
  vm_.networks = nets;
  std::sort(vm_.networks.begin(), vm_.networks.end(),
            [](const WifiNet& a, const WifiNet& b) { return a.rssi > b.rssi; });
  vm_.wifiPage = 0;
}

void App::onWifiJoin(bool ok, uint32_t now) {
  now = mono(now);
  if (vm_.screen != Screen::WifiJoin) return;
  vm_.join = ok ? JoinState::Ok : JoinState::Failed;
  vm_.screenSinceMs = now;
  if (ok) {
    emit(EffectType::SaveWifi, 0, vm_.wifiSsid, kb_.text());
    emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::LevelUp));
  } else {
    emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Error));
  }
}

void App::setUpdate(bool active, float progress, uint32_t now) {
  now = mono(now);
  vm_.updateProgress = progress;
  if (vm_.screen == Screen::PowerOff) return;
  if (active && vm_.screen != Screen::Updating) go(Screen::Updating, now);
  if (!active && vm_.screen == Screen::Updating) go(Screen::Home, now);
}

// ================================================================ clock

void App::tick(uint32_t now, int myMinute, int peerMinute, int64_t epoch) {
  now = mono(now);
  vm_.nowMs = now;
  if (epoch >= kEpochValid) vm_.nowEpoch = epoch;
  vm_.myMinute = myMinute;
  vm_.peerMinute = peerMinute;
  vm_.quiet = isQuietAt(myMinute);
  expireInbox();

  if (vm_.connected) {
    for (auto& o : outbox_) {
      if (o.sent && !o.isAck && now - o.lastTryMs >= cfg_.retryMs) {
        emit(EffectType::SendFrame, 0, o.frame);
        o.lastTryMs = now;
      }
    }
  }

  // Recording limits: send automatically when time is up.
  if (vm_.screen == Screen::Recording && now - vm_.recStartMs >= kMaxNoteMs) stopRecording(now);
  if (vm_.screen == Screen::Ask && vm_.askPhase == AskPhase::Recording && now - vm_.recStartMs >= kMaxAskMs)
    stopRecording(now);
  if (vm_.screen == Screen::Ask && vm_.askPhase == AskPhase::Thinking && now - vm_.askPhaseMs >= kAskTimeoutMs) {
    vm_.askPhase = AskPhase::Error;
    vm_.askPhaseMs = now;
    vm_.askTimedOut = true;
    vm_.question.clear();
    vm_.answer = vm_.aiName + " no responde. Intenta otra vez.";
    ViewModel::AskTurn turn;  // shown in the chat box, which was empty otherwise
    turn.a = vm_.answer;
    turn.failed = true;
    vm_.askLog.push_back(turn);
    if (vm_.askLog.size() > kAskTurnsKept) vm_.askLog.erase(vm_.askLog.begin());
    vm_.askScrollManual = false;
    emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Error));
  }

  if (vm_.screen == Screen::Incoming && now - vm_.screenSinceMs >= cfg_.incomingTimeoutMs) go(Screen::Home, now);

  // Calls: ringing sounds, timeouts, and a cap on one long push-to-talk.
  if (vm_.screen == Screen::Calling) {
    if (now - vm_.screenSinceMs >= kCallRingMs) {
      sendCall(CallAction::End, vm_.callId, "timeout");
      go(Screen::Home, now);
      toast(cfg_.peerName + " no contest\xC3\xB3. D\xC3\xA9jale un mensaje.", now);
    } else if (lastRingMs_ == 0 || now - lastRingMs_ >= 2500) {
      lastRingMs_ = now;
      emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Ringback));
    }
  } else if (vm_.screen == Screen::Ringing) {
    if (now - vm_.screenSinceMs >= kCallRingMs + 5000) {
      go(Screen::Home, now);
      toast("Llamada perdida de " + cfg_.peerName, now);
    } else if (lastRingMs_ == 0 || now - lastRingMs_ >= 2200) {
      lastRingMs_ = now;
      emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::Ring));
      emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Heartbeat));
    }
  } else if (vm_.screen == Screen::InCall) {
    if (vm_.floor == Floor::Mine && now - vm_.floorMs >= kCallMaxTalkMs) releaseFloor(now);
    if (now - vm_.callConnectedMs >= kCallMaxMs) {
      sendCall(CallAction::End, vm_.callId);
      endCallLocal("Llamada terminada", now);
    }
  }
  if (vm_.screen == Screen::WifiJoin && vm_.join == JoinState::Ok && now - vm_.screenSinceMs >= 1800)
    go(Screen::Home, now);

  // Opening and closing animations; holding the power button long enough turns it off.
  if (vm_.screen == Screen::Boot && now - vm_.screenSinceMs >= kBootAnimMs) go(afterBoot_, now);
  if (vm_.screen == Screen::Home && vm_.pressedRow == kPressPower && now - vm_.holdStartMs >= kPowerHoldMs)
    powerOff(now);
  if (vm_.screen == Screen::PowerOff && !powerOffSent_ && now - vm_.screenSinceMs >= kPowerOffAnimMs) {
    powerOffSent_ = true;
    emit(EffectType::PowerOff);
  }
  if (!vm_.toast.empty() && now - vm_.toastMs >= 2500) vm_.toast.clear();

  // Display sleep. Wakes when something takes over the screen (a message, a ring,
  // a gift) or marks activity; at bedtime nothing takes over, so it stays dark.
  if (vm_.asleep) {
    bool tookOver = vm_.screen != Screen::Home && vm_.screen != screenAtSleep_;
    if (tookOver || lastActivityMs_ != activityAtSleep_ || !sleepable()) wake(now);
  } else if (cfg_.sleepAfterMs && sleepable() && now - lastActivityMs_ >= cfg_.sleepAfterMs &&
             now - vm_.screenSinceMs >= cfg_.sleepAfterMs) {
    if (vm_.screen != Screen::WifiList && vm_.screen != Screen::WifiPass) go(Screen::Home, now);
    vm_.homePage = vm_.homePageFrom = kPageRecord;  // wakes on the record button
    vm_.homePageMs = 0;
    vm_.asleep = true;
    vm_.toast.clear();
    screenAtSleep_ = vm_.screen;
    activityAtSleep_ = lastActivityMs_;
  }

  uint8_t target = cfg_.brightNormal;
  if (vm_.quiet && vm_.screen == Screen::Home && now - lastActivityMs_ >= cfg_.dimAfterMs) target = cfg_.brightDim;
  if (target != brightness_) {
    brightness_ = target;
    emit(EffectType::Brightness, target);
  }
}

void App::boot(uint32_t now) {
  now = mono(now);
  afterBoot_ = Screen::Home;
  lastActivityMs_ = now;
  go(Screen::Boot, now);
  // Silent on purpose: the clock isn't known yet, and at bedtime the device must not chime.
  emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Heartbeat));
}

void App::powerOff(uint32_t now) {
  now = mono(now);
  if (vm_.screen == Screen::PowerOff) return;
  if (vm_.screen == Screen::Recording) cancelRecording(now);
  tracking_ = swiped_ = false;
  emit(EffectType::StopPlay);
  emit(EffectType::Persist);
  emit(EffectType::Vibrate, static_cast<uint8_t>(VibPattern::Strong));
  if (!vm_.quiet) emit(EffectType::Chime, static_cast<uint8_t>(ChimeKind::PowerOff));
  vm_.asleep = false;
  vm_.toast.clear();
  powerOffSent_ = false;
  go(Screen::PowerOff, now);
}

void App::setBattery(int level, bool charging) {
  vm_.battery = level;
  vm_.charging = charging;
}

// ================================================================ persistence

std::string App::serializeInbox() const {
  JsonWriter w;
  std::string out;
  for (const auto& c : coupons_) {
    if (vm_.demo && c.id == kDemoId) continue;
    static const char* states[5] = {"new", "wallet", "pending", "used", "removed"};
    w.boolean("cp", true).str("id", c.id).str("title", c.title).boolean("ab", c.tagAbuela).num("tier", c.tier);
    w.str("state", states[static_cast<int>(c.state)]).str("note", c.note);
    out += w.done();
    out.push_back('\n');
  }
  for (const auto& m : inbox_) {
    w.str("id", m.id).str("from", roleName(m.from)).str("kind", kindName(m.kind)).num("lvl", m.lvl);
    w.str("txt", m.txt).str("blob", m.blob).num("ms", m.ms).boolean("tts", m.tts);
    w.num("ts", m.ts).num("rx", m.rx).boolean("seen", m.seen);
    out += w.done();
    out.push_back('\n');
  }
  return out;
}

bool App::loadInbox(const std::string& data) {
  std::vector<InboxItem> items;
  std::vector<Coupon> coupons;
  size_t pos = 0;
  while (pos < data.size()) {
    size_t nl = data.find('\n', pos);
    std::string line = data.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    pos = nl == std::string::npos ? data.size() : nl + 1;
    if (line.empty()) continue;
    FlatJson j;
    if (!j.parse(line)) return false;
    int64_t v = 0;
    bool isCoupon = false;
    if (j.getBool("cp", isCoupon) && isCoupon) {
      Coupon c;
      std::string st;
      if (!j.getString("id", c.id) || !j.getString("title", c.title)) continue;
      j.getBool("ab", c.tagAbuela);
      if (j.getInt("tier", v)) c.tier = static_cast<int>(v);
      j.getString("note", c.note);
      j.getString("state", st);
      c.state = st == "used" ? CouponState::Used : (st == "pending" ? CouponState::Pending : CouponState::Wallet);
      coupons.push_back(c);
      continue;
    }
    InboxItem m;
    std::string from, kind;
    if (!j.getString("id", m.id) || !isValidId(m.id)) return false;
    if (!j.getString("from", from) || !j.getString("kind", kind)) return false;
    m.from = parseRole(from);
    if (kind == "heart") m.kind = Kind::Heart;
    else if (kind == "text") m.kind = Kind::Text;
    else if (kind == "voice") m.kind = Kind::Voice;
    else continue;  // kinds from older firmware are skipped
    if (j.getInt("lvl", v)) m.lvl = static_cast<int>(v);
    if (j.getInt("ms", v)) m.ms = static_cast<int>(v);
    j.getString("txt", m.txt);
    j.getString("blob", m.blob);
    j.getBool("tts", m.tts);
    j.getInt("ts", m.ts);
    j.getInt("rx", m.rx);
    j.getBool("seen", m.seen);
    items.push_back(m);
    if (items.size() >= cfg_.inboxCap) break;
  }
  inbox_ = items;
  coupons_ = coupons;
  return true;
}

}  // namespace latido
