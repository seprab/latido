# Latido

Latido is a pair of M5Stack Core2 devices with a retro game-console look, one for a dad (Papá) and one for his son, who live in different cities. They send each other **voice notes**, texts and hearts, a shared pixel **rocket** turns the son's messages into real-life gift coupons, and the son can ask **Chispa**, an original pixel robot, questions out loud. Papá also has a phone web app to send notes, listen to his son's and manage everything.

The device UI is in Spanish. Code and comments are in English.

## Architecture

```
 Core2 (papa env)                                  Core2 (hijo env)
        │  wss + https                                    │
        └──────────►  Cloudflare Worker  ◄────────────────┘
                     (relay, on your domain)
                 Durable Object "Pair": queue, presence, settings, rocket
                 R2 bucket: voice notes, firmware images
                 Workers AI: speech-to-text, chat, safety check, text-to-speech
                              ▲
                              │  https://<your-domain>/app
                       Papá's phone (web app)
```

| Part | Where | What it is |
|---|---|---|
| Firmware | `firmware/` | PlatformIO project for the Core2. `lib/latido_core/` holds all device behavior as pure, unit-tested C++ (protocol, app state machine, ADPCM codec, keyboard, animation math). `src/` is the Core2 glue: `main.cpp` (audio, Wi-Fi, network task, updates), `Renderer.cpp` (pixel scenes), `PixelArt.h` (generated). |
| Relay | `relay/` | Cloudflare Worker plus one Durable Object. `logic.js` (relay and AI policy, pure), `bond.js` (rocket and coupons, pure), `adpcm.js`, `index.js` (HTTP endpoints, hourly alarm, AI calls), `phone.html` (the phone web app, served at `/app`). |
| Simulator | `simulator/` | Both devices in a browser, running a JS port of the app logic against the real relay code, codec and pixel art. `dist/latido-simulator.html` is one self-contained file. |
| Shared | `shared/` | Protocol fixtures, the ADPCM golden vector, and the pixel art source (palette, sprites, font). Both test suites read these. |
| Docs | `docs/PROTOCOL.md` | WebSocket frames, HTTP endpoints, audio format and delivery guarantees. |
| Tools | `tools/` | `build.py` (regenerates art, phone page and simulator), `gen_fixtures.py`, `make_ca_bundle.py` (TLS roots for the firmware), `serial_log.py`, `screenshot.py`, `test_all.sh`. |

## What it does

**On the devices**

- **Home screen.** A swipeable carousel: the main page with the big record button and the rocket, plus volume, Wi-Fi and power pages. Start-up and shutdown animations.
- **Voice notes.** Hold the big button and talk (up to 30 s); release to send. Status under the button: *Enviando… → Enviado → Entregado → ¡Lo escuchó!*
- **Receiving.** A "¡NUEVO MENSAJE!" banner with sparks, a heartbeat vibration and a chiptune jingle. Notes download in the background, so playback starts at once.
- **A: inbox.** The last 16 messages, kept for 3 days after they arrive, with unread dots.
- **B: prizes.** The son's coupon wallet. Papá's device shows the same coupons, read-only.
- **C: Chispa** on the son's device: hold to ask a question out loud, and Chispa answers out loud with the text in a speech bubble. On Papá's device, C shows how much of the daily AI allowance is used.
- **Bedtime** on the son's device (20:30–06:30 his time): no sound, no vibration, no takeover, just a badge. Chispa is asleep.
- **Offline.** Everything waits on the device and at the relay, and arrives in order later.
- **Wi-Fi without a computer.** Pick a network and type the password on the device, or send it from the phone app. Up to 8 networks are remembered and the strongest in range is joined. Hold A and C for 3 seconds to open Wi-Fi setup.
- **Over-the-air updates.** Each device checks a minute after boot and every 6 hours, shows "ACTUALIZANDO", installs and restarts. A download that stalls for 30 s gives up instead of freezing the device.
- **Live calls** (walkie-talkie style) exist in the core and the relay but are switched off: `AppConfig::calls` is false, and the call audio path was removed from `main.cpp`. The Core2's microphone and speaker share an I2S clock pin, so a full-duplex call isn't possible on this hardware.

**Phone web app** (`/app`, add it to the home screen)

- **Voz:** hold to record, listen back, send; or send a heart.
- **Buzón:** the son's recent notes, hearts and texts. Listening here tells his device you heard it, and Papá's Core2 (firmware 0.9.3+) stops showing it as new.
- **Cohete:** rocket status, Visita and Pausa modes, his coupon requests (Aceptar, or Ahora no with a reason), the next gift, removing a coupon (Quitar), and the gift pool.
- **IA:** Chispa's kill switch, name, daily limit, allowed hours, and the question log.
- **Wi-Fi:** send a network to his device.

While the app is open on screen, his device shows Papá online, even with Papá's Core2 off.

## The rocket

Only the son's messages move it: a voice note is 10 points, a text 4 and a heart 2, up to 20 points a day. Papá's messages, listens, time, silence and visits don't move it, and it never flies backwards. A trip is 100 points, and each landing unlocks a hidden gift coupon ("VALE POR: Ir al cine juntos"), at most one per Monday–Sunday week. Coupons are tagged "con Papá" or "con la abuela" and common, special or rare. They only go away when Papá removes one from the phone app.

The tuning lives in `BOND` at the top of `relay/src/bond.js`. `relay/test/bond.test.js` simulates a year of habits, so you can retune and check in seconds.

## Chispa: child safety

