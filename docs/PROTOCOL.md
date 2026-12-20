# Latido protocol v1

## WebSocket frames

Every frame is one flat JSON object (no nested objects or arrays, integers only) sent as a WebSocket text message on `wss://latido.ponderly.co/ws`. Golden examples live in `shared/protocol-fixtures.json`; the firmware and relay test suites both check against them.

| `t` | direction | fields |
|---|---|---|
| `msg` | device ↔ device via relay | `id`, `from`, `to`, `kind`, plus `lvl` (heart 1–3), `txt` (text, ≤160 bytes) or `blob` + `ms` + optional `src: "tts"` (voice), `ts` (set by relay) |
| `ack` | both ways | `id`, `state`: `relayed` (relay stored it) → `delivered` (device has it) → `seen` (opened/played). A `seen` ack whose `from` is the receiving device's own role (relay → Papá's Core2) means Papá already heard that message in the phone app: the Core2 stops showing it as new and sends nothing back (firmware 0.9.3+; older firmware ignores it) |
| `presence` | relay → device | `role`, `online`, optional `seen` (last-seen Unix time). Papá is online while his Core2 or the phone app (open on screen) is connected |
| `hello` | device → relay | `from`, optional `fw` |
| `cfg` | relay → device | `ai` (AI on/off), optional `ai_name`, optional `bond` (rocket on/off) |
| `wifi` | relay → device | `ssid` (≤32 bytes), `pass` (≤64 bytes) |
| `bond` | relay → device | the shared rocket: `fuel` (0–100), `pos` (0–1000 of the current trip), `trips`, `gifts`, `waiting` (landed, opens Monday), `mode` (`normal`, `visit`, `paused`) |
| `coupon` | relay → his device | `id`, `title` (≤64 bytes), `tag` (`papa`, `abuela`), `tier` (`common`, `special`, `rare`), `state` (`new`, `wallet`, `pending`, `used`), optional `note` (Papá's "not now" reason) |
| `redeem` | his device → relay | `id` of a coupon he wants to use |
| `call` | both ways | `id`, `action`, optional `from`, optional `reason` (≤24 bytes). Actions: `ring`, `accept`, `decline`, `end` (devices); `talk`, `listen` (ask for / give back the floor); `floor_ok`, `floor_busy`, `taken`, `offline`, `busy` (from the relay) |

Voice messages can't be sent over the socket: a device or the phone uploads the audio to `POST /voice`, and the relay creates the `msg`. That way a device can never point the other one at audio it didn't upload.

**Live call audio** travels as binary WebSocket frames: `'V'`, flags, seq (u16 LE), predictor (i16 LE), index (u8), 0, sample count (u16 LE), then 4-bit IMA ADPCM codes. Each chunk is 40 ms (640 samples at 16 kHz, 330 bytes) and carries the codec state it starts from, so chunks join without clicks. The relay forwards a chunk only from the side currently holding the floor. `shared/adpcm-golden.json` holds a golden chunk stream checked by the C++, JS and Python encoders.

Papá's phone app opens the same socket while the page is on screen, so his son's device shows Papá online (and "last seen" once the page is hidden or closed); it also carries calls when they're on. Listening to a note in the app sends his device the same `seen` ack as listening on the Core2 (`POST /inbox/<id>/seen`). Browsers can't set headers on a WebSocket, so it authenticates with the subprotocol list `["latido", TOKEN_PHONE]`; the relay answers with subprotocol `latido`.

The plain text frame `ping` is answered with `pong` by Cloudflare without waking the Durable Object.

## Audio format

Voice notes and AI questions are 16 kHz mono IMA ADPCM in a tiny container: `"LAD1"`, sample rate (u32 LE), sample count (u32 LE), then 4-bit codes, low nibble first. A 30-second note is about 240 KB. The C++, JavaScript and Python encoders are checked against `shared/adpcm-golden.json`.

## HTTP endpoints

All need `Authorization: Bearer <token>`.

| Endpoint | Who | What |
|---|---|---|
| `POST /voice` (`X-Id`, optional `X-Src: tts`) | devices, phone | upload a LAD1 note (0.3–60 s) |
| `GET /voice/<id>` | devices, phone | download a note |
| `POST /ask` | devices | LAD1 question (≤15 s) → MP3 answer; headers `X-Status`, `X-Question`, `X-Answer` (URL-encoded) |
| `POST /tts` `{text}` | phone | MP3 of the text, which the phone app converts to a LAD1 note |
| `POST /send` `{text}` or `{heart}` | phone | text or heart message |
| `POST /wifi` `{ssid, pass}` | phone | saved on his device next time it's online |
| `GET`/`POST /settings` | phone | AI on/off, name, daily limit, allowed hours |
| `GET /ai/log` | phone | last 200 questions and answers |
| `GET /status` | everyone | presence, queues, firmware versions, AI questions today |
| `GET /fw/<role>.json`, `.bin` | that device | over-the-air updates |
| `GET /bond` | phone | rocket status, ETA, next gift preview, his coupons, pending requests |
| `POST /bond` `{mode}` or `{enabled}` | phone | normal / visit / paused; turn the feature on or off |
| `POST /bond/reroll` | phone | pick a different next gift |
| `POST /coupons/<id>` `{accept, note}` | phone | answer a redeem request: accept uses it, otherwise it returns to his wallet with the note |
| `GET`/`POST /pool`, `POST`/`DELETE /pool/<id>` | phone | edit the gift pool |

## Delivery guarantees

- A message stays queued at the relay until the recipient acks `delivered` or `seen`, so a device that was offline for days still gets everything, in order.
- Voice uploads are retried by the device every 5 s until the relay has them; heart and text frames every 10 s until `relayed`. The relay and devices de-duplicate by `id`.
- Acks, `wifi` and `cfg` frames for an offline device are queued and dropped once delivered.

## The rocket (relay/src/bond.js)

Only messages the son's device sends (from = `hijo`, decided by the relay from the device token) move the rocket: voice notes (+10), texts (+4) and hearts (+2, one counts a day), up to 20 points a day. Papá's messages (device or phone) and listens on either side don't count. A trip is 100 points; landing unlocks one coupon, at most one per Monday–Sunday week (Bogotá time), and a rocket that lands after that week's gift waits on the pad until Monday. Time, silence and visits never move it, it never moves backwards, and coupons are only removed by Papá. `fuel` is a display meter that fills with the same points and fades about 9 a day; visit mode holds it, pause freezes everything.

Simulated over a year: two of his notes a day gives the weekly gift; one a day, one every ~1.4 weeks; 3 days a week, ~1.7 weeks; 2 days, ~2.6 weeks; one note a week, ~10 weeks; silence, never.

## Live calls

A call connects two sides: `papa` (his Core2 and/or his phone app, which ring together; whichever answers takes it) and `hijo`. The Core2's microphone and speaker share an I2S clock pin, so a device can't record and play at the same time: calls are half-duplex, like a live walkie-talkie. Pressing the button sends `talk`; the relay replies `floor_ok` (or `floor_busy` if the other side is talking) and tells the other side `talk`; releasing sends `listen`. Audio recorded before `floor_ok` arrives is held on the device (up to 1 s) and sent on grant. The receiver starts playing after ~160 ms of buffered audio.

Rules on the devices: ringing gives up after 30 s (`end` with reason `timeout`); a single push-to-talk is capped at 60 s; a call at 45 min. At bedtime his device declines with reason `sleep`; while recording, asking Chispa or in another call it declines with `busy`. A dropped connection ends the call for the other side (`end`, reason `dropped`).
