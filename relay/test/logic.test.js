// Run with: npm test
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { chatText, cleanForSpeech, decode, joinSpeech, MemoryStore, NEURONS, parseGuard, RelayCore, runAsk, splitForSpeech, SPOKEN } from "../src/logic.js";
import { adpcmDecode, adpcmEncode, adpcmInfo, pcmToWav, toVoicePcm } from "../src/adpcm.js";

const shared = (f) => JSON.parse(readFileSync(fileURLToPath(new URL(`../../shared/${f}`, import.meta.url)), "utf8"));
const fixtures = shared("protocol-fixtures.json");
const golden = shared("adpcm-golden.json");

function setup({ startMs = Date.UTC(2026, 10, 20, 15, 0) } = {}) {  // 10:00 in Bogotá
  const online = { papa: false, hijo: false, phone: false };
  const inbox = { papa: [], hijo: [], phone: [] };
  const transport = {
    send(role, text) {
      if (!online[role]) return false;
      inbox[role].push(text === "pong" ? text : JSON.parse(text));
      return true;
    },
    isOnline: (role) => online[role],
  };
  let t = startMs, n = 0;
  const relay = new RelayCore({ store: new MemoryStore(), transport, now: () => t, makeId: () => `phone${++n}` });
  const plug = async (role) => { online[role] = true; await relay.connect(role); };
  const unplug = async (role) => { online[role] = false; await relay.disconnect(role); };
  return { relay, inbox, plug, unplug, advance: (ms) => (t += ms) };
}

const heart = (id) => JSON.stringify({ v: 1, t: "msg", id, from: "papa", to: "hijo", kind: "heart", lvl: 1 });
const msgs = (list) => list.filter((f) => f.t === "msg");
const ofType = (list, t) => list.filter((f) => f.t === t);

// ---------------------------------------------------------------- protocol & codec

test("valid fixtures decode (same list the firmware tests use)", () => {
  for (const f of fixtures.valid) assert.equal(decode(f.frame).error, undefined, f.name);
});

test("invalid fixtures are rejected", () => {
  for (const f of fixtures.invalid) assert.ok(decode(f.frame).error, f.name);
});

test("ADPCM encoder matches the golden bytes shared with the firmware", () => {
  const pcm = Array.from({ length: golden.samples }, (_, i) => ((i * 37) % 512 - 256) * 60 + ((i * 7919) % 2001 - 1000));
  assert.equal(Buffer.from(adpcmEncode(pcm)).toString("hex"), golden.hex);
});

test("ADPCM roundtrip, WAV wrapping and resampling", () => {
  const pcm = Int16Array.from({ length: 16000 }, (_, i) => Math.round(9000 * Math.sin(i * 0.05)));
  const enc = adpcmEncode(pcm);
  assert.equal(enc.length, 12 + 8000);
  assert.equal(adpcmInfo(enc).ms, 1000);
  const { rate, pcm: dec } = adpcmDecode(enc);
  assert.equal(rate, 16000);
  let err = 0;
  for (let i = 200; i < pcm.length; i++) err += Math.abs(pcm[i] - dec[i]);
  assert.ok(err / (pcm.length - 200) < 400);
  const wav = pcmToWav(dec, rate);
  assert.equal(new TextDecoder().decode(wav.slice(0, 4)), "RIFF");
  assert.equal(wav.length, 44 + 32000);
  assert.equal(toVoicePcm(new Float32Array(48000), 48000).length, 16000);
  assert.equal(adpcmDecode(new Uint8Array([1, 2, 3])), null);
});

// ---------------------------------------------------------------- messaging

test("a heart to an online peer arrives at once and the sender gets 'relayed'", async () => {
  const { relay, inbox, plug } = setup();
  await plug("papa");
  await plug("hijo");
  await relay.receive("papa", heart("h1"));
  assert.equal(msgs(inbox.hijo).length, 1);
  assert.ok(inbox.papa.some((f) => f.t === "ack" && f.id === "h1" && f.state === "relayed"));
});