- **Strict system prompt:** Spanish, short answers for a young child, never asks for or repeats personal information, and sends anything about danger, health, adult topics or difficult feelings to a trusted adult. Answers are spoken, so no markdown or emoji.
- **Two safety checks** with Llama Guard: on the question before it reaches the model, and on the answer before it's spoken. If a check fails or can't run, he hears a gentle redirect (fail closed).
- **Parent controls** in the phone app: kill switch, questions per day (default 20), allowed hours (default 07:00–20:00), and the AI's name.
- **A log** of every question and answer, readable in the app.
- **Push-to-talk only:** the microphone is on only while the button is held.
- Papá's own device is never limited, so he can test Chispa himself.

Models are set at the top of `relay/src/index.js`: Whisper for speech-to-text, Llama 3.3 70B for chat, Llama Guard 3 for safety and Aura 2 (Spanish) for speech, all on Workers AI. Setting the optional `ANTHROPIC_API_KEY` secret answers with Claude instead; check the provider's terms for products used by children before turning it on.

## Setup

You need Node 20+, Python 3, PlatformIO, and a Cloudflare account with a domain on it.

### 1. Deploy the relay

Set your domain in `relay/wrangler.toml` (`routes`) first. This repo's own deployment uses `latido.ponderly.co`.

```bash
cd relay
npm install
npx wrangler login
npx wrangler r2 bucket create latido-blobs
npm run tokens                      # prints three random tokens; keep them private
npx wrangler secret put TOKEN_PAPA  # paste each one when asked
npx wrangler secret put TOKEN_HIJO
npx wrangler secret put TOKEN_PHONE
# optional: answer with Claude instead of Llama
# npx wrangler secret put ANTHROPIC_API_KEY
npm run deploy
curl https://<your-domain>/         # -> "Latido relay is running."
```

Tokens live only in Wrangler secrets, in the git-ignored `firmware/include/config.h`, and in the phone's browser storage. Never commit them.

Voice notes stay in R2 for as long as the other device hasn't received them, however long it stays off. Once delivered, they're deleted 3 days later by the Durable Object's hourly alarm.

**Plan:** messaging fits the Workers Free plan, but `/ask` decodes audio and calls four models, which can go past the Free plan's CPU limit. If Chispa returns errors, switch to Workers Paid.

Logs: `npx wrangler tail`.

### 2. Set up the phone

Open `https://<your-domain>/app`, paste `TOKEN_PHONE` once (it's kept only in that browser), and add the page to the home screen.

### 3. Flash the devices

```bash
cd firmware
cp include/config.example.h include/config.h
# in config.h: set LATIDO_HOST, paste TOKEN_PAPA and TOKEN_HIJO,
# set LATIDO_PEER_NAME (the son's name shown on Papá's screen) and the time zones
pio run -e papa -t upload
pio run -e hijo -t upload
pio device monitor
```

`config.h` and `ca_roots.h` are git-ignored. On macOS the Core2 shows up as `/dev/cu.usbserial-*` or `/dev/cu.wchusbserial-*` (WCH CH9102; it may need the WCH driver).

| Env | For |
|---|---|
| `hijo` | the son's device (default) |
| `papa` | Papá's device |
| `papa-launcher` | Papá's device under [M5 Launcher](https://github.com/seprab/m5launcher): no self-update (install it from the SD card), and a tap on the power page returns to the Launcher |
| `native`, `native-launcher` | unit tests of the core on your computer |

**Turn on real TLS before handing a device over.** `config.example.h` starts with `LATIDO_TLS_INSECURE 1` so a first build comes up quickly, but that skips certificate checks. Generate the root bundle and switch it off:

```bash
curl -o /tmp/cacert.pem https://curl.se/ca/cacert.pem
python3 tools/make_ca_bundle.py /tmp/cacert.pem   # writes firmware/include/ca_roots.h
# then set LATIDO_TLS_INSECURE 0 in config.h and rebuild
```

**First boot** opens Wi-Fi setup on the device.

### 4. Publish a firmware update

```bash
cd firmware
# bump kFwVersion in src/main.cpp, then:
pio run -e hijo
npx wrangler r2 object put latido-blobs/fw/hijo.bin --file .pio/build/hijo/firmware.bin --remote
echo '{"version":"0.9.4"}' > /tmp/v.json
npx wrangler r2 object put latido-blobs/fw/hijo.json --file /tmp/v.json --remote
```

Do the same with `papa` for Papá's device. `papa-launcher` doesn't self-update.

## Tests and the simulator

```bash
./tools/test_all.sh        # fixtures and assets, firmware core (native + native-launcher), relay, simulator end-to-end
python3 tools/build.py     # regenerates PixelArt.h, the phone page bundle and the simulator
open simulator/dist/latido-simulator.html
```

- Run `python3 tools/build.py` after editing `shared/pixel-art.txt`, `relay/src/phone.html`, `relay/src/adpcm.js`, `relay/src/bond.js`, `relay/src/logic.js` or anything in `simulator/src/`.
- Run `python3 tools/gen_fixtures.py` after editing `shared/protocol-fixtures.json`.
- Protocol changes have to stay in sync in `firmware/lib/latido_core/src/Protocol.cpp`, `relay/src/logic.js` (`validateFrame`) and the fixtures.
- `tools/serial_log.py <port> logs/<role>.log` records a device's serial output without resetting it.

## Notes from the hardware

- Behind a phone hotspot, the ESP32 needs Wi-Fi power save off while the screen is on, and TLS handshakes are capped at 15 s so one stalled request can't block the network task.
- The relay WebSocket runs on its own FreeRTOS task (`socketTask` in `main.cpp`); frames cross to the main loop through queues.
- Volume and microphone levels in `main.cpp` are starting points; check them in a real room.

## Art

All sprites in `shared/pixel-art.txt` are original. No copyrighted characters.
