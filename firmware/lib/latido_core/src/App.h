// App: the whole device behavior as a pure state machine.
//
// Inputs:  touch, the three Core2 touch buttons, network frames, results of
//          audio/HTTP/Wi-Fi work done by main.cpp, and a clock tick.
// Outputs: Effects (send a frame, start/stop the mic, play audio, join Wi-Fi...)
//          plus a ViewModel the Renderer draws.
//
// No hardware calls live here, which is what makes it testable on a desktop
// and mirrorable in the browser simulator.
#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "Keyboard.h"
#include "Layout.h"
#include "Protocol.h"

namespace latido {

enum class Screen : uint8_t { Home, Recording, Incoming, Inbox, Player, Ask, WifiList, WifiPass, WifiJoin, Updating, Gift, Wallet, CouponView, Calling, Ringing, InCall, Usage, Boot, PowerOff };
enum class Btn : uint8_t { A, B, C };
enum class Touch : uint8_t { Down, Up, Move };  // Move: finger dragged while down
enum class RecPurpose : uint8_t { Note, Ask, Call };
enum class Floor : uint8_t { None, Requested, Mine, Theirs };
enum class AskPhase : uint8_t { Idle, Recording, Thinking, Speaking, Answer, Error };
enum class JoinState : uint8_t { Joining, Ok, Failed };

// Progress of the last thing this device sent.
enum class SendState : uint8_t { None, Queued, Uploading, Sent, Relayed, Delivered, Seen };

enum class EffectType : uint8_t {
  SendFrame,   // frame: JSON for the relay socket
  Vibrate,     // arg: VibPattern
  Chime,       // arg: ChimeKind
  Persist,     // save inbox + coupons
  Brightness,  // arg: 0..255
  StartRec,    // arg: RecPurpose
  StopRec,     // arg: RecPurpose, a: message id ("" = discard the recording / stop streaming),
               //   b: for questions, the conversation id (follow-ups share it)
  Fetch,       // a: blob id to download ahead of time
  Play,        // a: blob id
  StopPlay,
  ScanWifi,
  JoinWifi,    // a: ssid, b: password
  SaveWifi,    // a: ssid, b: password
  SetVolume,   // arg: 0..kVolumeSteps, 0 = silent (main.cpp applies and remembers it)
  FetchUsage,  // Papá's device: ask the relay for the Workers AI usage (answer: onUsage)
  PowerOff,    // the closing animation has played: save everything and switch the power off
#ifdef LATIDO_LAUNCHER
  Launcher,    // launcher builds: save everything and hand the device back to the M5 Launcher
#endif
};
enum class VibPattern : uint8_t { Heartbeat, Tap, Strong };
enum class ChimeKind : uint8_t { Incoming, Sent, Seen, LevelUp, Error, RecStart, Ring, Ringback, PowerOff };

struct Effect {
  EffectType type = EffectType::SendFrame;
  uint8_t arg = 0;
  std::string frame;
  std::string a, b;
};

struct AppConfig {
  Role role = Role::Hijo;
  std::string peerName = "Pap\xC3\xA1";  // "Papá"
  int quietStartMin = 20 * 60 + 30;
  int quietEndMin = 6 * 60 + 30;
  uint32_t incomingTimeoutMs = 60000;
  uint32_t retryMs = 10000;
  uint32_t dimAfterMs = 30000;
  uint32_t sleepAfterMs = 90000;  // display off after this long without interaction (0 = never)
  size_t inboxCap = 16;
  // Live walkie-talkie calls. Off on the devices (voice notes cover it): B opens the
  // prizes and incoming rings are declined. The call code stays, tested with this on.
  bool calls = false;
  size_t outboxCap = 10;
  uint8_t brightNormal = 160;
  uint8_t brightDim = 24;
  std::string fw = "0.4.0";
};

struct InboxItem {
  std::string id;
  Role from = Role::Unknown;
  Kind kind = Kind::Voice;
  int lvl = 1;
  std::string txt;
  std::string blob;
  int ms = 0;
  bool tts = false;
  int64_t ts = 0;
  int64_t rx = 0;  // when this device received it (epoch s); it is removed kInboxKeepS later
  bool seen = false;
};

// Workers AI usage as the relay estimates it (Papá's device, C button).
struct UsageInfo {
  bool loaded = false, failed = false;
  int today = 0, free = 10000, reserve = 0;  // neurons, this UTC day
  int monthOver = 0;                         // neurons beyond the free allowance this month
  int monthCents = 500;                      // estimated bill, cents
  int questions = 0, dailyLimit = 0;         // Chispa questions today (his day)
  int64_t resetsAt = 0;                      // epoch s of the next reset
};

struct SendFx {
  uint32_t startMs = 0;
  std::string id;
  Kind kind = Kind::Voice;
  int ms = 0;
  SendState state = SendState::None;
};

struct Coupon {
  std::string id;
  std::string title;
  bool tagAbuela = false;
  int tier = 0;  // 0 common, 1 special, 2 rare
  CouponState state = CouponState::Wallet;
  std::string note;
};

struct BondView {
  bool enabled = true;
  bool known = false;  // received at least one snapshot
  int fuel = 0;
  int pos = 0;  // 0..1000 of the current trip
  int trips = 0;
  int gifts = 0;
  bool waiting = false;
  BondMode mode = BondMode::Normal;
};

struct WifiNet {
  std::string ssid;
  int rssi = -100;
  bool secure = true;
};

struct ViewModel {
  Screen screen = Screen::Home;
  Screen returnTo = Screen::Home;  // where the player goes back to
  uint32_t screenSinceMs = 0;
  uint32_t nowMs = 0;
  int64_t nowEpoch = 0;
  bool connected = false;
  bool peerOnline = false;
  int64_t peerSeen = 0;
  bool quiet = false;
  int myMinute = -1;
  int peerMinute = -1;
  int battery = -1;
  bool charging = false;