test("an uploaded voice note becomes a message that waits for an offline son", async () => {
  const { relay, inbox, plug } = setup();
  await plug("papa");
  const r = await relay.voiceUploaded("papa", { id: "v1", ms: 4200 });
  assert.equal(r.pushed, false);
  await plug("hijo");
  const [m] = msgs(inbox.hijo);
  assert.equal(m.kind, "voice");
  assert.equal(m.blob, "v1");
  assert.equal(m.ms, 4200);
  assert.ok(inbox.papa.some((f) => f.t === "ack" && f.id === "v1" && f.state === "relayed"));
});

test("text-to-speech notes are marked as such", async () => {
  const { relay, inbox, plug } = setup();
  await plug("hijo");
  await relay.voiceUploaded("papa", { id: "t1", ms: 2500, tts: true });
  assert.equal(msgs(inbox.hijo)[0].src, "tts");
});

test("voice notes can't be announced over the socket without an upload", async () => {
  const { relay } = setup();
  const r = await relay.receive("papa", JSON.stringify({ v: 1, t: "msg", id: "x", from: "papa", to: "hijo", kind: "voice", blob: "someone-else", ms: 1000 }));
  assert.ok(r.error);
});

test("unacked messages are redelivered, acked ones are not", async () => {
  const { relay, inbox, plug, unplug } = setup();
  await plug("papa");
  await plug("hijo");
  await relay.receive("papa", heart("a"));
  await relay.receive("papa", heart("b"));
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "ack", id: "a", state: "delivered" }));
  await unplug("hijo");
  inbox.hijo.length = 0;
  await plug("hijo");
  assert.deepEqual(msgs(inbox.hijo).map((f) => f.id), ["b"]);
});

test("'seen' reaches Papá even if he was offline, exactly once", async () => {
  const { relay, inbox, plug, unplug } = setup();
  await plug("papa");
  await plug("hijo");
  await relay.voiceUploaded("papa", { id: "x", ms: 1000 });
  await unplug("papa");
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "ack", id: "x", state: "seen" }));
  inbox.papa.length = 0;
  await plug("papa");
  assert.equal(ofType(inbox.papa, "ack").filter((a) => a.id === "x" && a.state === "seen").length, 1);
  await unplug("papa");
  inbox.papa.length = 0;
  await plug("papa");
  assert.equal(ofType(inbox.papa, "ack").length, 0);
});

test("the relay overrides from/to so a device can't impersonate the other", async () => {
  const { relay, inbox, plug } = setup();
  await plug("papa");
  await plug("hijo");
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "msg", id: "spoof", from: "papa", to: "hijo", kind: "heart", lvl: 1 }));
  assert.equal(msgs(inbox.hijo).length, 0);
  assert.equal(msgs(inbox.papa)[0].from, "hijo");
});

test("presence and AI config are sent on connect", async () => {
  const { relay, inbox, plug, unplug, advance } = setup();
  await plug("hijo");
  assert.deepEqual(ofType(inbox.hijo, "cfg")[0], { v: 1, t: "cfg", ai: true, ai_name: "Chispa", bond: true });
  await plug("papa");
  assert.ok(inbox.hijo.some((f) => f.t === "presence" && f.role === "papa" && f.online));
  advance(60_000);
  await unplug("papa");
  assert.equal(inbox.hijo.at(-1).online, false);
});

test("the open web page shows Papá online on his device", async () => {
  const { relay, inbox, plug, unplug, advance } = setup();
  const papaPresence = () => ofType(inbox.hijo, "presence").filter((f) => f.role === "papa");
  await plug("hijo");
  assert.equal(papaPresence().at(-1).online, false, "nobody on Papá's side yet");
  await plug("phone");
  assert.equal(papaPresence().at(-1).online, true, "page opened: online");
  assert.deepEqual([(await relay.status()).papa.online, (await relay.status()).papa.app_open], [true, true]);

  // His device reconnecting while the page is open still sees Papá online.
  await unplug("hijo"); inbox.hijo.length = 0; await plug("hijo");
  assert.equal(papaPresence().at(-1).online, true);

  // The Core2 coming and going while the page is open doesn't flip him offline.
  await plug("papa");
  advance(30_000);
  await unplug("papa");
  assert.equal(papaPresence().at(-1).online, true, "page still open");

  // Closing the page: offline, with a last-seen time.
  advance(30_000);
  await unplug("phone");
  const off = papaPresence().at(-1);
  assert.equal(off.online, false);
  assert.equal(off.seen, Math.floor(relay.now() / 1000));
  assert.equal((await relay.status()).papa.last_seen, off.seen);

  // Page closes while the Core2 is still on: stays online until the Core2 goes too.
  await plug("phone"); await plug("papa");
  const n = papaPresence().length;
  await unplug("phone");
  assert.equal(papaPresence().length, n, "no offline frame while the Core2 is connected");
  await unplug("papa");
  assert.equal(papaPresence().at(-1).online, false);
});

