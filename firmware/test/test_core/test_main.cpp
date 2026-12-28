// Desktop unit tests for the Latido core. Run with:  pio test -e native
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <ctime>
#include <cstdlib>

#include "Adpcm.h"
#include "Anim.h"
#include "App.h"
#include "FlatJson.h"
#include "Keyboard.h"
#include "Layout.h"
#include "Protocol.h"
#include "TextFold.h"
#include "TimeZone.h"
#include "VoiceFx.h"
#include "adpcm_golden.h"
#include "fixtures.h"

using namespace latido;
using namespace latido::layout;

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------- helpers

static std::vector<Effect> drain(App& app) {
  std::vector<Effect> out;
  Effect e;
  while (app.popEffect(e)) out.push_back(e);
  return out;
}

static std::vector<Frame> sentFrames(const std::vector<Effect>& fx) {
  std::vector<Frame> out;
  for (const auto& e : fx) {
    if (e.type != EffectType::SendFrame) continue;
    Frame f;
    TEST_ASSERT_TRUE_MESSAGE(decodeFrame(e.frame, f), e.frame.c_str());
    out.push_back(f);
  }
  return out;
}

static const Effect* findFx(const std::vector<Effect>& fx, EffectType t) {
  for (const auto& e : fx) if (e.type == t) return &e;
  return nullptr;
}
static bool has(const std::vector<Effect>& fx, EffectType t, int arg = -1) {
  for (const auto& e : fx) if (e.type == t && (arg < 0 || e.arg == arg)) return true;
  return false;
}

static App makeApp(uint32_t seed, bool connected = true, bool calls = true) {
  AppConfig c;
  c.role = Role::Hijo;
  c.calls = calls;
  App app(c, seed);
  if (connected) app.onConnection(true, 0);
  app.onFrame("{\"v\":1,\"t\":\"cfg\",\"ai\":true,\"ai_name\":\"Chispa\"}", 0);
  drain(app);
  return app;
}

static std::string incomingVoice(const char* id, int ms = 3000, int64_t ts = 1761400000) {
  Frame f;
  f.type = FrameType::Msg;
  f.id = id;
  f.from = Role::Papa;
  f.to = Role::Hijo;
  f.kind = Kind::Voice;
  f.blob = id;
  f.ms = ms;
  f.ts = ts;
  return encodeFrame(f);
}

static std::string incomingHeart(const char* id) {
  Frame f;
  f.type = FrameType::Msg;
  f.id = id;
  f.from = Role::Papa;
  f.to = Role::Hijo;
  f.kind = Kind::Heart;
  f.lvl = 1;
  return encodeFrame(f);
}

static void holdButton(App& app, uint32_t at, uint32_t ms) {
  app.onTouch(Touch::Down, kBtnX, kBtnY, at);
  app.onTouch(Touch::Up, kBtnX, kBtnY, at + ms);
}

static int charCount(const std::string& s) { return static_cast<int>(utf8Length(s)); }

// ------------------------------------------------------------- FlatJson

void test_json_parses_basic_types() {
  FlatJson j;
  TEST_ASSERT_TRUE(j.parse("{\"a\":\"x\",\"b\":-42,\"c\":true,\"d\":null}"));
  std::string s;
  int64_t n;
  bool b = false;
  TEST_ASSERT_TRUE(j.getString("a", s));
  TEST_ASSERT_TRUE(j.getInt("b", n));
  TEST_ASSERT_EQUAL_INT(-42, static_cast<int>(n));
  TEST_ASSERT_TRUE(j.getBool("c", b) && b);
  TEST_ASSERT_FALSE(j.getString("b", s));
}

void test_json_decodes_escapes_and_surrogates() {
  FlatJson j;
  TEST_ASSERT_TRUE(j.parse("{\"t\":\"a\\\"b\\\\c\\n\\u00f1\\ud83d\\ude80\"}"));
  std::string s;
  j.getString("t", s);
  TEST_ASSERT_EQUAL_STRING("a\"b\\c\n\xC3\xB1\xF0\x9F\x9A\x80", s.c_str());
}

void test_json_rejects_bad_input() {
  FlatJson j;
  const char* bad[] = {"", "{", "{\"a\":1,}", "{\"a\":1}x", "{\"a\":{}}", "{\"a\":[1]}", "{\"a\":1.5}",
                       "{\"a\":\"\\ud83d\"}", "{\"a\":\"\\q\"}", "{\"a\":1,\"a\":2}", "{\"a\":tru}"};
  for (const char* in : bad) TEST_ASSERT_FALSE_MESSAGE(j.parse(in), in);
}

// ------------------------------------------------------------- Protocol

void test_protocol_valid_fixtures_decode() {
  for (unsigned i = 0; i < kFixtures_valid_count; ++i) {
    Frame f;
    std::string err;
    bool ok = decodeFrame(kFixtures_valid[i].frame, f, &err);
    std::string msg = std::string(kFixtures_valid[i].name) + ": " + err;
    TEST_ASSERT_TRUE_MESSAGE(ok, msg.c_str());
  }
}

void test_protocol_invalid_fixtures_rejected() {
  for (unsigned i = 0; i < kFixtures_invalid_count; ++i) {
    Frame f;
    TEST_ASSERT_FALSE_MESSAGE(decodeFrame(kFixtures_invalid[i].frame, f), kFixtures_invalid[i].name);
  }
}

void test_protocol_roundtrip_every_type() {
  Frame v;
  v.type = FrameType::Msg;
  v.id = "abc";
  v.from = Role::Papa;
  v.to = Role::Hijo;
  v.kind = Kind::Voice;
  v.blob = "abc";
  v.ms = 5000;
  v.tts = true;
  Frame g;
  TEST_ASSERT_TRUE(decodeFrame(encodeFrame(v), g));
  TEST_ASSERT_TRUE(g.kind == Kind::Voice && g.ms == 5000 && g.tts && g.blob == "abc");

  Frame w;
  w.type = FrameType::Wifi;
  w.ssid = "Casa";
  w.pass = "p\"w";
  TEST_ASSERT_TRUE(decodeFrame(encodeFrame(w), g));
  TEST_ASSERT_EQUAL_STRING("p\"w", g.pass.c_str());

  Frame c;
  c.type = FrameType::Cfg;
  c.ai = true;
  c.aiName = "Robi";
  TEST_ASSERT_TRUE(decodeFrame(encodeFrame(c), g));
  TEST_ASSERT_TRUE(g.ai && g.aiName == "Robi");
}

// ------------------------------------------------------------- ADPCM

void test_adpcm_matches_golden_bytes() {
  std::vector<int16_t> pcm(kAdpcmGoldenSamples);
  for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = adpcmGoldenSample(static_cast<int>(i));
  auto enc = adpcmEncode(pcm.data(), pcm.size(), kVoiceRate);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sizeof(kAdpcmGolden)), static_cast<int>(enc.size()));
  TEST_ASSERT_TRUE(memcmp(enc.data(), kAdpcmGolden, enc.size()) == 0);
}

void test_adpcm_roundtrip_is_close() {
  std::vector<int16_t> pcm(16000);
  for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = static_cast<int16_t>(9000 * std::sin(i * 0.05));
  auto enc = adpcmEncode(pcm.data(), pcm.size(), kVoiceRate);
  TEST_ASSERT_EQUAL_INT(12 + 8000, static_cast<int>(enc.size()));  // 4:1
  TEST_ASSERT_EQUAL_INT(1000, adpcmDurationMs(enc.data(), enc.size()));
  std::vector<int16_t> dec;
  uint32_t rate = 0;
  TEST_ASSERT_TRUE(adpcmDecode(enc.data(), enc.size(), dec, rate));
  TEST_ASSERT_EQUAL_INT(16000, static_cast<int>(rate));
  double err = 0;
  for (size_t i = 200; i < pcm.size(); ++i) err += std::abs(pcm[i] - dec[i]);
  TEST_ASSERT_TRUE(err / (pcm.size() - 200) < 400.0);  // small vs a 9000 amplitude
}

void test_adpcm_rejects_garbage() {
  uint8_t junk[20] = {'N', 'O', 'P', 'E'};
  std::vector<int16_t> out;
  uint32_t rate;
  TEST_ASSERT_FALSE(adpcmDecode(junk, sizeof(junk), out, rate));
  uint8_t shortHdr[12] = {'L', 'A', 'D', '1', 0x80, 0x3E, 0, 0, 0xFF, 0xFF, 0, 0};  // claims 65535 samples
  TEST_ASSERT_EQUAL_INT(-1, adpcmDurationMs(shortHdr, sizeof(shortHdr)));
}

// ------------------------------------------------------------- VoiceFx

static double toneLevel(const std::vector<int16_t>& x, double hz, size_t from) {
  double re = 0, im = 0;  // single-bin DFT (Goertzel-equivalent)
  for (size_t i = from; i < x.size(); ++i) {
    double ph = 2 * M_PI * hz * i / kVoiceRate;
    re += x[i] * std::cos(ph);
    im -= x[i] * std::sin(ph);
  }
  return std::sqrt(re * re + im * im) / (x.size() - from);
}

void test_voice_polish_cuts_rumble_and_lifts_presence() {
  std::vector<int16_t> pcm(16000);
  for (size_t i = 0; i < pcm.size(); ++i)
    pcm[i] = static_cast<int16_t>(3000 * std::sin(2 * M_PI * 40 * i / kVoiceRate) + 3000 * std::sin(2 * M_PI * 3000 * i / kVoiceRate));
  double before = toneLevel(pcm, 3000, 1600) / toneLevel(pcm, 40, 1600);
  voicePolish(pcm.data(), pcm.size(), kVoiceRate);
  double after = toneLevel(pcm, 3000, 1600) / toneLevel(pcm, 40, 1600);
  TEST_ASSERT_TRUE(20 * std::log10(after / before) > 20.0);  // presence vs rumble, in dB
}

void test_voice_polish_brings_quiet_speech_up_without_clipping() {
  std::vector<int16_t> quiet(16000), loud(16000);
  for (size_t i = 0; i < quiet.size(); ++i) {
    double s = std::sin(2 * M_PI * 1000 * i / kVoiceRate);
    quiet[i] = static_cast<int16_t>(800 * s);    // about -32 dBFS
    loud[i] = static_cast<int16_t>(32000 * s);   // near full scale, gets the shelf boost on top
  }
  voicePolish(quiet.data(), quiet.size(), kVoiceRate);
  voicePolish(loud.data(), loud.size(), kVoiceRate);
  int peakQ = 0, peakL = 0;
  for (auto v : quiet) peakQ = std::max(peakQ, std::abs(static_cast<int>(v)));
  for (auto v : loud) peakL = std::max(peakL, std::abs(static_cast<int>(v)));
  TEST_ASSERT_TRUE(peakQ > 800 * 4);              // raised by more than 12 dB
  TEST_ASSERT_TRUE(peakL <= 32767 * 95 / 100 + 1);  // soft limiter ceiling
}

