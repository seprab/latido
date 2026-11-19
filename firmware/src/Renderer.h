// Renderer: draws the App's ViewModel in pixel-art style.
// Scenes are drawn into a 160x120 sprite with the shared palette/sprites/font
// (PixelArt.h), scaled 2x into a 320x240 sprite, then text that needs real
// letters (Wi-Fi names, AI answers) is drawn at full resolution on top.
// simulator/src/sim.js (PixelRenderer) mirrors this file.
#pragma once

#include <M5Unified.h>

#include <functional>
#include <string>

#include "Anim.h"
#include "App.h"
#include "PixelArt.h"

namespace latido {

class Renderer {
 public:
  explicit Renderer(M5GFX& display) : canvas_(&display), lo_(&canvas_) {}
  bool begin();
  void draw(const App& app);

 public:
  // Layout of the Chispa conversation from the last frame (see askChat).
  int askLines() const { return askLines_; }
  int askVisible() const { return askVisible_; }
  int askLastStart() const { return askLastStart_; }
  // The last frame (320x240, 16-bit), for the serial "shot" test command.
  const uint8_t* frame() { return static_cast<const uint8_t*>(canvas_.getBuffer()); }

 private:
  bool askConversation(const ViewModel& v);
  void askChat(const App& app);
  int askLines_ = 0, askVisible_ = 1, askLastStart_ = 0;
  // lowres primitives
  void rect(int x, int y, int w, int h, char k);
  void circle(int cx, int cy, int r, char k);
  void ring(int cx, int cy, int r, char k);
  void line(int x0, int y0, int x1, int y1, char k);
  void sprite(const art::Sprite& s, int x, int y, int scale = 1, bool flip = false);
  int textW(const std::string& s, int scale = 1);
  void text(const std::string& s, int x, int y, char k, int scale = 1, int align = 0);  // align: 0 left, 1 center, 2 right
  // full-res text
  void hiText(const std::string& s, int x, int y, const lgfx::IFont* font, char k, int align = 0);

  // scenes (return true if they need an overlay pass)
  void background(const App& app);
  void hud(const App& app);
  void hints(const char* a, const char* b, const char* c);
  void badge(int x, int n);
  void toast(const App& app);
  void particles();
  void home(const App& app);
  void homePage(const App& app, int page);
  int pageOffset(const ViewModel& v, int page) const;  // lowres x offset of a home page, or kOffscreen
  void peekIcon(int page, int cx, int cy, bool pressed);
  void recordPage(const App& app);
  void volumePage(const App& app);
  void wifiPage(const App& app);
  void powerPage(const App& app);
  void bootScene(const App& app);
  void powerOffScene(const App& app);
  void powerOffCollapse(const App& app);
  void usageScreen(const App& app);
  void usagePanel(const App& app);
  void recording(const App& app);
  void incoming(const App& app);
  void player(const App& app);
  void inbox(const App& app);
  void ask(const App& app);
  void setupTitle(const char* s);
  void wifiList(const App& app);
  void wifiPass(const App& app);
  void wifiJoin(const App& app);
  void updating(const App& app);
  void strip(const App& app);
  void gift(const App& app);
  void walletScreen(const App& app);
  void couponView(const App& app);
  void couponCard(const Coupon& c, int y);
  void calling(const App& app);
  void ringing(const App& app);
  void inCall(const App& app);
  void overlay(const App& app);

  uint16_t col(char k) const;

  M5Canvas canvas_;
  M5Canvas lo_;
  uint16_t pal_[16] = {};
  anim::ParticlePool<48> particles_;
  anim::Rng rng_{0xC0FFEEu};
  struct Star { uint8_t x, y, p; };
  Star stars_[26];
  uint32_t last_ = 0, seenIncoming_ = 0, seenSend_ = 0, seenGift_ = 0, seenScene_ = 0;
  int ox_ = 0;  // x offset added to every lowres primitive (home pages sliding)
  static const int kOffscreen = 1 << 16;
  std::string burstGift_;
  bool ready_ = false;
};

}  // namespace latido