test("the phone socket answers ping and still rejects non-call frames", async () => {
  const { relay, inbox, plug } = setup();
  await plug("phone");
  assert.deepEqual(await relay.receive("phone", "ping"), { ok: true });
  assert.equal(inbox.phone.at(-1), "pong");
  assert.ok((await relay.receive("phone", heart("x1"))).error);
});

test("listening on the web page tells his device, like listening on the Core2", async () => {
  const { relay, inbox, plug, unplug } = setup();
  await plug("hijo"); await plug("papa");
  await relay.voiceUploaded("hijo", { id: "n1", ms: 3000 });
  await relay.voiceUploaded("hijo", { id: "n2", ms: 3000 });
  // From the Core2:
  await relay.receive("papa", JSON.stringify({ v: 1, t: "ack", id: "n1", from: "papa", to: "hijo", state: "seen" }));
  const fromDevice = ofType(inbox.hijo, "ack").find((f) => f.id === "n1" && f.state === "seen");
  // From the web page (POST /inbox/n2/seen):
  assert.deepEqual(await relay.phoneSeen("n2"), { ok: true });
  const fromWeb = ofType(inbox.hijo, "ack").find((f) => f.id === "n2" && f.state === "seen");
  assert.deepEqual({ ...fromWeb, id: "n1" }, fromDevice, "same frame either way");
  assert.equal((await relay.phoneInbox()).find((e) => e.id === "n2").heard, true);

  // His device offline: the ack waits and arrives when he's back.
  await relay.voiceUploaded("hijo", { id: "n3", ms: 3000 });
  await unplug("hijo"); inbox.hijo.length = 0;
  await relay.phoneSeen("n3");
  await plug("hijo");
  assert.ok(ofType(inbox.hijo, "ack").some((f) => f.id === "n3" && f.state === "seen"));
});

test("listening on the web page marks it heard on Papá's Core2 too", async () => {
  const { relay, inbox, plug } = setup();
  await plug("hijo");
  await relay.voiceUploaded("hijo", { id: "n1", ms: 3000 });  // Core2 off
  await relay.phoneSeen("n1");
  await plug("papa");
  const order = inbox.papa.filter((f) => f.id === "n1").map((f) => `${f.t}:${f.state || f.kind}`);
  assert.deepEqual(order, ["msg:voice", "ack:seen"], "the message first, then that it was heard");
  const heard = inbox.papa.find((f) => f.t === "ack" && f.id === "n1");
  assert.deepEqual(heard, { v: 1, t: "ack", id: "n1", state: "seen", from: "papa", to: "papa" });
  assert.equal(decode(JSON.stringify(heard)).error, undefined, "a valid frame");

  // Core2 on: told right away; nothing stays queued.
  await relay.voiceUploaded("hijo", { id: "n2", ms: 3000 });
  inbox.papa.length = 0;
  await relay.phoneSeen("n2");
  assert.ok(inbox.papa.some((f) => f.t === "ack" && f.id === "n2" && f.to === "papa"));
  assert.equal((await relay.store.list("q:papa:ack.")).length, 0);
});

test("phone: text and hearts; bad input rejected", async () => {
  const { relay, inbox, plug } = setup();
  await plug("hijo");
  assert.equal((await relay.phoneSend({ text: "¿Cómo te fue?" })).kind, "text");
  assert.equal((await relay.phoneSend({ heart: 3 })).kind, "heart");
  assert.ok((await relay.phoneSend({})).error);
  assert.ok((await relay.phoneSend({ text: "ñ".repeat(81) })).error);
  assert.ok(msgs(inbox.hijo).every((f) => f.from === "papa"));
});