void test_speaker_preset_drops_what_the_speaker_cannot_play() {
  std::vector<int16_t> pcm(16000);
  for (size_t i = 0; i < pcm.size(); ++i)
    pcm[i] = static_cast<int16_t>(4000 * std::sin(2 * M_PI * 130 * i / kVoiceRate) + 4000 * std::sin(2 * M_PI * 1500 * i / kVoiceRate));
  double before = toneLevel(pcm, 1500, 1600) / toneLevel(pcm, 130, 1600);
  voicePolish(pcm.data(), pcm.size(), kVoiceRate, speakerVoiceFx());
  double after = toneLevel(pcm, 1500, 1600) / toneLevel(pcm, 130, 1600);
  TEST_ASSERT_TRUE(20 * std::log10(after / before) > 10.0);  // a voice's 130 Hz fundamental vs speech band
  int peak = 0;
  for (auto v : pcm) peak = std::max(peak, std::abs(static_cast<int>(v)));
  TEST_ASSERT_TRUE(peak <= 32767 * 95 / 100 + 1);
}

void test_voice_polish_handles_silence_and_empty() {
  std::vector<int16_t> zeros(4000, 0);
  voicePolish(zeros.data(), zeros.size(), kVoiceRate);
  for (auto v : zeros) TEST_ASSERT_EQUAL_INT(0, v);
  voicePolish(nullptr, 0, kVoiceRate);
  int16_t one = 1234;
  voicePolish(&one, 1, kVoiceRate);  // shorter than a frame: must not crash
}

// ------------------------------------------------------------- Keyboard

void test_keyboard_types_shifts_and_deletes() {
  Keyboard kb;
  int y1 = Keyboard::kTop + Keyboard::kRowH + 5;  // qwerty row
  int x0 = Keyboard::rowX(10);
  TEST_ASSERT_EQUAL_INT('q', kb.keyAt(x0 + 5, y1));
  kb.press(kb.keyAt(x0 + 5, y1));
  kb.press(Keyboard::kShift);
  kb.press(kb.keyAt(x0 + Keyboard::kKeyW + 5, y1));  // W
  kb.press(Keyboard::kPage);
  kb.press(kb.keyAt(x0 + 5, Keyboard::kTop + 5));  // '!'
  TEST_ASSERT_EQUAL_STRING("qW!", kb.text().c_str());
  kb.press(Keyboard::kDel);
  TEST_ASSERT_EQUAL_STRING("qW", kb.text().c_str());
  TEST_ASSERT_TRUE(kb.press(kb.keyAt(300, Keyboard::kBottomY + 5)) == Keyboard::Result::Done);
  TEST_ASSERT_EQUAL_INT(' ', kb.keyAt(160, Keyboard::kBottomY + 5));
  TEST_ASSERT_EQUAL_INT(0, kb.keyAt(2, Keyboard::kTop + 2 * Keyboard::kRowH + 5));  // gap beside 9-key row
}

void test_version_compare() {
  TEST_ASSERT_EQUAL_INT(1, compareVersions("0.10.0", "0.9.3"));
  TEST_ASSERT_EQUAL_INT(0, compareVersions("1.2", "1.2.0"));
  TEST_ASSERT_EQUAL_INT(-1, compareVersions("0.2.0", "0.2.1"));
}

// ------------------------------------------------------------- Text & anim

void test_fold_and_wrap() {
  TEST_ASSERT_EQUAL_STRING("Te quiero mucho, campe\xC3\xB3n",
                           foldForDisplay("Te quiero \xE2\x9D\xA4\xEF\xB8\x8F mucho, campe\xC3\xB3n", false).c_str());
  TEST_ASSERT_EQUAL_STRING("!Hola nandu!", foldForDisplay("\xC2\xA1Hola \xC3\xB1\x61nd\xC3\xBA!", true).c_str());
  auto lines = wrapText("hola mundo grande", 10, charCount);
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(lines.size()));
  TEST_ASSERT_EQUAL_STRING("hace 5 min", timeAgoEs(300).c_str());
}

void test_anim_basics() {
  TEST_ASSERT_TRUE(anim::easeOutBack(0.6f) > 1.f);
  TEST_ASSERT_TRUE(anim::heartbeat(80) > anim::heartbeat(800));
  anim::Rng rng(42);
  anim::ParticlePool<16> pool;
  TEST_ASSERT_EQUAL_INT(16, static_cast<int>(pool.burst(0, 0, 40, rng, 0, 50, 120)));
  for (int i = 0; i < 100; ++i) pool.update(20);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(pool.alive()));
}

// ------------------------------------------------------------- Voice notes

void test_hold_to_record_sends_a_voice_note() {
  App app = makeApp(1);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 1000);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Recording);
  TEST_ASSERT_TRUE(has(fx, EffectType::StartRec, static_cast<int>(RecPurpose::Note)));

  app.onTouch(Touch::Up, kBtnX, kBtnY, 4000);
  fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_TRUE(stop != nullptr);
  std::string id = stop->a;
  TEST_ASSERT_FALSE(id.empty());  // an id means "encode and upload"
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_TRUE(app.view().lastSend.state == SendState::Uploading);
  TEST_ASSERT_EQUAL_INT(3000, app.view().lastSend.ms);

  app.onUploadDone(id, true, 4500);
  TEST_ASSERT_TRUE(app.view().lastSend.state == SendState::Relayed);
  app.onFrame("{\"v\":1,\"t\":\"ack\",\"id\":\"" + id + "\",\"state\":\"seen\",\"from\":\"papa\"}", 9000);
  TEST_ASSERT_TRUE(app.view().lastSend.state == SendState::Seen);
  TEST_ASSERT_FALSE(app.view().toast.empty());  // "¡Lo escuchó!"
}

void test_too_short_recording_is_discarded() {
  App app = makeApp(2);
  holdButton(app, 1000, 300);
  auto fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_TRUE(stop != nullptr && stop->a.empty());
  TEST_ASSERT_TRUE(app.view().lastSend.state == SendState::None);
  TEST_ASSERT_FALSE(app.view().toast.empty());
}

void test_recording_stops_itself_at_30_seconds() {
  App app = makeApp(3);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 0);
  drain(app);
  app.tick(kMaxNoteMs + 5, -1, -1);
  auto fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_TRUE(stop != nullptr && !stop->a.empty());
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

void test_any_button_cancels_recording() {
  App app = makeApp(4);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 0);
  drain(app);
  app.onButton(Btn::B, 2000);
  auto fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_TRUE(stop != nullptr && stop->a.empty());
}

void test_failed_upload_waits_for_retry() {
  App app = makeApp(5);
  holdButton(app, 0, 2000);
  auto fx = drain(app);
  std::string id = findFx(fx, EffectType::StopRec)->a;
  app.onUploadDone(id, false, 2500);
  TEST_ASSERT_TRUE(app.view().lastSend.state == SendState::Queued);
  app.onUploadDone(id, true, 9000);
  TEST_ASSERT_TRUE(app.view().lastSend.state == SendState::Relayed);
}

void test_incoming_voice_prefetches_and_plays_on_tap() {
  App app = makeApp(6);
  app.onFrame(incomingVoice("n1"), 100);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Incoming);
  const Effect* fetch = findFx(fx, EffectType::Fetch);
  TEST_ASSERT_TRUE(fetch != nullptr && fetch->a == "n1");
  TEST_ASSERT_TRUE(has(fx, EffectType::Vibrate, static_cast<int>(VibPattern::Heartbeat)));
  auto frames = sentFrames(fx);
  TEST_ASSERT_TRUE(frames.size() == 1 && frames[0].state == AckState::Delivered);

  app.onTouch(Touch::Up, 10, 100, 500);
  fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Player);
  TEST_ASSERT_TRUE(findFx(fx, EffectType::Play)->a == "n1");
  frames = sentFrames(fx);
  TEST_ASSERT_TRUE(frames.size() == 1 && frames[0].state == AckState::Seen);
  TEST_ASSERT_EQUAL_INT(0, app.unread());

  app.onPlayProgress(0.5f);
  TEST_ASSERT_FALSE(app.view().playLoading);
  app.onPlayDone(true, 4000);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

void test_inbox_lists_and_plays_older_notes() {
  App app = makeApp(7);
  app.tick(0, 22 * 60, -1);  // bedtime: no takeover
  app.onFrame(incomingVoice("old"), 10);
  app.onFrame(incomingHeart("hrt"), 20);
  app.onFrame(incomingVoice("new"), 30);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_EQUAL_INT(3, app.unread());
  app.onButton(Btn::A, 40);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Inbox);
  drain(app);
  int y = kListTop + 2 * kInboxRowH + 5;  // third row = "old"
  app.onTouch(Touch::Down, 100, y, 50);
  app.onTouch(Touch::Up, 100, y, 60);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(findFx(fx, EffectType::Play)->a == "old");
  app.onButton(Btn::B, 70);  // stop playing, back to the list
  TEST_ASSERT_TRUE(app.view().screen == Screen::Inbox);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::StopPlay));
}

// Papá heard it on the phone app: the relay sends his Core2 a "seen" ack from its own role.
void test_heard_on_phone_app_clears_new_message() {
  AppConfig c;
  c.role = Role::Papa;
  App app(c, 21);
  app.onConnection(true, 0);
  drain(app);
  Frame f;
  f.type = FrameType::Msg;
  f.id = "h1";
  f.from = Role::Hijo;
  f.to = Role::Papa;
  f.kind = Kind::Voice;
  f.blob = "h1";
  f.ms = 3000;
  f.ts = 1761400000;
  app.onFrame(encodeFrame(f), 100);
  drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Incoming);
  TEST_ASSERT_EQUAL_INT(1, app.unread());

  const char* heard = "{\"v\":1,\"t\":\"ack\",\"id\":\"h1\",\"state\":\"seen\",\"from\":\"papa\",\"to\":\"papa\"}";
  app.onFrame(heard, 200);
  auto fx = drain(app);
  TEST_ASSERT_EQUAL_INT(0, app.unread());
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);  // nothing left to announce
  TEST_ASSERT_TRUE(has(fx, EffectType::Persist));
  TEST_ASSERT_TRUE(sentFrames(fx).empty());            // no ack goes back

  app.onFrame(heard, 300);  // again: nothing to do
  TEST_ASSERT_FALSE(has(drain(app), EffectType::Persist));
  app.onFrame("{\"v\":1,\"t\":\"ack\",\"id\":\"zz\",\"state\":\"seen\",\"from\":\"papa\",\"to\":\"papa\"}", 400);
  TEST_ASSERT_FALSE(has(drain(app), EffectType::Persist));
}

void test_incoming_during_recording_does_not_interrupt() {
  App app = makeApp(8);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 0);
  app.onFrame(incomingVoice("x"), 500);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Recording);
  TEST_ASSERT_EQUAL_INT(1, app.unread());
}

void test_duplicate_delivery_is_not_shown_twice() {
  App app = makeApp(10);
  app.onFrame(incomingVoice("dup"), 100);
  app.onButton(Btn::B, 150);  // open (plays)
  app.onButton(Btn::B, 160);  // leave player
  drain(app);
  app.onFrame(incomingVoice("dup"), 300);
  auto fx = drain(app);
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(app.inbox().size()));
  TEST_ASSERT_FALSE(has(fx, EffectType::Vibrate));
  TEST_ASSERT_FALSE(has(fx, EffectType::Fetch));
}

// ------------------------------------------------------------- AI

void test_ask_flow_records_thinks_and_speaks() {
  App app = makeApp(11);
  app.onButton(Btn::C, 0);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Ask);
  drain(app);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 100);
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Recording);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::StartRec, static_cast<int>(RecPurpose::Ask)));
  app.onTouch(Touch::Up, kBtnX, kBtnY, 2500);
  auto fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_TRUE(stop->arg == static_cast<int>(RecPurpose::Ask) && !stop->a.empty());
  std::string id = stop->a;
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Thinking);

  app.onAskResult("wrong-id", true, "q", "a", 3000);
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Thinking);  // stale answers ignored
  app.onAskResult(id, true, "\xC2\xBFPor qu\xC3\xA9 el cielo es azul?", "Por la luz del sol...", 5000);
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Speaking);
  app.onPlayDone(true, 9000);
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Answer);
}