  // recording
  RecPurpose recPurpose = RecPurpose::Note;
  uint32_t recStartMs = 0;
  std::vector<float> levels;  // recent mic levels 0..1, newest last

  SendFx lastSend;
  uint32_t incomingSeq = 0;

  // inbox / player
  int inboxPage = 0;
  int pressedRow = -1;
  std::string playBlob;
  bool playLoading = false;
  float playProgress = 0.f;

  // AI
  bool aiEnabled = false;
  std::string aiName = "Chispa";
  AskPhase askPhase = AskPhase::Idle;
  uint32_t askPhaseMs = 0;
  std::string askId;
  bool askTimedOut = false;  // the device gave up on askId; its answer is still welcome if it comes
  std::string question;
  std::string answer;
  // The conversation since the Ask screen opened; follow-up questions share askSession.
  struct AskTurn { std::string q, a; bool failed = false; };
  std::vector<AskTurn> askLog;
  std::string askSession;
  // Scrolling the conversation, in wrapped lines (the renderer reports the layout).
  int askTop = 0;             // first visible line
  bool askScrollManual = false;
  int askLines = 0, askVisible = 0, askLastStart = 0;

  // Wi-Fi
  std::vector<WifiNet> networks;
  bool scanning = false;
  int wifiPage = 0;
  std::string wifiSsid;
  JoinState join = JoinState::Joining;

  // updates
  float updateProgress = 0.f;

  // rocket & coupons
  BondView bond;
  uint32_t giftMs = 0;      // last time a gift unlocked (renderer bursts)
  std::string giftId;       // coupon being revealed
  std::string couponId;     // coupon open in CouponView
  int walletPage = 0;

  // live call
  std::string callId;
  Floor floor = Floor::None;
  uint32_t callConnectedMs = 0;
  uint32_t floorMs = 0;
  float peerLevel = 0.f;

  std::string toast;
  uint32_t toastMs = 0;

  // Display sleep: main.cpp turns the panel off and stops drawing while true.
  // The network stays up, so messages still arrive and can wake the screen.
  bool asleep = false;