test("phone Buzón: his messages listed, listening there tells his device (the rocket moves only on his sends)", async () => {
  const { relay, inbox, plug, advance } = setup();
  await plug("hijo");
  await relay.voiceUploaded("hijo", { id: "v1", ms: 4200 });
  await relay.receive("hijo", heart("h1").replace('"from":"papa","to":"hijo"', '"from":"hijo","to":"papa"'));
  await relay.voiceUploaded("papa", { id: "mine", ms: 2000 });  // Papá's own notes don't show up
  let box = await relay.phoneInbox();
  assert.deepEqual(box.map((e) => [e.id, e.kind, e.heard]), [["h1", "heart", false], ["v1", "voice", false]]);
  assert.equal(box[1].blob, "v1");
  assert.equal(box[1].ms, 4200);

  advance(20 * 3600e3);  // next day in Bogotá: today's points cap is already used up
  const fuel = (await relay.bondStatus()).fuel;
  assert.ok((await relay.phoneSeen("v1")).ok);
  assert.equal((await relay.phoneInbox())[1].heard, true);
  const seen = inbox.hijo.filter((f) => f.t === "ack" && f.id === "v1" && f.state === "seen");
  assert.equal(seen.length, 1, "his device shows it was heard");
  const after = (await relay.bondStatus()).fuel;
  assert.equal(after, fuel, "listening doesn't move the rocket");
  await plug("papa");
  await relay.receive("papa", JSON.stringify({ v: 1, t: "ack", id: "v1", state: "seen", from: "papa", to: "hijo" }));
  assert.equal((await relay.bondStatus()).fuel, after, "the device hearing it later doesn't count either");
  assert.ok((await relay.phoneSeen("nope")).error);

  // The audio goes 3 days after Papá's device received it; so does the entry.
  advance(73 * 3600e3);
  assert.deepEqual(await relay.expiredBlobs(), ["v1"]);
  box = await relay.phoneInbox();
  assert.deepEqual(box.map((e) => e.id), ["h1"], "the heart stays: his device hasn't received it");
  advance(60 * 86400e3);
  await relay.expiredBlobs();
  assert.deepEqual((await relay.phoneInbox()).map((e) => e.id), ["h1"], "still there weeks later");
  await relay.receive("papa", JSON.stringify({ v: 1, t: "ack", id: "h1", state: "delivered", from: "papa", to: "hijo" }));
  advance(71 * 3600e3);
  await relay.expiredBlobs();
  assert.deepEqual((await relay.phoneInbox()).map((e) => e.id), ["h1"]);
  advance(3600e3);
  await relay.expiredBlobs();
  assert.deepEqual((await relay.phoneInbox()).map((e) => e.id), [], "gone 3 days after it was received");
});

test("Wi-Fi details pushed from the phone wait until the device is online", async () => {
  const { relay, inbox, plug } = setup();
  assert.equal((await relay.pushWifi({ ssid: "Casa Abuela", pass: "clave" })).delivered_now, false);
  assert.ok((await relay.pushWifi({ ssid: "" })).error);
  await plug("hijo");
  assert.deepEqual(ofType(inbox.hijo, "wifi"), [{ v: 1, t: "wifi", ssid: "Casa Abuela", pass: "clave" }]);
  inbox.hijo.length = 0;
  await plug("hijo");
  assert.equal(ofType(inbox.hijo, "wifi").length, 0);  // delivered once
});

// ---------------------------------------------------------------- AI policy

test("AI kill switch reaches both devices immediately", async () => {
  const { relay, inbox, plug } = setup();
  await plug("papa");
  await plug("hijo");
  await relay.setSettings({ ai_enabled: false });
  assert.equal(ofType(inbox.hijo, "cfg").at(-1).ai, false);
  assert.equal(ofType(inbox.papa, "cfg").at(-1).ai, false);
  assert.deepEqual(await relay.aiCheck("hijo"), { ok: false, reason: "off" });
  assert.equal((await relay.aiCheck("papa")).ok, true);  // you can still test on yours
});

test("AI daily limit counts per Bogotá day", async () => {
  const { relay, advance } = setup();
  await relay.setSettings({ daily_limit: 2 });
  assert.equal((await relay.aiCheck("hijo")).ok, true);
  assert.equal((await relay.aiCheck("hijo")).ok, true);
  assert.deepEqual(await relay.aiCheck("hijo"), { ok: false, reason: "limit" });
  advance(24 * 3600_000);
  assert.equal((await relay.aiCheck("hijo")).ok, true);
});