// Follow-up questions keep one conversation: same session id, every turn kept,
// and the view scrolls with the voice unless the child scrolls by hand.
void test_ask_conversation_follow_ups_and_scrolling() {
  App app = makeApp(13);
  app.onButton(Btn::C, 0);
  std::string session = app.view().askSession;
  TEST_ASSERT_FALSE(session.empty());
  app.onTouch(Touch::Down, kBtnX, kBtnY, 100);
  app.onTouch(Touch::Up, kBtnX, kBtnY, 2000);
  auto fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_EQUAL_STRING(session.c_str(), stop->b.c_str());
  app.onAskResult(stop->a, true, "Q1", "A1", 3000);

  app.setAskLayout(30, 8, 0);  // one long answer: 30 wrapped lines, 8 fit
  app.onPlayProgress(0.f);
  TEST_ASSERT_EQUAL_INT(0, app.view().askTop);
  app.onPlayProgress(0.5f);
  TEST_ASSERT_EQUAL_INT(11, app.view().askTop);  // follows the voice
  app.onPlayDone(true, 9000);
  app.onButton(Btn::A, 9100);                   // scroll up by hand
  TEST_ASSERT_EQUAL_INT(9, app.view().askTop);
  for (int i = 0; i < 20; ++i) app.onButton(Btn::C, 9200 + i);
  TEST_ASSERT_EQUAL_INT(22, app.view().askTop); // clamped at the end
  TEST_ASSERT_TRUE(app.view().screen == Screen::Ask);

  app.onTouch(Touch::Down, 40, 60, 10000);      // follow-up: hold anywhere
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Recording);
  app.onTouch(Touch::Up, 40, 60, 12000);
  fx = drain(app);
  stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_EQUAL_STRING(session.c_str(), stop->b.c_str());
  app.onAskResult(stop->a, false, "Q2", "", 13000);
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(app.view().askLog.size()));
  TEST_ASSERT_TRUE(app.view().askLog[1].failed);
  app.setAskLayout(40, 8, 31);
  TEST_ASSERT_EQUAL_INT(31, app.view().askTop);  // newest question on top again

  app.onButton(Btn::B, 14000);
  app.onButton(Btn::C, 15000);                   // a new visit starts a new conversation
  TEST_ASSERT_TRUE(app.view().askLog.empty());
  TEST_ASSERT_TRUE(app.view().askSession != session);
}

void test_status_bar_tap_opens_wifi_setup() {
  App app = makeApp(14);
  drain(app);
  app.onTouch(Touch::Down, 290, 10, 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);  // acts on release
  app.onTouch(Touch::Up, 292, 12, 150);
  TEST_ASSERT_TRUE(app.view().screen == Screen::WifiList);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::ScanWifi));
  app.onButton(Btn::B, 200);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  app.onTouch(Touch::Up, 290, 10, 300);                 // a release alone does nothing
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

// Swipes a finger from x0 to x1 at height y, starting at time t.
static void swipe(App& app, int x0, int x1, int y, uint32_t t) {
  app.onTouch(Touch::Down, x0, y, t);
  for (int i = 1; i <= 4; ++i) app.onTouch(Touch::Move, x0 + (x1 - x0) * i / 4, y + i, t + 20 * i);
  app.onTouch(Touch::Up, x1, y + 4, t + 100);
}

static App appOnPage(uint32_t seed, int page) {
  App app = makeApp(seed);
  for (int p = 0; p < page; ++p) swipe(app, 280, 60, 60, 100 + p * 200);
  drain(app);
  return app;
}

void test_volume_page_slider() {
  App app = appOnPage(15, kPageVolume);
  TEST_ASSERT_EQUAL(kPageVolume, app.view().homePage);
  TEST_ASSERT_EQUAL(kVolumeDefault, app.view().volume);
  const int span = kVolTrackX1 - kVolTrackX0;
  auto xAt = [&](int level) { return kVolTrackX0 + span * level / kVolumeSteps; };
  // Tap: the knob jumps to the finger at once, the beep comes on release.
  app.onTouch(Touch::Down, xAt(3), kVolTrackY + 10, 1000);
  auto fx = drain(app);
  TEST_ASSERT_EQUAL(kPressVolSlider, app.view().pressedRow);
  TEST_ASSERT_EQUAL(3, app.view().volume);
  TEST_ASSERT_TRUE(has(fx, EffectType::SetVolume, 3));
  TEST_ASSERT_TRUE(has(fx, EffectType::Vibrate, static_cast<int>(VibPattern::Tap)));
  TEST_ASSERT_FALSE(has(fx, EffectType::Chime));
  app.onTouch(Touch::Up, xAt(3), kVolTrackY + 10, 1050);
  fx = drain(app);
  TEST_ASSERT_FALSE(has(fx, EffectType::SetVolume));      // same level
  TEST_ASSERT_TRUE(has(fx, EffectType::Chime, static_cast<int>(ChimeKind::RecStart)));  // hear the level
  // Drag: one tick per notch, a sideways drag never turns the page.
  app.onTouch(Touch::Down, xAt(3), kVolTrackY, 2000);
  drain(app);
  int ticks = 0;
  for (int i = 1; i <= 8; ++i) {
    app.onTouch(Touch::Move, xAt(3) + span * i / 16, kVolTrackY + i, 2000 + 20 * i);
    for (const Effect& e : drain(app)) ticks += e.type == EffectType::Vibrate;
  }
  TEST_ASSERT_EQUAL(8, app.view().volume);
  TEST_ASSERT_EQUAL(5, ticks);
  TEST_ASSERT_EQUAL(kPageVolume, app.view().homePage);
  app.onTouch(Touch::Move, kW + 40, kVolTrackY, 2300);     // past the end: clamped
  TEST_ASSERT_EQUAL(kVolumeSteps, app.view().volume);
  app.onTouch(Touch::Move, -20, kVolTrackY - 60, 2400);    // left of the track, wandering off it: silent
  TEST_ASSERT_EQUAL(0, app.view().volume);
  drain(app);
  app.onTouch(Touch::Up, -20, kVolTrackY - 60, 2450);
  fx = drain(app);
  TEST_ASSERT_FALSE(has(fx, EffectType::Chime));          // no beep when silent
  TEST_ASSERT_EQUAL(kPageVolume, app.view().homePage);
  TEST_ASSERT_EQUAL(-1, app.view().pressedRow);
  // Bedtime: no beep either.
  app.tick(2900, 21 * 60, -1);
  drain(app);
  app.onTouch(Touch::Down, xAt(5), kVolTrackY, 3000);
  app.onTouch(Touch::Up, xAt(5), kVolTrackY, 3050);
  TEST_ASSERT_EQUAL(5, app.view().volume);
  TEST_ASSERT_FALSE(has(drain(app), EffectType::Chime));
  // Off the slider (the speaker above it) a sideways drag still turns the page.
  swipe(app, 200, 100, 60, 4000);
  TEST_ASSERT_EQUAL(kPageWifi, app.view().homePage);
  TEST_ASSERT_EQUAL(0, App::volumeAt(kVolTrackX0 - 5));
  TEST_ASSERT_EQUAL(kVolumeSteps, App::volumeAt(kVolTrackX1 + 5));
  TEST_ASSERT_FALSE(App::inVolumeSlider(kVolTrackX0, kVolTrackY - kVolHitPadY - 1));
  app.setVolume(42);
  TEST_ASSERT_EQUAL(kVolumeSteps, app.view().volume);     // clamped on restore
}

void test_swipe_turns_home_pages() {
  App app = makeApp(30);
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePage);
  swipe(app, 60, 280, 60, 100);                           // right of the first page: wraps to the last
  TEST_ASSERT_EQUAL(kPagePower, app.view().homePage);
  TEST_ASSERT_EQUAL(-1, app.view().homePageDir);          // comes in from the left
  swipe(app, 280, 60, 60, 200);                           // and back
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePage);
  TEST_ASSERT_EQUAL(1, app.view().homePageDir);
  drain(app);
  swipe(app, 280, 60, 60, 300);                           // finger to the left: next page
  TEST_ASSERT_EQUAL(kPageVolume, app.view().homePage);
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePageFrom);
  TEST_ASSERT_EQUAL(320, static_cast<int>(app.view().homePageMs));  // turned during the drag, at 55 px
  TEST_ASSERT_TRUE(has(drain(app), EffectType::Vibrate, static_cast<int>(VibPattern::Tap)));
  swipe(app, 280, 20, 60, 500);                           // one swipe, one page, however long
  TEST_ASSERT_EQUAL(kPageWifi, app.view().homePage);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);    // the Wi-Fi page tap was swallowed
  swipe(app, 280, 60, 60, 700);
  TEST_ASSERT_EQUAL(kPagePower, app.view().homePage);
  swipe(app, 280, 60, 60, 900);                           // last page: wraps to the first
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePage);
  TEST_ASSERT_EQUAL(kPagePower, app.view().homePageFrom);
  TEST_ASSERT_EQUAL(1, app.view().homePageDir);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);    // the swipe over the record button did nothing
  swipe(app, 60, 280, 60, 1100);
  swipe(app, 60, 280, 60, 1200);
  TEST_ASSERT_EQUAL(kPageWifi, app.view().homePage);
  // Mostly vertical, or too short: not a swipe.
  app.onTouch(Touch::Down, 100, 40, 1300);
  app.onTouch(Touch::Move, 160, 140, 1320);
  app.onTouch(Touch::Move, 120, 40, 1340);
  TEST_ASSERT_EQUAL(kPageWifi, app.view().homePage);
  app.onTouch(Touch::Up, 120, 40, 1360);
  TEST_ASSERT_TRUE(app.view().screen == Screen::WifiList); // so it was a tap
}

void test_neighbour_icons_turn_the_carousel() {
  App app = makeApp(34);
  drain(app);
  app.onTouch(Touch::Down, kW - 10, kBtnY, 100);           // right edge: next page, on release
  TEST_ASSERT_EQUAL(kPressPeekNext, app.view().pressedRow);
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePage);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);    // not recording
  app.onTouch(Touch::Up, kW - 10, kBtnY, 150);
  TEST_ASSERT_EQUAL(kPageVolume, app.view().homePage);
  TEST_ASSERT_EQUAL(1, app.view().homePageDir);
  TEST_ASSERT_EQUAL(150, static_cast<int>(app.view().homePageMs));
  TEST_ASSERT_TRUE(has(drain(app), EffectType::Vibrate, static_cast<int>(VibPattern::Tap)));
  int vol = app.view().volume;
  app.onTouch(Touch::Down, 10, kBtnY, 1000);               // left edge on the volume page: previous,
  app.onTouch(Touch::Up, 10, kBtnY, 1050);                 // not the "-" button
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePage);
  TEST_ASSERT_EQUAL(-1, app.view().homePageDir);
  TEST_ASSERT_EQUAL(vol, app.view().volume);
  app.onTouch(Touch::Down, 10, kBtnY, 1100);               // and around to the last
  app.onTouch(Touch::Up, 10, kBtnY, 1150);
  TEST_ASSERT_EQUAL(kPagePower, app.view().homePage);
  app.onTouch(Touch::Down, 10, kBtnY, 1200);               // on the Wi-Fi page too (its tap-anywhere)
  app.onTouch(Touch::Up, 10, kBtnY, 1250);
  TEST_ASSERT_EQUAL(kPageWifi, app.view().homePage);
  app.onTouch(Touch::Down, 10, kBtnY, 1300);
  app.onTouch(Touch::Up, 10, kBtnY, 1350);
  TEST_ASSERT_EQUAL(kPageVolume, app.view().homePage);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  // A swipe that starts on an icon turns one page, not two.
  drain(app);
  swipe(app, kW - 10, 120, kBtnY, 2000);
  TEST_ASSERT_EQUAL(kPageWifi, app.view().homePage);
  // Above the icons' band the edge belongs to the page again (here: Wi-Fi's tap-anywhere).
  app.onTouch(Touch::Down, 10, kPeekY0 - 5, 3000);
  TEST_ASSERT_EQUAL(kPressWifiPage, app.view().pressedRow);
  app.onTouch(Touch::Up, 10, kPeekY0 - 5, 3050);
  TEST_ASSERT_TRUE(app.view().screen == Screen::WifiList);
}

