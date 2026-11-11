# Latido: context for Claude Code

This project was designed and written in a claude.ai chat with Sergio (the owner).
This file carries that context over. Read it before doing anything.

## Who and why

Sergio lives in Montréal; his 8-year-old son lives in Bogotá. Latido is a pair of
M5Stack Core2 devices (one each) so they can stay in touch: voice notes, live
walk-talkie calls, a shared "rocket" that unlocks real-life gift coupons, and
"Chispa", a kid-safe spoken AI. Sergio is a C++/C#/Python engineer; be direct
and technical with him. Device UI text is Spanish; code and comments are English.

**Deadline:** Sergio flies to Bogotá on Nov 13, 2026 to give his son the device.
Priority order on real hardware: (1) voice notes work end to end, (2) Wi-Fi setup
on the device, (3) the rocket/coupons (server-side, low risk), (4) live calls,
(5) Chispa (ships switched off; Sergio enables it remotely after testing).

## Where things stand

- `firmware/lib/latido_core/` is pure C++ (protocol, App state machine, ADPCM codec,
  keyboard, animation math). It is unit tested: 47 tests, passing under ASan/UBSan.
- `firmware/src/main.cpp` and `firmware/src/Renderer.cpp` have NEVER been compiled
  against the real libraries. They were only syntax-checked against stub headers.
  **The first real `pio run` is expected to fail in places. Fixing those errors is
  the main job now.** Likely trouble spots:
  - M5Unified `M5.Mic` chunked recording, and switching mic <-> speaker (they share
    the I2S clock pin GPIO0 on the Core2, which is why calls are half-duplex)
  - `M5.Speaker.playRaw` queueing (`isPlaying(ch)` semantics), call playback on channel 2
  - ESP8266Audio MP3 playback (AudioOutputM5 adapter in main.cpp) for Chispa's answers
  - links2004/WebSockets: `beginSSL` / `beginSslWithCA`, `setExtraHeaders` order, `sendBIN`
  - HTTPClient `collectHeaders` / `sendRequest` overloads; efont names (`efontJA_14/16/24`)
  - `pushRotateZoom` for the 2x pixel-art scaling; `fillArc`; `qrcode` is no longer used
- `relay/` (Cloudflare Worker + Durable Object) has 58 passing tests (`npm test`)
  but has not been deployed yet. Workers AI model output shapes (Whisper, Llama Guard,
  MeloTTS) are handled defensively but unverified.
- `simulator/` runs the same App logic (JS port) + the real relay code in a browser;
  `node simulator/test/e2e.test.mjs` checks flows and renders every screen.
- The phone web app (`relay/src/phone.html`, served at /app) is syntax-checked only.

## Rules that must not change without asking Sergio

- Child safety for Chispa: strict Spanish kid system prompt, Llama Guard on the question
  AND the answer, fail closed (gentle redirect if a check errors), daily limit, allowed
  hours, push-to-talk only, Q&A log visible to Sergio, remote kill switch.
- Rocket/coupons: max one gift per Monday-Sunday week (Bogotá time); never goes backwards;
  coupons never taken away; tuned by year simulations in `relay/test/bond.test.js`.
- Bedtime (20:30-06:30 Bogotá on his device): silent, no takeover, calls auto-decline.
- No copyrighted characters in the art; all sprites in `shared/pixel-art.txt` are original.
- Never commit `firmware/include/config.h` or `ca_roots.h` (tokens / certs).

## How to work here

- After editing `shared/pixel-art.txt`, `relay/src/phone.html`, `relay/src/adpcm.js`,
  `relay/src/bond.js`, `relay/src/logic.js` or `simulator/src/*`: run `python3 tools/build.py`.
- After editing `shared/protocol-fixtures.json`: run `python3 tools/gen_fixtures.py`.
- Protocol changes must stay in sync in three places: `Protocol.cpp`, `relay/src/logic.js`
  (validateFrame), and the fixtures. Both test suites read the same fixtures.
- Run everything: `./tools/test_all.sh`. Keep all suites green.
- Flash: `cd firmware && cp include/config.example.h include/config.h` (fill tokens),
  then `pio run -e hijo -t upload` / `pio run -e papa -t upload`; monitor with
  `pio device monitor`. The Core2 enumerates as /dev/cu.usbserial-* or
  /dev/cu.wchusbserial-* (WCH CH9102 USB-serial; may need the WCH macOS driver).
- Relay deploy steps are in README.md section 1 (R2 bucket, three token secrets, deploy).

## Suggested first session

1. Confirm the Core2 is visible (`ls /dev/cu.*`), install PlatformIO if needed.
2. `cd firmware && pio test -e native` (should pass: pure core).
3. Create config.h with placeholder tokens and `pio run -e hijo`. Fix compile errors
   one by one against the real library headers, keeping latido_core untouched unless
   a real bug is found (then add a unit test).
4. Flash, check the boot screen and the on-device Wi-Fi setup, then deploy the relay
   and test a voice note between the two devices.