test("AI only answers inside allowed hours (his local time)", async () => {
  const late = setup({ startMs: Date.UTC(2026, 10, 21, 2, 0) });  // 21:00 in Bogotá
  assert.deepEqual(await late.relay.aiCheck("hijo"), { ok: false, reason: "hours" });
  const early = setup({ startMs: Date.UTC(2026, 10, 20, 11, 30) });  // 06:30
  assert.deepEqual(await early.relay.aiCheck("hijo"), { ok: false, reason: "hours" });
});

test("settings are validated", async () => {
  const { relay } = setup();
  assert.ok((await relay.setSettings({ ai_name: "" })).error);
  assert.ok((await relay.setSettings({ daily_limit: 9999 })).error);
  assert.equal((await relay.setSettings({ ai_name: "Robi" })).settings.ai_name, "Robi");
});

test("AI log keeps the latest 200 entries", async () => {
  const { relay } = setup();
  for (let i = 0; i < 205; i++) await relay.aiLog({ q: `q${i}` });
  const log = await relay.getAiLog();
  assert.equal(log.length, 200);
  assert.equal(log[0].q, "q5");
});

// ---------------------------------------------------------------- ask pipeline (fake models)

function fakeDeps(over = {}) {
  const calls = [];
  return {
    calls,
    transcribe: async () => "¿Por qué el cielo es azul?",
    chat: async (system, q) => { calls.push({ system, q }); return "Porque la luz del sol se dispersa en el aire. ¡El azul rebota más! 🌈"; },
    guard: async () => ({ safe: true }),
    speak: async (t) => new TextEncoder().encode(`mp3:${t}`),
    ...over,
  };
}

test("ask: normal question gets a clean spoken answer", async () => {
  const deps = fakeDeps();
  const r = await runAsk(deps, { wav: new Uint8Array(), name: "Chispa" });
  assert.equal(r.status, "ok");
  assert.equal(r.question, "¿Por qué el cielo es azul?");
  assert.ok(!r.answer.includes("🌈"));
  assert.ok(new TextDecoder().decode(r.audio).startsWith("mp3:Porque"));
  assert.match(deps.calls[0].system, /8 años/);
  assert.match(deps.calls[0].system, /Chispa/);
});

test("ask: unsafe question never reaches the chat model", async () => {
  const deps = fakeDeps({ guard: async (q, a) => ({ safe: a !== undefined }) });
  const r = await runAsk(deps, { wav: null, name: "Chispa" });
  assert.equal(r.status, "redirect");
  assert.equal(r.answer, SPOKEN.redirect);
  assert.equal(deps.calls.length, 0);
});

test("ask: unsafe answer is replaced", async () => {
  const deps = fakeDeps({ guard: async (q, a) => ({ safe: a === undefined }) });
  const r = await runAsk(deps, { wav: null, name: "Chispa" });
  assert.equal(r.status, "redirect");
  assert.equal(r.answer, SPOKEN.redirect);
});

test("ask: fails closed when the safety check breaks", async () => {
  const deps = fakeDeps({ guard: async () => { throw new Error("model down"); } });
  const r = await runAsk(deps, { wav: null, name: "Chispa" });
  assert.equal(r.status, "error");
  assert.equal(r.answer, SPOKEN.error);
  assert.equal(deps.calls.length, 0);
});

test("ask: speech is made while the answer is checked, and kept only if it passes", async () => {
  const order = [];
  let release;
  const gate = new Promise((r) => { release = r; });
  const deps = fakeDeps({
    guard: async (q, a) => { if (a === undefined) return { safe: true }; order.push("guard start"); await gate; order.push("guard done"); return { safe: true }; },
    speak: async (t) => { order.push("speak"); return new TextEncoder().encode(`mp3:${t}`); },
  });
  const pending = runAsk(deps, { wav: null, name: "Chispa" });
  await new Promise((r) => setTimeout(r, 5));
  assert.deepEqual(order, ["speak", "guard start"], "speech starts before the check finishes");
  release();
  const r = await pending;
  assert.equal(r.status, "ok");
  assert.ok(new TextDecoder().decode(r.audio).startsWith("mp3:Porque"));
  assert.equal(order.filter((x) => x === "speak").length, 1, "spoken once");
});