void test_swipe_starting_on_record_button_drops_the_note() {
  App app = makeApp(31);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Recording);
  drain(app);
  app.onTouch(Touch::Move, kBtnX - 70, kBtnY + 5, 300);
  auto fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_NOT_NULL(stop);
  TEST_ASSERT_TRUE(stop->a.empty());                      // discarded, not sent
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_EQUAL(kPageVolume, app.view().homePage);
  TEST_ASSERT_TRUE(app.view().toast.empty());             // no "hold to record" nag
  app.onTouch(Touch::Up, kBtnX - 80, kBtnY, 350);
  TEST_ASSERT_TRUE(drain(app).empty());
  // Once speaking for real, sliding the finger doesn't throw the message away.
  swipe(app, 60, 280, 60, 500);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 1000);
  app.onTouch(Touch::Move, kBtnX - 80, kBtnY, 2000);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Recording);
  app.onTouch(Touch::Up, kBtnX - 80, kBtnY, 3000);
  fx = drain(app);
  stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_TRUE(stop && !stop->a.empty());
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePage);
}

void test_wifi_page_and_offline_line_open_setup() {
  App app = appOnPage(32, kPageWifi);
  app.onTouch(Touch::Down, 160, 120, 2000);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  app.onTouch(Touch::Up, 160, 120, 2050);
  TEST_ASSERT_TRUE(app.view().screen == Screen::WifiList);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::ScanWifi));
  app.onButton(Btn::B, 2100);
  TEST_ASSERT_EQUAL(kPageWifi, app.view().homePage);      // back where he was

  App off = makeApp(33, false);
  off.tick(5000, 600, 600);
  TEST_ASSERT_FALSE(off.offlineHint());                   // not right after boot
  off.onTouch(Touch::Down, 160, kOfflineTapY0 + 8, 5100);
  off.onTouch(Touch::Up, 160, kOfflineTapY0 + 8, 5150);
  TEST_ASSERT_TRUE(off.view().screen == Screen::Home);
  off.tick(kOfflineHintMs + 1000, 600, 600);
  TEST_ASSERT_TRUE(off.offlineHint());
  off.onTouch(Touch::Down, 160, kOfflineTapY0 + 8, kOfflineHintMs + 1100);
  off.onTouch(Touch::Up, 160, kOfflineTapY0 + 8, kOfflineHintMs + 1150);
  TEST_ASSERT_TRUE(off.view().screen == Screen::WifiList);
}

void test_power_button_hold_plays_goodbye_then_powers_off() {
  App app = appOnPage(34, kPagePower);
  app.tick(2000, 600, 600);
  drain(app);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 2100);           // a quick tap is not enough
  app.tick(2600, 600, 600);
  app.onTouch(Touch::Up, kBtnX, kBtnY, 2700);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_FALSE(app.view().toast.empty());
  drain(app);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 3000);
  TEST_ASSERT_EQUAL(kPressPower, app.view().pressedRow);
  app.tick(3000 + kPowerHoldMs - 1, 600, 600);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  app.tick(3000 + kPowerHoldMs, 600, 600);
  TEST_ASSERT_TRUE(app.view().screen == Screen::PowerOff);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(has(fx, EffectType::Persist));
  TEST_ASSERT_TRUE(has(fx, EffectType::Chime, static_cast<int>(ChimeKind::PowerOff)));
  TEST_ASSERT_FALSE(has(fx, EffectType::PowerOff));       // the animation plays first
  uint32_t t0 = 3000 + kPowerHoldMs;
  app.onTouch(Touch::Up, kBtnX, kBtnY, t0 + 100);         // nothing cancels it
  app.onButton(Btn::B, t0 + 200);
  app.onFrame(incomingVoice("m1"), t0 + 300);             // a message lands: kept, no takeover
  TEST_ASSERT_TRUE(app.view().screen == Screen::PowerOff);
  TEST_ASSERT_EQUAL(1, static_cast<int>(app.inbox().size()));
  app.onFrame("{\"v\":1,\"t\":\"call\",\"id\":\"c1\",\"action\":\"ring\",\"from\":\"papa\"}", t0 + 400);
  auto frames = sentFrames(drain(app));
  TEST_ASSERT_TRUE(frames.back().type == FrameType::Call && frames.back().action == CallAction::Decline);
  app.tick(t0 + kPowerOffAnimMs - 1, 600, 600);
  TEST_ASSERT_FALSE(has(drain(app), EffectType::PowerOff));
  app.tick(t0 + kPowerOffAnimMs, 600, 600);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::PowerOff));
  app.tick(t0 + kPowerOffAnimMs + 500, 600, 600);
  TEST_ASSERT_FALSE(has(drain(app), EffectType::PowerOff));  // only once

  App night = appOnPage(35, kPagePower);
  night.tick(1000, 21 * 60, 600);
  drain(night);
  night.powerOff(1100);
  TEST_ASSERT_FALSE(has(drain(night), EffectType::Chime)); // bedtime: silent
}

#ifdef LATIDO_LAUNCHER
// Launcher builds (env native-launcher mirrors env papa-launcher): a quick tap on the
// power button goes back to the M5 Launcher; a hold still plays the goodbye and powers off.
void test_launcher_tap_goes_to_launcher_hold_still_powers_off() {
  App app = appOnPage(37, kPagePower);
  app.tick(2000, 600, 600);
  drain(app);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 2100);
  app.onTouch(Touch::Up, kBtnX, kBtnY, 2100 + kLauncherTapMs - 1);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(has(fx, EffectType::Launcher));
  TEST_ASSERT_TRUE(has(fx, EffectType::StopPlay));
  TEST_ASSERT_FALSE(has(fx, EffectType::PowerOff));
  TEST_ASSERT_TRUE(app.view().toast.empty());

  App slow = appOnPage(38, kPagePower);                   // a hold given up halfway: only the hint
  slow.tick(2000, 600, 600);
  drain(slow);
  slow.onTouch(Touch::Down, kBtnX, kBtnY, 2100);
  slow.tick(2100 + kLauncherTapMs, 600, 600);
  slow.onTouch(Touch::Up, kBtnX, kBtnY, 2100 + kLauncherTapMs);
  TEST_ASSERT_FALSE(has(drain(slow), EffectType::Launcher));
  TEST_ASSERT_FALSE(slow.view().toast.empty());
  TEST_ASSERT_TRUE(slow.view().screen == Screen::Home);

  App hold = appOnPage(39, kPagePower);                   // the full hold still powers off
  hold.tick(2000, 600, 600);
  drain(hold);
  hold.onTouch(Touch::Down, kBtnX, kBtnY, 3000);
  hold.tick(3000 + kPowerHoldMs, 600, 600);
  TEST_ASSERT_TRUE(hold.view().screen == Screen::PowerOff);
  hold.onTouch(Touch::Up, kBtnX, kBtnY, 3000 + kPowerHoldMs + 10);
  hold.tick(3000 + kPowerHoldMs + kPowerOffAnimMs, 600, 600);
  fx = drain(hold);
  TEST_ASSERT_TRUE(has(fx, EffectType::PowerOff));
  TEST_ASSERT_FALSE(has(fx, EffectType::Launcher));
}
#endif

void test_boot_animation_then_home_or_wifi_setup() {
  App app = makeApp(36);
  app.boot(0);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Boot);
  auto fx = drain(app);
  TEST_ASSERT_FALSE(has(fx, EffectType::Chime));          // silent: bedtime is unknown at boot
  TEST_ASSERT_TRUE(has(fx, EffectType::Vibrate, static_cast<int>(VibPattern::Heartbeat)));
  app.onFrame(incomingVoice("m1"), 500);                  // no takeover during the intro
  TEST_ASSERT_TRUE(app.view().screen == Screen::Boot);
  app.tick(kBootAnimMs - 1, 600, 600);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Boot);
  app.tick(kBootAnimMs, 600, 600);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);

  App setup = makeApp(37);
  setup.boot(0);
  setup.enterWifiSetup(10);                               // no saved networks: scan during the intro
  TEST_ASSERT_TRUE(setup.view().screen == Screen::Boot);
  TEST_ASSERT_TRUE(has(drain(setup), EffectType::ScanWifi));
  setup.onTouch(Touch::Down, 160, 120, 400);              // a tap skips the intro...
  TEST_ASSERT_TRUE(setup.view().screen == Screen::WifiList);
  setup.onTouch(Touch::Up, 160, 120, 450);                // ...and its release picks nothing
  TEST_ASSERT_TRUE(setup.view().screen == Screen::WifiList);

  App skip = makeApp(38);
  skip.boot(0);
  skip.onButton(Btn::C, 100);
  TEST_ASSERT_TRUE(skip.view().screen == Screen::Home);   // the button only skipped the intro
}

void test_sleep_returns_to_the_record_page() {
  App app = appOnPage(39, kPagePower);
  app.tick(1000, 600, 600);
  app.tick(1000 + 90000 + 10, 600, 600);
  TEST_ASSERT_TRUE(app.view().asleep);
  TEST_ASSERT_EQUAL(kPageRecord, app.view().homePage);
}

void test_without_calls_b_opens_prizes_and_rings_are_declined() {
  App app = makeApp(16, true, false);
  app.onButton(Btn::B, 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Wallet);
  TEST_ASSERT_TRUE(sentFrames(drain(app)).empty());      // no call started
  app.onButton(Btn::B, 200);
  app.onFrame("{\"v\":1,\"t\":\"call\",\"id\":\"c1\",\"action\":\"ring\",\"from\":\"papa\"}", 300);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  auto frames = sentFrames(drain(app));
  TEST_ASSERT_TRUE(frames.size() == 1 && frames[0].type == FrameType::Call && frames[0].action == CallAction::Decline);
}

void test_papa_c_shows_usage() {
  AppConfig c;
  c.role = Role::Papa;
  App app(c, 17);
  app.onConnection(true, 0);
  drain(app);
  app.onButton(Btn::C, 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Usage);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::FetchUsage));
  TEST_ASSERT_FALSE(app.view().usage.loaded);
  UsageInfo u;
  u.today = 6200;
  app.onUsage(u);
  TEST_ASSERT_TRUE(app.view().usage.loaded);
  TEST_ASSERT_EQUAL(6200, app.view().usage.today);
  app.onButton(Btn::A, 200);                              // no refresh button
  TEST_ASSERT_FALSE(has(drain(app), EffectType::FetchUsage));
  TEST_ASSERT_TRUE(app.view().screen == Screen::Usage);
  app.onButton(Btn::B, 300);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