  // Speaker volume, 0..kVolumeSteps (0 = silent; vibration stays). Set on the volume page.
  int volume = layout::kVolumeDefault;
  // Home pages (layout::kPage*), a carousel that wraps around. The renderer slides from
  // homePageFrom to homePage for kPageSlideMs after homePageMs; homePageDir says which
  // way (+1: the new page comes in from the right), since page numbers can't tell
  // across the wrap.
  int homePage = layout::kPageRecord;
  int homePageFrom = layout::kPageRecord;
  int homePageDir = 1;
  uint32_t homePageMs = 0;
  uint32_t holdStartMs = 0;  // when the finger landed on the power button (pressedRow == kPressPower)
  std::string wifiCurrent;  // network the device is on now ("" = none)
  UsageInfo usage;
  bool demo = false;        // showing a sample prize (serial "demo"); nothing is kept
};

class App {
 public:
  App(const AppConfig& cfg, uint32_t seed);

  // ---- inputs from the user
  void onButton(Btn b, uint32_t now);
  void onTouch(Touch phase, int x, int y, uint32_t now);
  // ---- inputs from the network
  void onConnection(bool up, uint32_t now);
  void onFrame(const std::string& json, uint32_t now);
  // ---- inputs from main.cpp's workers
  void onMicLevel(float level);
  void onPeerLevel(float level) { vm_.peerLevel = level; }
  void onUploadDone(const std::string& id, bool ok, uint32_t now);
  void onPlayProgress(float p);
  // The renderer's layout of the Ask conversation: total wrapped lines, lines that
  // fit on screen, and the line where the newest question starts.
  void setAskLayout(int lines, int visible, int lastStart);
  // Restores the saved volume at boot (no effect emitted).
  void setVolume(int v) { vm_.volume = v < 0 ? 0 : (v > layout::kVolumeSteps ? layout::kVolumeSteps : v); }
  void onPlayDone(bool ok, uint32_t now);
  // Returns whether the answer was taken: only then may main.cpp play its audio. An answer
  // to a question he is no longer waiting for (asked again, left the screen) is dropped.
  bool onAskResult(const std::string& id, bool ok, const std::string& question,
                   const std::string& answer, uint32_t now);
  void onWifiScan(const std::vector<WifiNet>& nets, uint32_t now);
  void onWifiJoin(bool ok, uint32_t now);
  void setUpdate(bool active, float progress, uint32_t now);
  void enterWifiSetup(uint32_t now);
  void setWifiCurrent(const std::string& ssid) { vm_.wifiCurrent = ssid; }
  void onUsage(const UsageInfo& u) { vm_.usage = u; vm_.usage.loaded = !u.failed; }
  // Shows what a prize looks like: the gift box, then the coupon, with a sample
  // from the pool. Nothing is saved or sent; it disappears when the screen is left.
  void previewGift(const std::string& title, int tier, uint32_t now);
  // ---- clock
  void tick(uint32_t now, int myMinute, int peerMinute, int64_t epoch = 0);
  void setBattery(int level, bool charging);

  bool popEffect(Effect& out);

  const ViewModel& view() const { return vm_; }
  const AppConfig& config() const { return cfg_; }
  const std::vector<InboxItem>& inbox() const { return inbox_; }  // newest first
  const Keyboard& keyboard() const { return kb_; }
  int unread() const;
  // Wallet in display order: usable and pending first (newest first), then used ones.
  std::vector<const Coupon*> wallet() const;
  const Coupon* coupon(const std::string& id) const;
  size_t giftsToReveal() const { return reveal_.size(); }
  int walletPages() const;
  static bool inStrip(int x, int y);
  static bool inUseButton(int x, int y);
  size_t outboxSize() const { return outbox_.size(); }
  int inboxPages() const;
  int wifiPages() const;

  std::string serializeInbox() const;
  void clearInbox(uint32_t now);  // serial "wipe": empty inbox before handing a device over
  bool loadInbox(const std::string& data);