test("ask: an unsafe answer's early speech is thrown away", async () => {
  const spoken = [];
  const deps = fakeDeps({
    guard: async (q, a) => ({ safe: a === undefined }),
    speak: async (t) => { spoken.push(t); return new TextEncoder().encode(`mp3:${t}`); },
  });
  const r = await runAsk(deps, { wav: null, name: "Chispa" });
  assert.equal(r.status, "redirect");
  assert.equal(new TextDecoder().decode(r.audio), `mp3:${SPOKEN.redirect}`);
  assert.equal(spoken.at(-1), SPOKEN.redirect);
});

test("ask: a broken answer check still fails closed", async () => {
  const deps = fakeDeps({
    guard: async (q, a) => { if (a !== undefined) throw new Error("guard down"); return { safe: true }; },
    speak: async (t) => new TextEncoder().encode(`mp3:${t}`),
  });
  const r = await runAsk(deps, { wav: null, name: "Chispa" });
  assert.equal(r.status, "error");
  assert.equal(new TextDecoder().decode(r.audio), `mp3:${SPOKEN.error}`);
});

test("ask: if the early speech fails the answer is an error", async () => {
  const deps = fakeDeps({ speak: async () => { throw new Error("tts down"); } });
  const r = await runAsk(deps, { wav: null, name: "Chispa" });
  assert.equal(r.status, "error");
  assert.equal(r.audio, null);
});

test("ask: silence or mumbling asks him to try again", async () => {
  const r = await runAsk(fakeDeps({ transcribe: async () => " . " }), { wav: null, name: "Chispa" });
  assert.equal(r.status, "unheard");
});

test("guard output parsing and speech cleanup", () => {
  assert.deepEqual(parseGuard({ response: { safe: false, categories: ["S1"] } }), { safe: false });
  assert.deepEqual(parseGuard({ response: "safe" }), { safe: true });
  assert.deepEqual(parseGuard("unsafe\nS10"), { safe: false });
  assert.throws(() => parseGuard({ response: 42 }));
  assert.equal(cleanForSpeech("**Hola** _amigo_ 🚀"), "Hola amigo");
  assert.ok(cleanForSpeech("Una frase. ".repeat(100)).length <= 600);
});

test("ping gets pong; garbage and forged acks rejected", async () => {
  const { relay, inbox, plug } = setup();
  await plug("hijo");
  await relay.receive("hijo", "ping");
  assert.equal(inbox.hijo.at(-1), "pong");
  assert.ok((await relay.receive("hijo", "not json")).error);
  assert.ok((await relay.receive("hijo", JSON.stringify({ v: 1, t: "ack", id: "a", state: "relayed" }))).error);
});

test("status reports queues, firmware and today's AI usage", async () => {
  const { relay, plug } = setup();
  await plug("papa");
  await relay.receive("papa", JSON.stringify({ v: 1, t: "hello", from: "papa", fw: "0.2.0" }));
  await relay.receive("papa", heart("q1"));
  await relay.aiCheck("hijo");
  const s = await relay.status();
  assert.equal(s.papa.fw, "0.2.0");
  assert.equal(s.hijo.queued, 1);
  assert.equal(s.ai_questions_today, 1);
});

test("chat output is read in both Workers AI shapes", () => {
  assert.equal(chatText({ response: "Hola" }), "Hola");
  assert.equal(chatText({ choices: [{ message: { role: "assistant", content: "El cielo es azul." } }] }), "El cielo es azul.");
  assert.equal(chatText("texto"), "texto");
  assert.equal(chatText({ choices: [] }), "");
  assert.equal(chatText(null), "");
  assert.deepEqual(parseGuard({ response: "\n\nsafe" }), { safe: true });
  assert.deepEqual(parseGuard({ choices: [{ message: { content: "unsafe\nS1" } }] }), { safe: false });
});

test("a failed ask step is logged", async () => {
  const lines = [];
  const deps = {
    transcribe: async () => "¿por qué el cielo es azul?",
    guard: async () => ({ safe: true }),
    chat: async () => "",
    speak: async () => new Uint8Array([1]),
    log: (m) => lines.push(m),
  };
  const r = await runAsk(deps, { wav: null, name: "Chispa" });
  assert.equal(r.status, "error");
  assert.ok(lines.some((l) => l.includes("chat") && l.includes("empty answer")));
});