void test_inbox_items_expire_3_days_after_arrival() {
  App app = makeApp(18);
  const int64_t t0 = 1790000000;
  app.tick(0, 12 * 60, -1, t0);
  app.onFrame(incomingVoice("old"), 10);
  app.tick(20, 12 * 60, -1, t0 + 3600);
  app.onFrame(incomingVoice("new"), 30);
  app.onButton(Btn::B, 40);                               // Incoming -> plays; leave
  app.onButton(Btn::B, 50);
  if (app.view().screen != Screen::Home) app.onButton(Btn::B, 60);
  drain(app);
  TEST_ASSERT_EQUAL(2, static_cast<int>(app.inbox().size()));
  std::string saved = app.serializeInbox();
  app.tick(100, 12 * 60, -1, t0 + kInboxKeepS - 1);
  TEST_ASSERT_EQUAL(2, static_cast<int>(app.inbox().size()));
  app.tick(200, 12 * 60, -1, t0 + kInboxKeepS);
  TEST_ASSERT_EQUAL(1, static_cast<int>(app.inbox().size()));
  TEST_ASSERT_EQUAL_STRING("new", app.inbox()[0].id.c_str());
  TEST_ASSERT_TRUE(has(drain(app), EffectType::Persist));
  App back = makeApp(19);                                 // arrival time survives a restart
  TEST_ASSERT_TRUE(back.loadInbox(saved));
  back.tick(0, 12 * 60, -1, t0 + kInboxKeepS + 3600);
  TEST_ASSERT_EQUAL(0, static_cast<int>(back.inbox().size()));
}

void test_unsynced_clock_is_ignored() {
  App app = makeApp(21);
  const int64_t synced = 1790000000;
  app.tick(0, 12 * 60, -1, 951709440);                    // RTC before NTP: Feb 2000
  TEST_ASSERT_EQUAL(0, static_cast<int>(app.view().nowEpoch));
  app.onFrame(incomingVoice("early", 3000, synced - 10), 10);  // ts: relay's send time
  app.onButton(Btn::B, 20);
  app.onButton(Btn::B, 30);
  if (app.view().screen != Screen::Home) app.onButton(Btn::B, 40);
  drain(app);
  app.tick(100, 12 * 60, -1, synced);                     // NTP arrives: the early note must stay
  TEST_ASSERT_EQUAL(1, static_cast<int>(app.inbox().size()));
  app.tick(200, 12 * 60, -1, synced - 10 + kInboxKeepS);  // 3 days after the relay sent it
  TEST_ASSERT_EQUAL(0, static_cast<int>(app.inbox().size()));
}

void test_clear_inbox_empties_and_persists() {
  App app = makeApp(22);
  app.onFrame(incomingVoice("x1"), 10);
  app.onFrame(incomingVoice("x2"), 20);
  drain(app);
  TEST_ASSERT_TRUE(app.inbox().size() >= 1);
  app.clearInbox(30);
  TEST_ASSERT_EQUAL(0, static_cast<int>(app.inbox().size()));
  TEST_ASSERT_EQUAL(0, app.unread());
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::Persist));
}

void test_prize_preview_is_never_kept() {
  App app = makeApp(20);
  app.tick(0, 12 * 60, -1);
  app.previewGift("Cocinar la misma receta", 1, 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Gift);
  TEST_ASSERT_NOT_NULL(app.coupon("demo"));
  TEST_ASSERT_TRUE(app.serializeInbox().find("demo") == std::string::npos);
  app.onTouch(Touch::Up, 160, 120, 100 + kGiftRevealMs + 10);  // saved: the wallet shows it
  TEST_ASSERT_TRUE(app.view().screen == Screen::Wallet);
  TEST_ASSERT_EQUAL(1, static_cast<int>(app.wallet().size()));
  app.onButton(Btn::B, 100 + kGiftRevealMs + 20);              // leaving ends the preview
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_NULL(app.coupon("demo"));
  TEST_ASSERT_TRUE(app.wallet().empty());
}

void test_ask_times_out() {
  App app = makeApp(12);
  app.onButton(Btn::C, 0);
  holdButton(app, 100, 2000);
  auto fx = drain(app);
  const Effect* stop = findFx(fx, EffectType::StopRec);
  TEST_ASSERT_NOT_NULL(stop);
  std::string id = stop->a;
  app.tick(2100 + kAskTimeoutMs + 1, -1, -1);
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Error);
  TEST_ASSERT_EQUAL(1, static_cast<int>(app.view().askLog.size()));   // the chat box says so
  TEST_ASSERT_TRUE(app.view().askLog[0].failed);
  TEST_ASSERT_TRUE(app.view().askLog[0].a.find("no responde") != std::string::npos);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::Chime, static_cast<int>(ChimeKind::Error)));
  // The answer turns up late while he's still there: it replaces the error and is spoken.
  TEST_ASSERT_TRUE(app.onAskResult(id, true, "Q", "A", 2100 + kAskTimeoutMs + 5000));
  TEST_ASSERT_TRUE(app.view().askPhase == AskPhase::Speaking);
  TEST_ASSERT_EQUAL(1, static_cast<int>(app.view().askLog.size()));
  TEST_ASSERT_FALSE(app.view().askLog[0].failed);
  TEST_ASSERT_EQUAL_STRING("A", app.view().askLog[0].a.c_str());
  TEST_ASSERT_FALSE(app.onAskResult(id, true, "Q", "A", 2100 + kAskTimeoutMs + 6000));  // only once

  // Asked again before the first answer came: the old answer is dropped, never played.
  App again = makeApp(16);
  again.onButton(Btn::C, 0);
  holdButton(again, 100, 2000);
  fx = drain(again);
  std::string first = findFx(fx, EffectType::StopRec)->a;
  again.tick(2100 + kAskTimeoutMs + 1, -1, -1);
  again.onTouch(Touch::Down, 160, 120, 50000);              // hold the chat to ask again
  again.onTouch(Touch::Up, 160, 120, 52000);
  TEST_ASSERT_TRUE(again.view().askPhase == AskPhase::Thinking);
  TEST_ASSERT_FALSE(again.onAskResult(first, true, "Q1", "A1", 53000));
  TEST_ASSERT_TRUE(again.view().askPhase == AskPhase::Thinking);

  // Left Chispa's screen: dropped too.
  App gone = makeApp(17);
  gone.onButton(Btn::C, 0);
  holdButton(gone, 100, 2000);
  fx = drain(gone);
  std::string q = findFx(fx, EffectType::StopRec)->a;
  gone.tick(2100 + kAskTimeoutMs + 1, -1, -1);
  gone.onButton(Btn::B, 45000);
  TEST_ASSERT_TRUE(gone.view().screen == Screen::Home);
  TEST_ASSERT_FALSE(gone.onAskResult(q, true, "Q", "A", 46000));
}

void test_ai_hidden_when_disabled_or_bedtime() {
  App app = makeApp(13);
  app.onFrame("{\"v\":1,\"t\":\"cfg\",\"ai\":false}", 0);
  app.onButton(Btn::C, 10);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);

  App night = makeApp(14);
  night.tick(0, 21 * 60, -1);
  night.onButton(Btn::C, 10);
  TEST_ASSERT_TRUE(night.view().screen == Screen::Home);
  TEST_ASSERT_FALSE(night.view().toast.empty());  // "Chispa está dormido"
}

void test_kill_switch_closes_the_ai_screen() {
  App app = makeApp(15);
  app.onButton(Btn::C, 0);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 100);
  drain(app);
  app.onFrame("{\"v\":1,\"t\":\"cfg\",\"ai\":false}", 200);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_TRUE(has(fx, EffectType::StopRec));
}

// ------------------------------------------------------------- Wi-Fi

void test_wifi_setup_on_device() {
  App app = makeApp(16, false);
  app.enterWifiSetup(0);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::ScanWifi));
  TEST_ASSERT_TRUE(app.view().scanning);
  app.onWifiScan({{"Vecino", -80, true}, {"Casa Abuela", -50, true}, {"Libre", -70, false}}, 100);
  TEST_ASSERT_EQUAL_STRING("Casa Abuela", app.view().networks[0].ssid.c_str());  // strongest first

  int y = kListTop + 5;
  app.onTouch(Touch::Down, 100, y, 200);
  app.onTouch(Touch::Up, 100, y, 210);
  TEST_ASSERT_TRUE(app.view().screen == Screen::WifiPass);

  int x0 = Keyboard::rowX(10), yq = Keyboard::kTop + Keyboard::kRowH + 5;
  for (int k = 0; k < 2; ++k) {  // type "qq"
    app.onTouch(Touch::Down, x0 + 5, yq, 300);
    app.onTouch(Touch::Up, x0 + 5, yq, 310);
  }
  app.onTouch(Touch::Down, 300, Keyboard::kBottomY + 5, 400);  // OK
  app.onTouch(Touch::Up, 300, Keyboard::kBottomY + 5, 410);
  auto fx = drain(app);
  const Effect* join = findFx(fx, EffectType::JoinWifi);
  TEST_ASSERT_TRUE(join != nullptr);
  TEST_ASSERT_EQUAL_STRING("Casa Abuela", join->a.c_str());
  TEST_ASSERT_EQUAL_STRING("qq", join->b.c_str());

  app.onWifiJoin(false, 500);
  TEST_ASSERT_TRUE(app.view().join == JoinState::Failed);
  app.onTouch(Touch::Up, 100, 100, 600);  // back to fix the password
  TEST_ASSERT_TRUE(app.view().screen == Screen::WifiPass);
  TEST_ASSERT_EQUAL_STRING("qq", app.keyboard().text().c_str());  // typed text kept

  app.onTouch(Touch::Down, 300, Keyboard::kBottomY + 5, 700);
  app.onTouch(Touch::Up, 300, Keyboard::kBottomY + 5, 710);
  app.onWifiJoin(true, 800);
  fx = drain(app);
  const Effect* save = findFx(fx, EffectType::SaveWifi);
  TEST_ASSERT_TRUE(save != nullptr && save->a == "Casa Abuela" && save->b == "qq");
  app.tick(800 + 2000, -1, -1);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

void test_open_network_skips_keyboard() {
  App app = makeApp(17, false);
  app.enterWifiSetup(0);
  app.onWifiScan({{"Libre", -60, false}}, 10);
  app.onTouch(Touch::Down, 100, kListTop + 5, 20);
  app.onTouch(Touch::Up, 100, kListTop + 5, 30);
  TEST_ASSERT_TRUE(app.view().screen == Screen::WifiJoin);
  auto fx = drain(app);
  const Effect* join = findFx(fx, EffectType::JoinWifi);
  TEST_ASSERT_TRUE(join && join->b.empty());
}

void test_remote_wifi_push_is_saved() {
  App app = makeApp(18);
  app.onFrame("{\"v\":1,\"t\":\"wifi\",\"ssid\":\"Casa Tia\",\"pass\":\"secreto\"}", 10);
  auto fx = drain(app);
  const Effect* save = findFx(fx, EffectType::SaveWifi);
  TEST_ASSERT_TRUE(save && save->a == "Casa Tia" && save->b == "secreto");
}

