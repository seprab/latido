// Screen geometry for the M5Stack Core2 (320x240). Shared by touch hit-testing
// in App and drawing in Renderer; the simulator mirrors these numbers.
// The UI is drawn at half resolution (160x120) and scaled 2x for the pixel look,
// so most values here are even.
#pragma once

#include <cstdint>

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
// The home pages' button (record / power) sits a little higher and smaller, so the line
// of text under it (lowres y kPageTextY) clears the ground band and the page dots.
static const int kHomeBtnY = 88;
static const int kHomeBtnHitR = 50;
static const int kPageTextY = 72;

// Lists (inbox, Wi-Fi networks)
static const int kListTop = 26;
static const int kInboxRowH = 46;
static const int kInboxRows = 4;
static const int kWifiRowH = 36;
static const int kWifiRows = 5;

// The home screen is a carousel of four pages; swipe left/right between them and it
// wraps around (left of the first page is the last). The status bar, rocket strip and
// button labels stay put; only the middle slides.
static const int kHomePages = 4;
static const int kPageRecord = 0, kPageVolume = 1, kPageWifi = 2, kPagePower = 3;
static const int kSwipeMinPx = 50;          // horizontal travel that turns a page
static const unsigned kPageSlideMs = 260;   // slide animation
// Each page shows small icons of its neighbours at the left and right edges; a tap on
// one turns the carousel that way. Icon centres kPeekCx in from either edge; hit area:
// x < kPeekW or x >= kW - kPeekW, kPeekY0..kPeekY1 (reaches the edge for easy thumbs).
static const int kPeekCx = 28, kPeekW = 56, kPeekY0 = 40, kPeekY1 = 140;

// Volume page: a small speaker over one slim slider. Tap the track or drag the knob;
// left end = 0 = silent (chimes, voice notes and Chispa alike). The hit band is taller
// and a bit wider than the track so small fingers find it.
static const int kVolTrackX0 = 80, kVolTrackX1 = 240, kVolTrackY = 120;
static const int kVolHitPadX = 20, kVolHitPadY = 24;
static const int kVolumeSteps = 10;
static const int kVolumeDefault = 7;

// Wi-Fi page: a tap anywhere between the status bar and the rocket strip opens setup.
static const int kPageTapY0 = 26;
// Power page: hold the big button this long to turn the device off.
static const unsigned kPowerHoldMs = 1500;
#ifdef LATIDO_LAUNCHER
static const unsigned kLauncherTapMs = 600;  // launcher builds: a tap this short on the power button opens the Launcher
#endif

// Status bar, right side (signal + battery): tap on the home screen to change Wi-Fi.
static const int kWifiTapX0 = 236, kWifiTapY1 = 30;
// Offline for a while: the line under the big button says so; tapping it opens Wi-Fi setup.
static const unsigned kOfflineHintMs = 20000;
static const int kOfflineTapY0 = 138;

// pressedRow markers for home-screen controls held by the finger (the renderer
// highlights them). Rows of lists use 0.., -1 is "nothing".
static const int kPressStrip = -2, kPressUse = -3, kPressStatusWifi = -6, kPressPower = -7,
                 kPressVolSlider = -8, kPressWifiPage = -11,
                 kPressOffline = -12, kPressPeekPrev = -13, kPressPeekNext = -14;

// Opening and closing animations
static const unsigned kBootAnimMs = 2600;
static const unsigned kPowerOffAnimMs = 2000;

// Received messages are removed from the inbox this long after they arrived.
static const int64_t kInboxKeepS = 72 * 3600;  // 3 days, like the relay
// Before NTP syncs, the clock reads around the year 2000; anything earlier than this is ignored.
static const int64_t kEpochValid = 1700000000;  // Nov 2023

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