test("spoken answers are converted from WAV to the device voice format", async () => {
  const { pcmToWav, wavToVoicePcm, adpcmEncode, adpcmInfo } = await import("../src/adpcm.js");
  const pcm = Int16Array.from({ length: 1600 }, (_, i) => Math.round(9000 * Math.sin(i / 5)));
  const same = wavToVoicePcm(pcmToWav(pcm, 16000));
  assert.deepEqual([...same.pcm], [...pcm]);
  const at24k = wavToVoicePcm(pcmToWav(Int16Array.from({ length: 2400 }, (_, i) => Math.round(9000 * Math.sin(i / 8))), 24000));
  assert.equal(at24k.pcm.length, 1600);  // 100 ms either way
  assert.equal(adpcmInfo(adpcmEncode(at24k.pcm)).ms, 100);
  assert.equal(wavToVoicePcm(new Uint8Array(10)), null);
  assert.equal(wavToVoicePcm(new TextEncoder().encode("{\"error\":\"nope\"}".padEnd(60))), null);
});

test("follow-up questions get the earlier turns of the same conversation", async () => {
  let t = Date.UTC(2026, 10, 20, 15);
  const core = new RelayCore({ store: new MemoryStore(), now: () => t, transport: { send() { return false; }, sendBinary() { return false; }, isOnline: () => false } });
  assert.deepEqual(await core.askHistory("hijo", "s1"), []);
  await core.rememberAsk("hijo", "s1", "¿Por qué el cielo es azul?", "Por la luz del sol.");
  await core.rememberAsk("hijo", "s1", "¿Y de noche?", "De noche no hay sol.");
  assert.deepEqual((await core.askHistory("hijo", "s1")).map((x) => x.q), ["¿Por qué el cielo es azul?", "¿Y de noche?"]);
  assert.deepEqual(await core.askHistory("hijo", "s2"), [], "another conversation starts fresh");
  assert.deepEqual(await core.askHistory("papa", "s1"), [], "per device");
  for (let i = 0; i < 6; i++) await core.rememberAsk("hijo", "s1", `q${i}`, `a${i}`);
  assert.equal((await core.askHistory("hijo", "s1")).length, 4, "only the last few turns");
  t += 16 * 60_000;
  assert.deepEqual(await core.askHistory("hijo", "s1"), [], "stale after 15 minutes");

  let seen = null;
  const deps = {
    transcribe: async () => "¿y por qué?",
    guard: async () => ({ safe: true }),
    chat: async (system, q, history) => { seen = history; return "Porque sí."; },
    speak: async () => new Uint8Array([1]),
  };
  const history = [{ q: "¿Por qué el cielo es azul?", a: "Por la luz del sol." }];
  const r = await runAsk(deps, { wav: null, name: "Chispa", history });
  assert.equal(r.status, "ok");
  assert.deepEqual(seen, history);
});

test("voice files expire 3 days after the other device received them, never before", async () => {
  const { relay, plug, advance } = setup();
  await plug("papa");
  await plug("hijo");
  await relay.voiceUploaded("papa", { id: "v1", ms: 3000 });
  await relay.voiceUploaded("papa", { id: "v2", ms: 3000 });
  assert.deepEqual(await relay.expiredBlobs(), []);
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "ack", id: "v1", state: "delivered" }));
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "ack", id: "v1", state: "seen" }));  // doesn't restart the clock
  advance(71 * 3600_000);
  assert.deepEqual(await relay.expiredBlobs(), []);
  advance(3600_000);
  assert.deepEqual(await relay.expiredBlobs(), ["v1"]);       // v2 was never received: kept
  assert.deepEqual(await relay.expiredBlobs(), []);           // and only once
  advance(90 * 86400_000);                                     // his device off for three months
  assert.deepEqual(await relay.expiredBlobs(), []);
  assert.equal((await relay.status()).hijo.queued, 1, "v2 is still waiting for him");
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "ack", id: "v2", state: "delivered" }));
  advance(72 * 3600_000);
  assert.deepEqual(await relay.expiredBlobs(), ["v2"]);
});