// ------------------------------------------------------------- Game layer & misc

void test_quiet_hours_are_silent() {
  App app = makeApp(22);
  app.tick(10, 21 * 60, -1);
  drain(app);
  app.onFrame(incomingVoice("night"), 100);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_FALSE(has(fx, EffectType::Vibrate));
  TEST_ASSERT_FALSE(has(fx, EffectType::Chime));
  TEST_ASSERT_TRUE(has(fx, EffectType::Fetch));  // still downloads it for the morning
}

void test_offline_redeem_flushes_after_hello() {
  AppConfig c;
  App app(c, 23);
  app.onFrame("{\"v\":1,\"t\":\"coupon\",\"id\":\"k1\",\"title\":\"Un abrazo\",\"tag\":\"papa\",\"tier\":\"common\",\"state\":\"wallet\"}", 0);
  app.onTouch(Touch::Down, 160, kStripY0 + 5, 1);
  app.onTouch(Touch::Up, 160, kStripY0 + 5, 2);
  app.onTouch(Touch::Down, 100, kListTop + 5, 3);
  app.onTouch(Touch::Up, 100, kListTop + 5, 4);
  app.onTouch(Touch::Down, 160, kUseY0 + 5, 5);
  app.onTouch(Touch::Up, 160, kUseY0 + 5, 6);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(sentFrames(drain(app)).size()));
  app.onConnection(true, 500);
  auto frames = sentFrames(drain(app));
  TEST_ASSERT_TRUE(frames.size() == 2 && frames[0].type == FrameType::Hello && frames[1].type == FrameType::Redeem);
}

void test_ids_are_unique() {
  App app = makeApp(24);
  std::vector<std::string> ids;
  for (int i = 0; i < 50; ++i) {
    app.onButton(Btn::B, static_cast<uint32_t>(i * 10));      // call
    ids.push_back(app.view().callId);
    app.onButton(Btn::B, static_cast<uint32_t>(i * 10 + 5));  // cancel
  }
  for (size_t i = 0; i < ids.size(); ++i)
    for (size_t k = i + 1; k < ids.size(); ++k) TEST_ASSERT_TRUE(ids[i] != ids[k]);
}


// ------------------------------------------------------------- Rocket & coupons

static std::string couponFrame(const char* id, const char* state, const char* note = nullptr) {
  Frame f;
  f.type = FrameType::Coupon;
  f.id = id;
  f.title = "Ir al cine juntos";
  f.tier = 1;
  f.couponState = std::string(state) == "new" ? CouponState::New
                : std::string(state) == "pending" ? CouponState::Pending
                : std::string(state) == "used" ? CouponState::Used
                : std::string(state) == "removed" ? CouponState::Removed : CouponState::Wallet;
  if (note) f.note = note;
  return encodeFrame(f);
}

void test_bond_snapshot_updates_the_view() {
  App app = makeApp(30);
  app.onFrame("{\"v\":1,\"t\":\"bond\",\"fuel\":72,\"pos\":431,\"trips\":3,\"waiting\":false,\"mode\":\"visit\",\"gifts\":3}", 10);
  TEST_ASSERT_EQUAL_INT(72, app.view().bond.fuel);
  TEST_ASSERT_EQUAL_INT(431, app.view().bond.pos);
  TEST_ASSERT_TRUE(app.view().bond.mode == BondMode::Visit);
}

void test_new_coupon_opens_the_gift_box() {
  App app = makeApp(31);
  app.onFrame(couponFrame("g1", "new"), 100);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Gift);
  TEST_ASSERT_EQUAL_STRING("g1", app.view().giftId.c_str());
  TEST_ASSERT_TRUE(has(fx, EffectType::Chime, static_cast<int>(ChimeKind::LevelUp)));
  TEST_ASSERT_TRUE(has(fx, EffectType::Persist));
  app.onTouch(Touch::Up, 100, 100, 200);  // first tap skips the animation
  TEST_ASSERT_TRUE(app.view().screen == Screen::Gift);
  app.onTouch(Touch::Up, 100, 100, 300);  // second tap saves it: the wallet shows where it went
  TEST_ASSERT_TRUE(app.view().screen == Screen::Wallet);
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(app.wallet().size()));
}

void test_gift_waits_at_bedtime_and_opens_from_the_rocket() {
  App app = makeApp(32);
  app.tick(0, 22 * 60, -1);
  app.onFrame(couponFrame("g2", "new"), 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(app.giftsToReveal()));
  app.onTouch(Touch::Down, 160, kStripY0 + 5, 200);
  app.onTouch(Touch::Up, 160, kStripY0 + 5, 250);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Gift);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(app.giftsToReveal()));
}

void test_rocket_opens_wallet_and_coupon_redeems() {
  App app = makeApp(33);
  app.tick(0, 22 * 60, -1);
  app.onFrame(couponFrame("g3", "new"), 10);
  app.tick(20, 12 * 60, -1);
  app.onTouch(Touch::Down, 160, kStripY0 + 5, 30);  // opens the waiting gift
  app.onTouch(Touch::Up, 160, kStripY0 + 5, 40);
  app.onButton(Btn::B, 50);
  app.onButton(Btn::B, 60);   // saved -> wallet
  app.onButton(Btn::B, 65);   // wallet -> home
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  app.onTouch(Touch::Down, 160, kStripY0 + 5, 70);  // nothing waiting: wallet
  app.onTouch(Touch::Up, 160, kStripY0 + 5, 80);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Wallet);
  app.onTouch(Touch::Down, 100, kListTop + 5, 90);
  app.onTouch(Touch::Up, 100, kListTop + 5, 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::CouponView);
  drain(app);
  app.onTouch(Touch::Down, 160, kUseY0 + 5, 110);
  app.onTouch(Touch::Up, 160, kUseY0 + 5, 120);
  auto fx = drain(app);
  auto frames = sentFrames(fx);
  TEST_ASSERT_TRUE(frames.size() == 1 && frames[0].type == FrameType::Redeem && frames[0].id == "g3");
  TEST_ASSERT_TRUE(app.coupon("g3")->state == CouponState::Pending);
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(app.outboxSize()));  // retried until confirmed

  app.onFrame(couponFrame("g3", "pending"), 130);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(app.outboxSize()));
  app.onFrame(couponFrame("g3", "wallet", "En mi pr\xC3\xB3xima visita"), 140);  // Papá: not now
  TEST_ASSERT_TRUE(app.coupon("g3")->state == CouponState::Wallet);
  TEST_ASSERT_TRUE(app.view().toast.find("Ahora no") == 0);

  app.onTouch(Touch::Down, 160, kUseY0 + 5, 150);
  app.onTouch(Touch::Up, 160, kUseY0 + 5, 160);
  app.onFrame(couponFrame("g3", "used"), 170);  // Papá: accepted
  TEST_ASSERT_TRUE(app.coupon("g3")->state == CouponState::Used);
  TEST_ASSERT_FALSE(app.view().toast.empty());
}

void test_used_coupons_sort_last_and_persist() {
  App app = makeApp(34);
  app.tick(0, 22 * 60, -1);
  app.onFrame(couponFrame("a", "new"), 1);
  app.onFrame(couponFrame("b", "new"), 2);
  app.onFrame(couponFrame("b", "used"), 3);
  app.onFrame(couponFrame("c", "new"), 4);
  auto w = app.wallet();
  TEST_ASSERT_EQUAL_STRING("c", w[0]->id.c_str());
  TEST_ASSERT_EQUAL_STRING("b", w[2]->id.c_str());
  App restored = makeApp(35);
  TEST_ASSERT_TRUE(restored.loadInbox(app.serializeInbox()));
  TEST_ASSERT_EQUAL_INT(3, static_cast<int>(restored.wallet().size()));
  TEST_ASSERT_TRUE(restored.coupon("b")->state == CouponState::Used);
}

void test_papa_device_celebrates_his_gift() {
  AppConfig c;
  c.role = Role::Papa;
  c.peerName = "Nico";
  App app(c, 36);
  app.onFrame("{\"v\":1,\"t\":\"bond\",\"fuel\":90,\"pos\":990,\"trips\":2,\"waiting\":false,\"mode\":\"normal\",\"gifts\":2}", 1);
  TEST_ASSERT_TRUE(app.view().toast.empty());  // first snapshot: nothing new
  app.onFrame("{\"v\":1,\"t\":\"bond\",\"fuel\":90,\"pos\":0,\"trips\":3,\"waiting\":false,\"mode\":\"normal\",\"gifts\":3}", 2);
  TEST_ASSERT_TRUE(app.view().toast.find("Nico") != std::string::npos);
}

void test_papa_device_lists_his_coupons_read_only() {
  AppConfig c;
  c.role = Role::Papa;
  c.peerName = "Nico";
  App app(c, 38);
  app.onFrame("{\"v\":1,\"t\":\"cfg\",\"ai\":false,\"bond\":true}", 1);
  app.onFrame(couponFrame("p1", "new"), 10);
  app.onFrame(couponFrame("p2", "used"), 11);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);  // no gift box takeover on Papá's side
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(app.giftsToReveal()));
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(app.wallet().size()));

  app.onButton(Btn::B, 20);  // PREMIOS
  TEST_ASSERT_TRUE(app.view().screen == Screen::Wallet);
  app.onTouch(Touch::Down, 100, kListTop + 5, 30);
  app.onTouch(Touch::Up, 100, kListTop + 5, 40);
  TEST_ASSERT_TRUE(app.view().screen == Screen::CouponView);
  drain(app);
  app.onTouch(Touch::Down, 160, kUseY0 + 5, 50);
  app.onTouch(Touch::Up, 160, kUseY0 + 5, 60);
  TEST_ASSERT_TRUE(sentFrames(drain(app)).empty());  // Papá's device never redeems
  TEST_ASSERT_TRUE(app.coupon("p1")->state == CouponState::Wallet);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(app.outboxSize()));

  app.onFrame(couponFrame("p1", "pending"), 70);
  TEST_ASSERT_TRUE(app.view().toast.find("Nico quiere usar") == 0);
  app.onFrame(couponFrame("p1", "used"), 80);
  TEST_ASSERT_TRUE(app.coupon("p1")->state == CouponState::Used);
}

void test_removed_coupon_leaves_wallet_gift_box_and_outbox() {
  App app = makeApp(39);
  app.tick(0, 22 * 60, -1);                 // bedtime: gifts wait unopened
  app.onFrame(couponFrame("r1", "new"), 1);
  app.onFrame(couponFrame("r2", "new"), 2);
  app.onFrame(couponFrame("r3", "wallet"), 3);
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(app.giftsToReveal()));
  app.onFrame(couponFrame("r1", "removed"), 4);
  TEST_ASSERT_NULL(app.coupon("r1"));
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(app.giftsToReveal()));
  app.onFrame(couponFrame("r1", "removed"), 5);  // repeated: harmless
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(app.wallet().size()));

  app.tick(10, 12 * 60, -1);
  app.onTouch(Touch::Down, 160, kStripY0 + 5, 15);  // opens the waiting gift r2
  app.onTouch(Touch::Up, 160, kStripY0 + 5, 20);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Gift);
  app.onFrame(couponFrame("r2", "removed"), 30);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Wallet);  // the box it was showing is gone

  app.onTouch(Touch::Down, 100, kListTop + 5, 40);       // r3: ask to use it
  app.onTouch(Touch::Up, 100, kListTop + 5, 50);
  app.onTouch(Touch::Down, 160, kUseY0 + 5, 60);
  app.onTouch(Touch::Up, 160, kUseY0 + 5, 70);
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(app.outboxSize()));
  drain(app);
  app.onFrame(couponFrame("r3", "removed"), 80);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(app.outboxSize()));  // stop retrying it
  TEST_ASSERT_TRUE(app.view().screen == Screen::Wallet);
  TEST_ASSERT_TRUE(app.wallet().empty());
  TEST_ASSERT_TRUE(has(drain(app), EffectType::Persist));
  App restored = makeApp(40);
  TEST_ASSERT_TRUE(restored.loadInbox(app.serializeInbox()));
  TEST_ASSERT_TRUE(restored.wallet().empty());
}

