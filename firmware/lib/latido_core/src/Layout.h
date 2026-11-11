// Screen geometry for the M5Stack Core2 (320x240). Shared by touch hit-testing
// in App and drawing in Renderer; the simulator mirrors these numbers.
// The UI is drawn at half resolution (160x120) and scaled 2x for the pixel look,
// so most values here are even.
#pragma once

namespace latido {
namespace layout {

static const int kW = 320;
static const int kH = 240;
static const int kStatusH = 22;
static const int kHintY = 228;

// Big round button in the middle (record / ask)
static const int kBtnX = 160;
static const int kBtnY = 100;
static const int kBtnHitR = 58;

// Lists (inbox, Wi-Fi networks)
static const int kListTop = 26;
static const int kInboxRowH = 46;
static const int kInboxRows = 4;
static const int kWifiRowH = 36;
static const int kWifiRows = 5;

// Home screen sound controls, side by side to the right of the big button.
// Round mute button, half the mic's size (tap: all sound off / on).
static const int kMuteBtnX = 246, kMuteBtnY = 100, kMuteBtnR = 24, kMuteBtnHitR = 28;
// Vertical volume slider at the right edge (top = loudest). Drag anywhere in the hit box.
static const int kVolX = 298, kVolY0 = 52, kVolY1 = 148;
static const int kVolHitX0 = 278, kVolHitX1 = 320, kVolHitY0 = 36, kVolHitY1 = 162;
static const int kVolumeSteps = 10;
static const int kVolumeDefault = 7;

// Chispa conversation view: text area between the status bar and the hint row
static const int kAskTextTop = 30;
static const int kAskTextBottom = 214;

// Recording limits (ms)
static const unsigned kMinRecMs = 700;
static const unsigned kMaxNoteMs = 30000;
static const unsigned kMaxAskMs = 12000;
static const unsigned kAskTimeoutMs = 40000;

// Rocket strip on the home screen (tap: open a waiting gift, or the wallet)
static const int kStripY0 = 186;
static const int kStripY1 = 218;
// "USAR" button on a coupon
static const int kUseX0 = 60, kUseX1 = 260, kUseY0 = 186, kUseY1 = 216;
// How long the gift box takes to open before the coupon shows
static const unsigned kGiftRevealMs = 1800;

// Live calls
static const unsigned kCallRingMs = 30000;      // give up ringing after 30 s
static const unsigned kCallMaxTalkMs = 60000;   // longest single push-to-talk
static const unsigned kCallMaxMs = 45 * 60000;  // longest call

}  // namespace layout
}  // namespace latido
