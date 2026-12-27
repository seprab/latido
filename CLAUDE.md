# Latido: context for Claude Code

This project was designed and written with Claude. This file carries that context
over. Read it before doing anything.

## Who and why

Latido is a pair of M5Stack Core2 devices, one for a dad (Papá) and one for his son
in another city, so they can stay in touch: voice notes, a shared "rocket" that
unlocks real-life gift coupons, and "Chispa", a kid-safe spoken AI. The owner is a
C++/C#/Python engineer; be direct and technical. Device UI text is Spanish; code and
comments are English.

Keep personal details out of the repo (it may be public): no real names, ages,
addresses, Wi-Fi networks or tokens in code, tests, fixtures, docs or commits.
Use placeholders such as "Nico" for the son's name.

## Where things stand

- Both devices run the firmware built from this repo (`pio run -e hijo|papa`); `main.cpp`
  and `Renderer.cpp` compile cleanly against the real libraries and were tested on the
  real hardware (Nov 2026): home carousel, volume, Wi-Fi setup, Chispa end to end.
- `firmware/lib/latido_core/` is pure C++ (protocol, App state machine, ADPCM codec,
  keyboard, animation math), unit tested under ASan/UBSan (`pio test -e native`).
- `relay/` (Cloudflare Worker + Durable Object) is deployed at latido.ponderly.co
  (`npx wrangler deploy`, logs with `npx wrangler tail`); `npm test` must stay green.
- `simulator/` runs the same App logic (JS port) + the real relay code in a browser;
  `node simulator/test/e2e.test.mjs` checks flows and renders every screen.
- The phone web app (`relay/src/phone.html`, served at /app) is syntax-checked only.
- Field notes: behind a phone hotspot the ESP32 needs Wi-Fi power save off while the
  screen is on (it was 17 s per TLS handshake and ~3 KB/s otherwise), and TLS
  handshakes are capped at 15 s so one stalled request can't block the net task.
  `tools/serial_log.py <port> logs/<role>.log` records a device without resetting it;
  any main-loop pass over 250 ms logs `slow loop`.
- The relay WebSocket runs on its own task (`socketTask` in main.cpp): only that task
  touches `ws`; frames and connection events cross to the main loop through queues.
- Live calls are off: `AppConfig::calls` is false, rings are declined, and the call
  audio path was removed from main.cpp (call screens and tests remain in the core).

## Rules that must not change without asking the owner

- Child safety for Chispa: strict Spanish kid system prompt, Llama Guard on the question
  AND the answer, fail closed (gentle redirect if a check errors), daily limit, allowed
  hours, push-to-talk only, Q&A log visible to the owner, remote kill switch.
- Rocket/coupons: moves only on messages HE sends (not Papá's, not listens; never with time, silence or visits); max one gift
  per Monday-Sunday week (Bogotá time); never goes backwards;
  coupons are only removed by Papá from the phone app (Quitar), never automatically;
  tuned by year simulations in `relay/test/bond.test.js`.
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