void test_rocket_switched_off_hides_and_ignores_the_strip() {
  App app = makeApp(37);
  app.onFrame("{\"v\":1,\"t\":\"cfg\",\"ai\":true,\"bond\":false}", 1);
  app.onTouch(Touch::Down, 160, kStripY0 + 5, 2);
  app.onTouch(Touch::Up, 160, kStripY0 + 5, 3);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

// ------------------------------------------------------------- Live calls

static std::string callFrame(const std::string& id, const char* action, const char* reason = nullptr) {
  std::string s = "{\"v\":1,\"t\":\"call\",\"id\":\"" + id + "\",\"action\":\"" + action + "\",\"from\":\"papa\"";
  if (reason) s += std::string(",\"reason\":\"") + reason + "\"";
  return s + "}";
}

static Frame onlyCall(const std::vector<Effect>& fx) {
  for (const auto& f : sentFrames(fx)) if (f.type == FrameType::Call) return f;
  TEST_ASSERT_TRUE_MESSAGE(false, "no call frame sent");
  return Frame();
}

void test_call_flow_push_to_talk() {
  App app = makeApp(40);
  app.onButton(Btn::B, 0);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Calling);
  TEST_ASSERT_TRUE(onlyCall(fx).action == CallAction::Ring);
  std::string id = app.view().callId;
  app.tick(10, 12 * 60, -1);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::Chime, static_cast<int>(ChimeKind::Ringback)));

  app.onFrame(callFrame(id, "accept"), 1000);
  TEST_ASSERT_TRUE(app.view().screen == Screen::InCall);
  drain(app);

  app.onTouch(Touch::Down, kBtnX, kBtnY, 2000);  // hold to talk
  fx = drain(app);
  TEST_ASSERT_TRUE(app.view().floor == Floor::Requested);
  TEST_ASSERT_TRUE(has(fx, EffectType::StartRec, static_cast<int>(RecPurpose::Call)));
  TEST_ASSERT_TRUE(onlyCall(fx).action == CallAction::Talk);
  app.onFrame(callFrame(id, "floor_ok"), 2100);
  TEST_ASSERT_TRUE(app.view().floor == Floor::Mine);
  app.onTouch(Touch::Up, kBtnX, kBtnY, 5000);  // release to listen
  fx = drain(app);
  TEST_ASSERT_TRUE(app.view().floor == Floor::None);
  TEST_ASSERT_TRUE(has(fx, EffectType::StopRec, static_cast<int>(RecPurpose::Call)));
  TEST_ASSERT_TRUE(onlyCall(fx).action == CallAction::Listen);

  app.onFrame(callFrame(id, "talk"), 6000);  // Papá talks
  TEST_ASSERT_TRUE(app.view().floor == Floor::Theirs);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 6100);  // can't interrupt
  TEST_ASSERT_TRUE(app.view().floor == Floor::Theirs);
  TEST_ASSERT_FALSE(app.view().toast.empty());
  app.onFrame(callFrame(id, "listen"), 8000);
  TEST_ASSERT_TRUE(app.view().floor == Floor::None);

  drain(app);
  app.onButton(Btn::B, 9000);  // hang up
  fx = drain(app);
  TEST_ASSERT_TRUE(onlyCall(fx).action == CallAction::End);
  TEST_ASSERT_TRUE(has(fx, EffectType::StopPlay));
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

void test_incoming_call_rings_and_answers() {
  App app = makeApp(41);
  app.tick(0, 12 * 60, -1);
  app.onFrame(callFrame("c9", "ring"), 100);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Ringing);
  app.tick(200, 12 * 60, -1);
  auto fx = drain(app);
  TEST_ASSERT_TRUE(has(fx, EffectType::Chime, static_cast<int>(ChimeKind::Ring)));
  TEST_ASSERT_TRUE(has(fx, EffectType::Vibrate, static_cast<int>(VibPattern::Heartbeat)));
  app.onTouch(Touch::Down, kBtnX, kBtnY, 300);
  fx = drain(app);
  TEST_ASSERT_TRUE(app.view().screen == Screen::InCall);
  Frame f = onlyCall(fx);
  TEST_ASSERT_TRUE(f.action == CallAction::Accept && f.id == "c9");
}

void test_calls_respect_bedtime_and_busy() {
  App night = makeApp(42);
  night.tick(0, 21 * 60, -1);
  drain(night);
  night.onFrame(callFrame("c1", "ring"), 10);
  Frame f = onlyCall(drain(night));
  TEST_ASSERT_TRUE(f.action == CallAction::Decline && f.reason == "sleep");
  TEST_ASSERT_TRUE(night.view().screen == Screen::Home);

  App rec = makeApp(43);
  rec.onTouch(Touch::Down, kBtnX, kBtnY, 0);  // recording a voice note
  drain(rec);
  rec.onFrame(callFrame("c2", "ring"), 10);
  f = onlyCall(drain(rec));
  TEST_ASSERT_TRUE(f.action == CallAction::Decline && f.reason == "busy");
  TEST_ASSERT_TRUE(rec.view().screen == Screen::Recording);
}

void test_unanswered_call_times_out() {
  App app = makeApp(44);
  app.onButton(Btn::B, 0);
  drain(app);
  app.tick(kCallRingMs + 1, 12 * 60, -1);
  Frame f = onlyCall(drain(app));
  TEST_ASSERT_TRUE(f.action == CallAction::End && f.reason == "timeout");
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_FALSE(app.view().toast.empty());
}

void test_call_answers_from_the_other_side() {
  App app = makeApp(45);
  app.onButton(Btn::B, 0);
  std::string id = app.view().callId;
  app.onFrame(callFrame(id, "decline", "sleep"), 10);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_TRUE(app.view().toast.find("durmiendo") != std::string::npos);
  app.onButton(Btn::B, 20);
  id = app.view().callId;
  app.onFrame(callFrame(id, "offline"), 30);
  TEST_ASSERT_TRUE(app.view().toast.find("conectado") != std::string::npos);
  app.onFrame(callFrame("someone-else", "accept"), 40);  // stale: ignored
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

void test_floor_busy_and_dropped_call() {
  App app = makeApp(46);
  app.onButton(Btn::B, 0);
  std::string id = app.view().callId;
  app.onFrame(callFrame(id, "accept"), 10);
  app.onTouch(Touch::Down, kBtnX, kBtnY, 20);
  drain(app);
  app.onFrame(callFrame(id, "floor_busy"), 30);
  TEST_ASSERT_TRUE(app.view().floor == Floor::Theirs);
  TEST_ASSERT_TRUE(has(drain(app), EffectType::StopRec));
  app.onConnection(false, 40);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_TRUE(app.view().toast.find("cort") != std::string::npos);
}

void test_missed_call_and_long_talk_cap() {
  App app = makeApp(47);
  app.onFrame(callFrame("m1", "ring"), 0);
  app.onFrame(callFrame("m1", "end", "timeout"), 100);
  TEST_ASSERT_TRUE(app.view().toast.find("perdida") != std::string::npos);

  App talk = makeApp(48);
  talk.onButton(Btn::B, 0);
  std::string id = talk.view().callId;
  talk.onFrame(callFrame(id, "accept"), 10);
  talk.onTouch(Touch::Down, kBtnX, kBtnY, 20);
  talk.onFrame(callFrame(id, "floor_ok"), 30);
  drain(talk);
  talk.tick(30 + kCallMaxTalkMs + 1, 12 * 60, -1);
  TEST_ASSERT_TRUE(talk.view().floor == Floor::None);
  TEST_ASSERT_TRUE(onlyCall(drain(talk)).action == CallAction::Listen);
}

void test_call_chunks_match_golden_stream() {
  std::vector<int16_t> pcm(kAdpcmGoldenSamples);
  for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = adpcmGoldenSample(static_cast<int>(i));
  AdpcmStream st;
  std::vector<int16_t> joined;
  for (unsigned c = 0; c < kAdpcmGoldenChunkCount; ++c) {
    size_t start = c * kAdpcmGoldenChunkSamples;
    size_t n = std::min<size_t>(kAdpcmGoldenChunkSamples, pcm.size() - start);
    auto bytes = adpcmEncodeChunk(st, pcm.data() + start, n);
    std::string hex;
    char b[3];
    for (uint8_t x : bytes) { snprintf(b, sizeof(b), "%02x", x); hex += b; }
    TEST_ASSERT_EQUAL_STRING(kAdpcmGoldenChunks[c], hex.c_str());
    uint16_t seq = 0;
    TEST_ASSERT_TRUE(adpcmDecodeChunk(bytes.data(), bytes.size(), joined, &seq));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(c), seq);
  }
  auto whole = adpcmEncode(pcm.data(), pcm.size(), kVoiceRate);
  std::vector<int16_t> ref;
  uint32_t rate;
  adpcmDecode(whole.data(), whole.size(), ref, rate);
  TEST_ASSERT_TRUE(ref == joined);  // seamless: no clicks between chunks
}

// ------------------------------------------------------------- display sleep

void test_display_sleeps_after_idle_and_first_touch_only_wakes() {
  App app = makeApp(61);
  app.tick(1000, 12 * 60, -1);
  TEST_ASSERT_FALSE(app.view().asleep);
  app.tick(89000, 12 * 60, -1);
  TEST_ASSERT_FALSE(app.view().asleep);
  app.tick(91000, 12 * 60, -1);
  TEST_ASSERT_TRUE(app.view().asleep);
  drain(app);
  // Touching the record button while asleep must not start a recording.
  app.onTouch(Touch::Down, kBtnX, kBtnY, 92000);
  app.onTouch(Touch::Up, kBtnX, kBtnY, 92100);
  app.tick(92200, 12 * 60, -1);
  TEST_ASSERT_FALSE(app.view().asleep);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
  TEST_ASSERT_FALSE(has(drain(app), EffectType::StartRec));
  // The next touch works normally.
  app.onTouch(Touch::Down, kBtnX, kBtnY, 93000);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Recording);
}

void test_button_while_asleep_only_wakes() {
  App app = makeApp(62);
  app.onFrame(incomingVoice("m1"), 10);
  app.tick(200000, 12 * 60, -1);  // Incoming timed out to Home, then idle
  app.tick(300000, 12 * 60, -1);
  TEST_ASSERT_TRUE(app.view().asleep);
  app.onButton(Btn::A, 300100);    // would open the inbox when awake
  TEST_ASSERT_FALSE(app.view().asleep);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);
}