  int inboxRowAt(int x, int y) const;  // absolute inbox index or -1
  int walletRowAt(int x, int y) const; // index into wallet() or -1
  int wifiRowAt(int x, int y) const;   // absolute network index or -1
  static bool inButton(int x, int y);
  static bool inHomeButton(int x, int y);  // record / power button on the home pages
  // Volume page slider: whether (x, y) grabs it, and the level at x (clamped, 0..kVolumeSteps).
  static bool inVolumeSlider(int x, int y);
  static int volumeAt(int x);
  bool isQuietAt(int minute) const;
  // Offline for a while: the record page says so and the line is tappable (Wi-Fi setup).
  bool offlineHint() const { return !vm_.connected && vm_.nowMs > layout::kOfflineHintMs; }

  // ---- power
  // Plays the opening animation, then shows home (or Wi-Fi setup, if asked for meanwhile).
  void boot(uint32_t now);
  // Plays the closing animation; when it ends, emits EffectType::PowerOff once.
  void powerOff(uint32_t now);

 private:
  // Timestamps reach the App from several places (the main loop, socket and
  // worker callbacks) and can arrive slightly out of order. Every entry point
  // clamps through here so elapsed-time checks never see time run backwards.
  uint32_t mono(uint32_t now);
  void updateAskScroll();
  void homeTouch(Touch phase, int x, int y, uint32_t now);
  void turnPage(int dir, uint32_t now);
  void setVolumeLevel(int level, bool tick);
  static const size_t kAskTurnsKept = 6;
  uint32_t clockMs_ = 0;
  bool clockSet_ = false;
  void go(Screen s, uint32_t now);
  void emit(EffectType t, uint8_t arg = 0, const std::string& a = std::string(),
            const std::string& b = std::string());
  void toast(const std::string& s, uint32_t now);
  void handleBond(const Frame& f, uint32_t now);
  void handleCoupon(const Frame& f, uint32_t now);
  void showNextGift(uint32_t now);
  void redeem(const std::string& id, uint32_t now);
  void startRecording(RecPurpose p, uint32_t now);
  void stopRecording(uint32_t now);
  void cancelRecording(uint32_t now);
  void startCall(uint32_t now);
  void sendCall(CallAction a, const std::string& id, const std::string& reason = std::string());
  void handleCall(const Frame& f, uint32_t now);
  void endCallLocal(const std::string& message, uint32_t now);
  void releaseFloor(uint32_t now);
  void queueAck(const std::string& id, Role to, AckState st);
  void flushOutbox(uint32_t now);
  void handleMsg(const Frame& f, uint32_t now);
  void handleAck(const Frame& f, uint32_t now);
  void markSeen(int index, uint32_t now);
  void heardElsewhere(const std::string& id, uint32_t now);
  void expireInbox();
  void endDemo();
  void openItem(int index, uint32_t now);
  void leavePlayer(uint32_t now);
  void upgradeSend(SendState s, uint32_t now);
  std::string newId();
  bool interruptible() const;
  bool sleepable() const;
  void wake(uint32_t now);

  struct OutItem {
    std::string id;
    std::string frame;
    bool isAck = false;
    bool sent = false;
    uint32_t lastTryMs = 0;
  };

  AppConfig cfg_;
  uint32_t rng_;
  ViewModel vm_;
  Keyboard kb_;
  std::vector<InboxItem> inbox_;
  std::vector<Coupon> coupons_;    // newest first
  std::deque<std::string> reveal_; // unlocked coupons not shown yet
  void removeCoupon(const std::string& id, uint32_t now);
  std::vector<OutItem> outbox_;
  std::deque<Effect> fx_;
  uint32_t lastActivityMs_ = 0;
  uint8_t brightness_ = 0;
  uint32_t activityAtSleep_ = 0;  // lastActivityMs_ when the display went to sleep
  Screen screenAtSleep_ = Screen::Home;
  bool swallowTouchUp_ = false;   // the touch that woke the display is not an action
  // Swipe tracking: a touch that started on the home screen (and the recording it may
  // have started) can turn the page instead, once it travels kSwipeMinPx sideways.
  bool tracking_ = false, swiped_ = false;
  int touchX0_ = 0, touchY0_ = 0;
  Screen afterBoot_ = Screen::Home;
  bool powerOffSent_ = false;
  uint32_t idCounter_ = 0;
  uint32_t lastRingMs_ = 0;
};

}  // namespace latido