test("usage: counted per UTC day; questions stop before the free allowance", async () => {
  const { relay, advance } = setup();
  assert.equal((await relay.aiCheck("hijo")).ok, true);
  await relay.addUsage(NEURONS.free - NEURONS.askReserve - 10);
  assert.equal((await relay.aiCheck("hijo")).ok, true);
  await relay.addUsage(20);
  assert.deepEqual(await relay.aiCheck("hijo"), { ok: false, reason: "budget" });
  assert.deepEqual(await relay.aiCheck("papa"), { ok: false, reason: "budget" });
  let u = await relay.usage();
  assert.equal(u.today, NEURONS.free - NEURONS.askReserve + 10);
  assert.equal(u.month_cents, 500);
  assert.equal(u.questions, 2);
  await relay.addUsage(NEURONS.askReserve + 990);     // went 1,000 over
  u = await relay.usage();
  assert.equal(u.month_over, 1000);
  assert.equal(u.month_cents, 501);
  advance(24 * 3600_000);                              // new UTC day: allowance is back
  assert.equal((await relay.usage()).today, 0);
  assert.equal((await relay.aiCheck("hijo")).ok, true);
  assert.equal((await relay.usage()).month_over, 1000);
});

test("handover reset restarts the rocket and clears queues, but never takes coupons", async () => {
  const { relay, inbox, plug, advance } = setup();
  assert.equal((await relay.phoneSend({ heart: 1 })).delivered_now, false);  // queued for an offline hijo
  assert.equal((await relay.status()).hijo.queued, 1);
  await relay.store.put("bond", { ...(await relay.loadBond()), pos: 43.8, fuel: 94, trips: 1 });
  await plug("papa");
  inbox.papa.length = 0;
  const r = await relay.resetForHandover();
  assert.equal(r.ok, true);
  const b = await relay.loadBond();
  assert.equal(b.pos, 0);
  assert.equal(b.trips, 0);
  assert.equal(ofType(inbox.papa, "bond").at(-1).pos, 0);    // devices see it at once
  assert.equal((await relay.status()).hijo.queued, 0);
  await relay.store.put("coupons", { c1: { id: "c1", state: "wallet" } });
  assert.ok((await relay.resetForHandover()).error);
});

test("long answers are spoken in a few whole-sentence pieces", () => {
  assert.deepEqual(splitForSpeech(""), []);
  assert.deepEqual(splitForSpeech("¡Hola!"), ["¡Hola!"]);
  const a = "El cielo es azul porque la luz del sol choca con el aire. " +
    "La luz azul rebota mucho más que la roja, así que la vemos por todas partes. " +
    "¡Por eso al atardecer se ve naranja! ¿Sabías que en Marte el atardecer es azul? " +
    "Es al revés que en la Tierra. Increíble, ¿no?";
  const parts = splitForSpeech(a);
  assert.ok(parts.length >= 2 && parts.length <= 4, `${parts.length} parts`);
  assert.equal(parts.join(" "), a.replace(/\s+/g, " ").trim(), "nothing lost or reordered");
  for (const p of parts.slice(0, -1)) assert.ok(p.length >= 60, p);
  for (const p of parts) assert.match(p, /[.!?…]$/, "cut only at sentence ends");
  assert.ok(splitForSpeech(a, { maxParts: 2 }).length === 2);
  assert.equal(splitForSpeech("Sin punto final y corto").length, 1);
});

test("spoken pieces are joined with trimmed silence and a short gap", () => {
  const tone = (n) => Int16Array.from({ length: n }, (_, i) => Math.round(5000 * Math.sin(i / 3)) || 1000);
  const quiet = (n) => new Int16Array(n);
  const piece = (n) => { const x = new Int16Array(4000 + n); x.set(tone(n), 2000); return x; };  // 2000 silent samples each side
  const one = piece(1600);
  assert.equal(joinSpeech([one]), one, "a single piece is untouched");
  const out = joinSpeech([piece(1600), piece(800)], 16000, { gapMs: 100, padMs: 10 });
  assert.equal(out.length, (1600 + 320) + 1600 + (800 + 320));
  assert.deepEqual(Array.from(out.subarray(1920, 1920 + 1600)), Array.from(quiet(1600)), "the gap is silent");
});