void test_message_wakes_display_but_not_at_bedtime() {
  App app = makeApp(63);
  app.tick(100000, 12 * 60, -1);
  TEST_ASSERT_TRUE(app.view().asleep);
  app.onFrame(incomingVoice("day"), 100100);
  app.tick(100200, 12 * 60, -1);
  TEST_ASSERT_FALSE(app.view().asleep);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Incoming);

  App night = makeApp(64);
  night.tick(100000, 21 * 60, -1);
  TEST_ASSERT_TRUE(night.view().asleep);
  night.onFrame(incomingVoice("night"), 100100);
  night.tick(100200, 21 * 60, -1);
  TEST_ASSERT_TRUE(night.view().asleep);  // bedtime: silent and dark
  TEST_ASSERT_TRUE(night.view().screen == Screen::Home);
}

void test_ring_wakes_display_and_busy_screens_never_sleep() {
  App app = makeApp(65);
  app.tick(100000, 12 * 60, -1);
  TEST_ASSERT_TRUE(app.view().asleep);
  app.onFrame(callFrame("c1", "ring"), 100100);
  app.tick(100200, 12 * 60, -1);
  TEST_ASSERT_FALSE(app.view().asleep);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Ringing);

  App rec = makeApp(66);
  rec.onTouch(Touch::Down, kBtnX, kBtnY, 10);  // holding to record
  TEST_ASSERT_TRUE(rec.view().screen == Screen::Recording);
  rec.tick(20000, 12 * 60, -1);
  TEST_ASSERT_FALSE(rec.view().asleep);
}

void test_sleep_returns_to_home_and_can_be_disabled() {
  App app = makeApp(67);
  app.onFrame(incomingVoice("m2"), 20);
  app.tick(70000, 12 * 60, -1);      // Incoming timed out to Home
  app.onButton(Btn::A, 70100);       // open the inbox
  TEST_ASSERT_TRUE(app.view().screen == Screen::Inbox);
  app.tick(160200, 12 * 60, -1);
  TEST_ASSERT_TRUE(app.view().asleep);
  TEST_ASSERT_TRUE(app.view().screen == Screen::Home);

  AppConfig c;
  c.sleepAfterMs = 0;
  App never(c, 68);
  never.tick(10000000, 12 * 60, -1);
  TEST_ASSERT_FALSE(never.view().asleep);
}


// ------------------------------------------------------------- time zones

static const char* kTzMontreal = "EST5EDT,M3.2.0,M11.1.0";
static const char* kTzBogota = "<-05>5";

void test_time_zone_fixed_offset_and_dst_edges() {
  TEST_ASSERT_EQUAL_INT(8 * 60, localMinuteOfDay(1794315600, kTzBogota));        // 2026-11-10 13:00Z -> 08:00
  TEST_ASSERT_EQUAL_INT(-18000, localUtcOffset(1794315600, kTzBogota));
  // Montréal spring forward: 2026-03-08 07:00Z is 03:00 EDT; one second earlier is 01:59 EST.
  TEST_ASSERT_EQUAL_INT(1 * 60 + 59, localMinuteOfDay(1772953199, kTzMontreal));
  TEST_ASSERT_EQUAL_INT(3 * 60, localMinuteOfDay(1772953200, kTzMontreal));
  // Fall back: 2026-11-01 06:00Z is 01:00 EST; one second earlier is 01:59 EDT.
  TEST_ASSERT_EQUAL_INT(1 * 60 + 59, localMinuteOfDay(1793512799, kTzMontreal));
  TEST_ASSERT_EQUAL_INT(1 * 60, localMinuteOfDay(1793512800, kTzMontreal));
  TEST_ASSERT_EQUAL_INT(-1, localMinuteOfDay(0, kTzMontreal));
  TEST_ASSERT_EQUAL_INT(12 * 60, localMinuteOfDay(43200, "garbage"));             // unparsable -> UTC
}

// Cross-check against the host C library for both zones over several years.
void test_time_zone_matches_libc() {
  const char* zones[] = {kTzMontreal, kTzBogota, "CET-1CEST,M3.5.0,M10.5.0/3", "AEST-10AEDT,M10.1.0,M4.1.0/3"};
  const char* old = getenv("TZ");
  std::string saved = old ? old : "";
  for (const char* z : zones) {
    setenv("TZ", z, 1);
    tzset();
    for (int64_t t = 1704067200; t < 1924992000; t += 7919) {  // 2024..2031, odd step hits all hours
      time_t tt = static_cast<time_t>(t);
      struct tm tm;
      localtime_r(&tt, &tm);
      int want = tm.tm_hour * 60 + tm.tm_min;
      int got = localMinuteOfDay(t, z);
      if (want != got) {
        char msg[96];
        snprintf(msg, sizeof(msg), "%s at %lld: libc %d, ours %d", z, static_cast<long long>(t), want, got);
        TEST_FAIL_MESSAGE(msg);
      }
    }
  }
  if (old) setenv("TZ", saved.c_str(), 1); else unsetenv("TZ");
  tzset();
}

// On the device a socket frame is stamped with a fresh millis(), then the main
// loop ticks with the timestamp it took a moment earlier. Time must not run
// backwards: the ring used to expire on the spot as a missed call.
void test_calls_survive_out_of_order_timestamps() {
  App callee = makeApp(47);
  callee.tick(5000, 12 * 60, -1);
  callee.onFrame(callFrame("c7", "ring"), 5003);
  callee.tick(5002, 12 * 60, -1);
  TEST_ASSERT_TRUE(callee.view().screen == Screen::Ringing);

  App caller = makeApp(48);
  caller.tick(7000, 12 * 60, -1);
  caller.onButton(Btn::B, 7000);
  std::string id = caller.view().callId;
  caller.onFrame(callFrame(id, "accept"), 7010);
  caller.tick(7008, 12 * 60, -1);
  TEST_ASSERT_TRUE(caller.view().screen == Screen::InCall);
  caller.tick(8000, 12 * 60, -1);
  TEST_ASSERT_TRUE(caller.view().screen == Screen::InCall);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_json_parses_basic_types);
  RUN_TEST(test_json_decodes_escapes_and_surrogates);
  RUN_TEST(test_json_rejects_bad_input);
  RUN_TEST(test_protocol_valid_fixtures_decode);
  RUN_TEST(test_protocol_invalid_fixtures_rejected);
  RUN_TEST(test_protocol_roundtrip_every_type);
  RUN_TEST(test_adpcm_matches_golden_bytes);
  RUN_TEST(test_adpcm_roundtrip_is_close);
  RUN_TEST(test_adpcm_rejects_garbage);
  RUN_TEST(test_voice_polish_cuts_rumble_and_lifts_presence);
  RUN_TEST(test_voice_polish_brings_quiet_speech_up_without_clipping);
  RUN_TEST(test_voice_polish_handles_silence_and_empty);
  RUN_TEST(test_speaker_preset_drops_what_the_speaker_cannot_play);
  RUN_TEST(test_display_sleeps_after_idle_and_first_touch_only_wakes);
  RUN_TEST(test_button_while_asleep_only_wakes);
  RUN_TEST(test_message_wakes_display_but_not_at_bedtime);
  RUN_TEST(test_ring_wakes_display_and_busy_screens_never_sleep);
  RUN_TEST(test_sleep_returns_to_home_and_can_be_disabled);
  RUN_TEST(test_time_zone_fixed_offset_and_dst_edges);
  RUN_TEST(test_time_zone_matches_libc);
  RUN_TEST(test_calls_survive_out_of_order_timestamps);
  RUN_TEST(test_keyboard_types_shifts_and_deletes);
  RUN_TEST(test_version_compare);
  RUN_TEST(test_fold_and_wrap);
  RUN_TEST(test_anim_basics);
  RUN_TEST(test_hold_to_record_sends_a_voice_note);
  RUN_TEST(test_too_short_recording_is_discarded);
  RUN_TEST(test_recording_stops_itself_at_30_seconds);
  RUN_TEST(test_any_button_cancels_recording);
  RUN_TEST(test_failed_upload_waits_for_retry);
  RUN_TEST(test_incoming_voice_prefetches_and_plays_on_tap);
  RUN_TEST(test_heard_on_phone_app_clears_new_message);
  RUN_TEST(test_inbox_lists_and_plays_older_notes);
  RUN_TEST(test_incoming_during_recording_does_not_interrupt);
  RUN_TEST(test_duplicate_delivery_is_not_shown_twice);
  RUN_TEST(test_ask_flow_records_thinks_and_speaks);
  RUN_TEST(test_ask_times_out);
  RUN_TEST(test_ask_conversation_follow_ups_and_scrolling);
  RUN_TEST(test_status_bar_tap_opens_wifi_setup);
  RUN_TEST(test_volume_page_slider);
  RUN_TEST(test_swipe_turns_home_pages);
  RUN_TEST(test_neighbour_icons_turn_the_carousel);
  RUN_TEST(test_swipe_starting_on_record_button_drops_the_note);
  RUN_TEST(test_wifi_page_and_offline_line_open_setup);
  RUN_TEST(test_power_button_hold_plays_goodbye_then_powers_off);
#ifdef LATIDO_LAUNCHER
  RUN_TEST(test_launcher_tap_goes_to_launcher_hold_still_powers_off);
#endif
  RUN_TEST(test_boot_animation_then_home_or_wifi_setup);
  RUN_TEST(test_sleep_returns_to_the_record_page);
  RUN_TEST(test_without_calls_b_opens_prizes_and_rings_are_declined);
  RUN_TEST(test_papa_c_shows_usage);
  RUN_TEST(test_inbox_items_expire_3_days_after_arrival);
  RUN_TEST(test_unsynced_clock_is_ignored);
  RUN_TEST(test_clear_inbox_empties_and_persists);
  RUN_TEST(test_prize_preview_is_never_kept);
  RUN_TEST(test_ai_hidden_when_disabled_or_bedtime);
  RUN_TEST(test_kill_switch_closes_the_ai_screen);
  RUN_TEST(test_wifi_setup_on_device);
  RUN_TEST(test_open_network_skips_keyboard);
  RUN_TEST(test_remote_wifi_push_is_saved);
  RUN_TEST(test_quiet_hours_are_silent);
  RUN_TEST(test_offline_redeem_flushes_after_hello);
  RUN_TEST(test_ids_are_unique);
  RUN_TEST(test_bond_snapshot_updates_the_view);
  RUN_TEST(test_new_coupon_opens_the_gift_box);
  RUN_TEST(test_gift_waits_at_bedtime_and_opens_from_the_rocket);
  RUN_TEST(test_rocket_opens_wallet_and_coupon_redeems);
  RUN_TEST(test_used_coupons_sort_last_and_persist);
  RUN_TEST(test_papa_device_celebrates_his_gift);
  RUN_TEST(test_papa_device_lists_his_coupons_read_only);
  RUN_TEST(test_removed_coupon_leaves_wallet_gift_box_and_outbox);
  RUN_TEST(test_rocket_switched_off_hides_and_ignores_the_strip);
  RUN_TEST(test_call_flow_push_to_talk);
  RUN_TEST(test_incoming_call_rings_and_answers);
  RUN_TEST(test_calls_respect_bedtime_and_busy);
  RUN_TEST(test_unanswered_call_times_out);
  RUN_TEST(test_call_answers_from_the_other_side);
  RUN_TEST(test_floor_busy_and_dropped_call);
  RUN_TEST(test_missed_call_and_long_talk_cap);
  RUN_TEST(test_call_chunks_match_golden_stream);
  return UNITY_END();
}
