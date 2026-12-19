# Latido

A pair of M5Stack Core2 devices with a retro game-console look, so a dad in Montréal and his son in Bogotá can send each other **voice notes**, and his son can ask **Chispa**, an original pixel robot, questions out loud.

```
 Core2 (Papá, Montréal)                          Core2 (hijo, Bogotá)
        │  wss + https                                  │
        └──────────►  latido.ponderly.co  ◄─────────────┘
                 Cloudflare Worker + Durable Object (relay, queue, presence)
                 R2 (voice notes, firmware)   Workers AI (Chispa)
                              ▲
                              │  latido.ponderly.co/app
                       Papá's phone (record, type-to-speech, AI controls, Wi-Fi)
```

## What it does

- **Voice notes.** Hold the big pink button, talk (up to 30 s), release to send. A live waveform shows while recording. Status under the button: *Enviando… → Enviado → Entregado → ¡Lo escuchó!*
- **Receiving.** A "¡NUEVO MENSAJE!" banner drops in with sparks, a heartbeat vibration and a chiptune jingle. Tap to listen. Notes download in the background, so playback starts instantly.
- **Inbox (A).** The last 16 notes, with "hace 5 min" times and unread dots.
- **Live calls (B).** Press B to ring the other device (or your phone). Once connected it's a live walkie-talkie: hold the big button to talk, release to listen. See "Live calls" below. Hearts can still be sent from the phone app.
- **Chispa (C).** Hold to ask a question out loud; Chispa thinks (scanning eyes, antenna sparks), then answers out loud with the text in a speech bubble.
- **The rocket.** A little pixel rocket flies between Montréal and Bogotá at the bottom of the home screen. Every message he sends pushes it forward (yours don't); it never moves on its own. Each landing unlocks a hidden gift coupon ("VALE POR: Ir al cine juntos"), at most one a week, revealed with a gift box that shakes and bursts open. He keeps coupons in his wallet (tap the rocket) and taps "Usar" to redeem one; you accept or answer "Ahora no" from your phone, which puts it back in his wallet with your reason. See "The rocket" below.
- **Bedtime** (20:30–06:30 in Bogotá): no sound, no vibration, no takeover, just a badge. Chispa is asleep.
- **Offline.** Everything waits on the device and at the relay, and arrives in order later.
- **Wi-Fi without a computer.** Pick a network and type the password on the device, or send it from your phone.
- **Over-the-air updates.** Publish new firmware from Montréal; both devices install it within 6 hours.

## Live calls

**What's possible on this hardware:** the Core2's microphone and speaker share the same I2S clock pin (GPIO0), so the device can't record and play at the same moment. A phone-style full-duplex call isn't possible, and without echo cancellation the speaker would feed straight into the mic anyway. So calls are a **live walkie-talkie**: you ring each other, and once connected, whoever holds the button talks while the other hears it live.

**How it works:** audio is cut into 40 ms chunks (16 kHz, ADPCM, about 66 kbit/s) and sent over the same Cloudflare WebSocket the devices already keep open: no new server and no router setup. The relay gives "the floor" to one side at a time and only forwards audio from whoever holds it. The listener starts playing after ~160 ms of buffered audio, which smooths over Wi-Fi hiccups. Expect roughly a quarter to half a second of delay between Montréal and Bogotá.

**Details:**
- Your Core2 and the phone app's **Llamar** tab ring together; whichever you answer takes the call.
- At bedtime his device automatically declines ("está durmiendo"). While he's recording or asking Chispa, it declines as busy.
- Ringing stops after 30 seconds ("no contestó, déjale un mensaje"); one push-to-talk is capped at 60 s, a call at 45 minutes.
- If either side loses Wi-Fi, the other sees "Se cortó la llamada".

**Cost:** each chunk is a WebSocket message to the Durable Object. At 25 chunks per second, a 10-minute call is up to 15,000 messages, which Cloudflare bills at a 20:1 ratio for WebSockets (about 750 requests): small, but worth knowing if calls get long and frequent.

## The rocket

Coupons come only from his messages: every voice note (10 points), text (4) or heart (2) he sends pushes the rocket forward by its points, up to 20 points a day. Your messages and listens (on either side) don't move it, and neither do time alone, silence or visits. A trip is 100 points, and there is at most one coupon per Monday-Sunday week (Bogotá): a rocket that lands when this week's coupon is taken waits on the pad until Monday. It never flies backwards, and coupons only go away if you remove one yourself. More contact means more frequent gifts:

| Over a year | A gift about every |
|---|---|
| Two voice notes from him every day | week (the maximum) |
| One voice note from him every day | 1.4 weeks |
| 3 days a week | 1.7 weeks |
| 2 days a week | 2.6 weeks |
| One voice note from him a week | 10 weeks |
| Silence | never |

Only his side counts (the table assumes two of his notes on the active days). Hearts alone can't carry it (one counts per day). The fuel bar is just a "how much you've talked lately" meter: it fills with the same points and fades over time. From the phone app's **Cohete** tab you can:

- Switch modes: **Visita** while you're together (the rocket and the fuel meter stay put) or **Pausa** for weeks he can't use the device (everything freezes).
- See the next gift before he does (and change it), so you can plan with his grandmother.
- Answer his requests with **Aceptar** or **Ahora no** plus a reason.
- Remove a coupon with **Quitar** (it disappears from both devices, even one that's offline, the next time it connects). The rocket doesn't move back.
- Edit the pool: 76 starter coupons, mostly quality time, each tagged "con Papá" or "con la abuela" and common / special / rare.

The numbers live in `BOND` at the top of `relay/src/bond.js`; `relay/test/bond.test.js` simulates a year of habits, so you can retune and check in seconds.

## Chispa: how the child safety works

- **Strict system prompt:** Spanish, short answers for an 8-year-old, never asks for or repeats personal information, and gently sends anything about danger, health, adult topics or difficult feelings to his mom, dad or another trusted adult. Answers are spoken, so no markdown or emoji.
- **Two safety checks** with Llama Guard: the question before it reaches the model, and the answer before it's spoken. If either check fails or can't run, he hears a gentle redirect instead (fail closed).
- **Your controls** in the phone app: on/off kill switch (his device updates within a second), questions per day (default 20), allowed hours (default 07:00–20:00 Bogotá time), and the AI's name.
- **A log** of every question and answer you can read in the app. Tell him it exists, and agree with his mom on how the device gets used.
- **Push-to-talk only**: the microphone is never on unless the button is held.
- Your own Core2 is never limited, so you can test Chispa yourself.

The chat model defaults to Llama 3.1 8B on Workers AI. To use Claude instead, set `ANTHROPIC_API_KEY` (see below), and check the provider's terms for products used by children before turning it on.

## 1. Deploy the relay (about 15 minutes)

You need Node 20+ and your Cloudflare account (ponderly.co is already there).

```bash
cd relay
npm install
npx wrangler login
npx wrangler r2 bucket create latido-blobs
npm run tokens                      # prints three random tokens; keep them safe
npx wrangler secret put TOKEN_PAPA  # paste each one when asked
npx wrangler secret put TOKEN_HIJO
npx wrangler secret put TOKEN_PHONE
# optional: answer with Claude instead of Llama
# npx wrangler secret put ANTHROPIC_API_KEY
npm run deploy
curl https://latido.ponderly.co/    # -> "Latido relay is running."
```

**Plan:** messaging fits the Workers Free plan, but `/ask` decodes audio and calls four models, which can exceed the Free plan's 10 ms CPU limit per request. If Chispa returns errors, switch to Workers Paid ($5/month). Workers AI usage for a child's questions should stay small; check the Workers AI pricing page.

**Auto-delete old notes:** in the Cloudflare dashboard, open the `latido-blobs` bucket → Settings → Object lifecycle rules, and delete objects with prefix `voice/` after 30 days.

## 2. Your phone

Open `https://latido.ponderly.co/app` on your iPhone, paste `TOKEN_PHONE` once, and use Share → Add to Home Screen. Tabs:

- **Voz:** hold to record, listen, send; or send a heart.
- **Llamar:** call his device, or answer when he calls; hold to talk. Keep the page open to hear him ring.
- **Buzón:** his voice notes, hearts and texts from the last days (a number on the tab when there are new ones); listening here tells his device you heard it, like your Core2 does, and your Core2 (firmware 0.9.3+) stops showing it as new.
- **IA:** kill switch, name, daily limit, hours, and the question log.
- **Cohete:** rocket status, visit/pause, his coupon requests, next gift, the gift pool.
- **Wi-Fi:** send a network to his device.

While the app is open on screen, his device shows you online (the dot next to PAPÁ), even with your Core2 off; once you close it or switch away, he sees you offline with your last-seen time.

## 3. Flash the devices

```bash
cd firmware
cp include/config.example.h include/config.h   # paste TOKEN_PAPA / TOKEN_HIJO, set his name
pio run -e papa -t upload
pio run -e hijo -t upload
pio device monitor
```

**First boot** opens Wi-Fi setup: pick a network, type the password on the screen. It remembers up to 8 networks and joins the strongest one in range, so set up his mom's, his grandparents' and his aunts' houses while you're in Bogotá. Later: hold buttons A and C for 3 seconds, or send a network from the phone app.

## 4. Publish an update (from anywhere)

```bash
cd firmware
# bump kFwVersion in src/main.cpp, then:
pio run -e hijo
npx wrangler r2 object put latido-blobs/fw/hijo.bin --file .pio/build/hijo/firmware.bin --remote
echo '{"version":"0.9.1"}' > /tmp/v.json
npx wrangler r2 object put latido-blobs/fw/hijo.json --file /tmp/v.json --remote
```

The device checks a minute after boot and every 6 hours, shows "ACTUALIZANDO", installs and restarts.

## 5. Tests and the simulator

```bash
./tools/test_all.sh                       # 47 firmware + 58 relay tests + simulator end-to-end
python3 tools/build.py                    # regenerates pixel art, phone page and simulator
open simulator/dist/latido-simulator.html
```

`tools/build.py` must run after editing `shared/pixel-art.txt`, `relay/src/phone.html`, `relay/src/adpcm.js` or anything in `simulator/src/`.

## Project layout

| Path | What it is |
|---|---|
| `firmware/lib/latido_core/` | All device behavior as pure, tested C++: protocol, app state machine, ADPCM codec, keyboard, animation math. |
| `firmware/src/` | Core2 glue: `main.cpp` (audio, network task, Wi-Fi, updates), `Renderer.cpp` (pixel scenes), `PixelArt.h` (generated). |
| `relay/src/` | Cloudflare Worker: `logic.js` (relay + AI policy, pure), `bond.js` (rocket + coupons, pure), `adpcm.js`, `index.js` (endpoints, hourly alarm), `phone.html` (phone app). |
| `shared/` | Protocol fixtures, ADPCM golden vector, and the pixel art (palette, sprites, font). |
| `simulator/` | Browser simulator running the real relay logic, codec and art. |

## Before you give it to him

- **Turn on real TLS:** `curl -o /tmp/cacert.pem https://curl.se/ca/cacert.pem && python3 tools/make_ca_bundle.py /tmp/cacert.pem`, then set `LATIDO_TLS_INSECURE 0`.
- **Test Chispa from your own device for a few days** and read the log in the app.
- **Check volume and microphone level** in a real room; `M5.Speaker.setVolume(140)` and the `/ 6000.f` level scale in `main.cpp` are starting points.

## Not verified yet

The core logic, relay, phone page script and simulator are tested. `main.cpp` and `Renderer.cpp` were only syntax-checked against stub headers, because the M5Unified, WebSockets and ESP8266Audio libraries weren't available where this was written. Expect a round of fixes on the first real build, most likely in:

- `M5.Mic` chunked recording and switching between microphone and speaker (they share the I2S bus on the Core2), which calls do on every push-to-talk
- Call playback through `M5.Speaker.playRaw` queuing on channel 2, and the jitter-buffer size (`kRxPrime` in `main.cpp`)
- MP3 playback through ESP8266Audio while the screen animates (frame rate drops to ~8 fps during answers to avoid stutter)
- `WebSocketsClient::beginSSL` / `setExtraHeaders` order, and `HTTPClient` header collection
- The exact output shapes of Whisper, Llama Guard and MeloTTS on Workers AI (the Worker accepts the common variants)
