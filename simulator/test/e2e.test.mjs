// End-to-end check of the simulator: the App port talking through the real relay
// logic, and the pixel renderer drawing every screen without throwing.
// Run after building:  python3 tools/build.py && node simulator/test/e2e.test.mjs
import { readFileSync } from "node:fs";
import vm from "node:vm";

const html = readFileSync(new URL("../dist/latido-simulator.html", import.meta.url), "utf8");
const script = html.match(/<script>([\s\S]*)<\/script>/)[1];
const core = script.slice(0, script.indexOf("// The simulated world"));

// Minimal canvas stand-in: records nothing, fails loudly on bad arguments.
let ops = 0;
const ctx2d = new Proxy({}, {
  get: (t, k) => {
    if (k === "measureText") return (s) => ({ width: String(s).length * 7 });
    if (k in t) return t[k];
    return (...args) => {
      for (const a of args) if (typeof a === "number" && !Number.isFinite(a)) throw new Error(`${String(k)} got ${a}`);
      ops++;
    };
  },
  set: (t, k, v) => { t[k] = v; return true; },
});
const fakeCanvas = () => ({ width: 640, height: 480, getContext: () => ctx2d, getBoundingClientRect: () => ({ width: 320, height: 240 }) });
const ctx = vm.createContext({ console, structuredClone, TextEncoder, TextDecoder, document: { createElement: fakeCanvas }, window: { devicePixelRatio: 2 } });
vm.runInContext(core + "\n;Object.assign(globalThis, { App, RelayCore, MemoryStore, S, PixelRenderer, L, KB, newStream, adpcmEncodeChunk, adpcmDecodeChunk });", ctx);
const { App, RelayCore, MemoryStore, S, PixelRenderer, L, KB, newStream, adpcmEncodeChunk, adpcmDecodeChunk } = ctx;

let failures = 0;
const ok = (c, m) => { if (!c) { failures++; console.log("FAIL", m); } else console.log("ok  ", m); };

const online = { papa: false, hijo: false };
const apps = {};
const queue = [];
let now = 1000;
const heard = { papa: [], hijo: [] };
const relay = new RelayCore({ store: new MemoryStore(), transport: {
  send(role, text) { if (!online[role]) return false; queue.push(() => apps[role].onFrame(text, now)); return true; },
  sendBinary(role, bytes) { if (!online[role]) return false; heard[role].push(bytes); return true; },
  isOnline: (r) => !!online[r] } });
const uploads = [];
async function pump() {
  for (let i = 0; i < 50; i++) {
    for (const role of ["papa", "hijo"]) for (const e of apps[role].popEffects()) {
      if (e.type === "SendFrame" && online[role]) await relay.receive(role, e.frame);
      if (e.type === "StopRec" && e.a && e.arg === "Note") uploads.push({ role, id: e.a });
    }
    if (!queue.length) break;
    while (queue.length) queue.shift()();
  }
}
for (const role of ["papa", "hijo"]) apps[role] = new App({ role, peerName: role === "papa" ? "Mateo" : "Papá" }, role === "papa" ? 1 : 2);
for (const role of ["papa", "hijo"]) { online[role] = true; await relay.connect(role); apps[role].onConnection(true, now); }
await pump();
ok(apps.papa.vm.peerOnline && apps.hijo.vm.peerOnline, "both devices see each other online");
ok(apps.hijo.vm.aiEnabled && apps.hijo.vm.aiName === "Chispa", "AI config arrives on connect");

// Son records a 3 s note; main.cpp would upload it.
apps.hijo.onTouch("Down", L.btnX, L.btnY, now); now += 3000; apps.hijo.onTouch("Up", L.btnX, L.btnY, now);
await pump();
const up = uploads.shift();
ok(up && apps.hijo.vm.lastSend.state === S.Uploading, "son's note is uploading");
await relay.voiceUploaded("hijo", { id: up.id, ms: 3000 });
apps.hijo.onUploadDone(up.id, true, now);
await pump();
ok(apps.papa.vm.screen === "Incoming" && apps.papa.inbox[0].kind === "voice", "Papá sees the new voice note");
apps.papa.onTouch("Up", 10, 10, now); await pump();
ok(apps.papa.vm.screen === "Player", "tapping plays it");
ok(apps.hijo.vm.lastSend.state === S.Seen && apps.hijo.vm.toast === "¡Lo escuchó!", "son sees ¡Lo escuchó!");
apps.papa.onPlayDone(true, now);

// Kill switch from the phone closes Chispa on his device.
apps.hijo.onButton("C", now);
ok(apps.hijo.vm.screen === "Ask", "C opens Chispa");
await relay.setSettings({ ai_enabled: false }); await pump();
ok(apps.hijo.vm.screen === "Home" && !apps.hijo.vm.aiEnabled, "kill switch closes Chispa");
await relay.setSettings({ ai_enabled: true }); await pump();

// Wi-Fi pushed from the phone reaches the device.
await relay.pushWifi({ ssid: "Casa Abuela", pass: "latido123" }); await pump();
ok(apps.hijo.vm.toast.startsWith("Nueva red"), "pushed Wi-Fi shows a toast");

// Offline: Papá's heart waits, then arrives.
online.hijo = false; apps.hijo.onConnection(false, now); await relay.disconnect("hijo");
await relay.phoneSend({ heart: 1 }); await pump();
ok((await relay.status()).hijo.queued === 1, "heart waits at the relay");
online.hijo = true; await relay.connect("hijo"); apps.hijo.onConnection(true, now); await pump();
ok(apps.hijo.inbox[0].kind === "heart", "heart arrives after reconnect");

// ---- live call: Papá calls, son answers, they take turns talking
apps.papa.onButton("B", now); await pump();
ok(apps.papa.vm.screen === "Calling" && apps.hijo.vm.screen === "Ringing", "B calls: Papá's screen says calling, his rings");
apps.hijo.onTouch("Down", L.btnX, L.btnY, now); await pump();
ok(apps.hijo.vm.screen === "InCall" && apps.papa.vm.screen === "InCall", "answering connects both");
apps.papa.onTouch("Down", L.btnX, L.btnY, now); await pump();
ok(apps.papa.vm.floor === "Mine" && apps.hijo.vm.floor === "Theirs", "Papá holds the floor");
const st = newStream();
for (let i = 0; i < 10; i++) await relay.receiveAudio("papa", adpcmEncodeChunk(st, Int16Array.from({ length: 640 }, (_, k) => Math.round(5000 * Math.sin((i * 640 + k) / 9)))));
ok(heard.hijo.length === 10 && adpcmDecodeChunk(heard.hijo[0]).pcm.length === 640, "his device receives every 40 ms chunk");
apps.hijo.onTouch("Down", L.btnX, L.btnY, now); await pump();
ok(apps.hijo.vm.floor === "Theirs", "he can't talk over Papá");
apps.papa.onTouch("Up", L.btnX, L.btnY, now); await pump();
ok(apps.hijo.vm.floor === "None", "Papá lets go: floor is free");
apps.hijo.onTouch("Down", L.btnX, L.btnY, now); await pump();
ok(apps.hijo.vm.floor === "Mine" && apps.papa.vm.floor === "Theirs", "now he talks");
apps.hijo.onTouch("Up", L.btnX, L.btnY, now);
apps.papa.onButton("B", now); await pump();
ok(apps.papa.vm.screen === "Home" && apps.hijo.vm.screen === "Home" && apps.hijo.vm.toast === "Llamada terminada", "hanging up ends it on both");

// ---- rocket: a landing unlocks a coupon, he redeems it, Papá says not now, then yes
await relay.store.put("bond", { ...(await relay.loadBond()), fuel: 100, pos: 99.5 });
now += 1000;
await relay.tickBond();  // relay clock is real time here; the rocket needs a little push
await relay.store.put("bond", { ...(await relay.loadBond()), at: Date.now() - 3600e3, pos: 99.9 });
await relay.tickBond(); await pump();
ok(apps.hijo.vm.screen === "Gift" || apps.hijo.reveal.length === 1, "a landing opens the gift box on his device");
const cid = apps.hijo.vm.giftId || apps.hijo.reveal[0];
ok(!!apps.hijo.coupon(cid), "coupon is in his wallet");
ok(apps.papa.vm.toast.includes("Nuevo regalo"), "your device celebrates his gift");
apps.hijo.onButton("B", now); apps.hijo.onButton("B", now);
apps.hijo.vm.couponId = cid; apps.hijo.go("CouponView", now);
apps.hijo.onTouch("Down", 160, L.useY0 + 5, now); apps.hijo.onTouch("Up", 160, L.useY0 + 5, now); await pump();
ok((await relay.bondStatus()).pending.length === 1, "redeem request reaches the relay");
await relay.decide(cid, false, "En mi próxima visita"); await pump();
ok(apps.hijo.coupon(cid).state === "wallet" && apps.hijo.vm.toast.startsWith("Ahora no"), "'not now' puts it back in his wallet");
apps.hijo.onTouch("Down", 160, L.useY0 + 5, now); apps.hijo.onTouch("Up", 160, L.useY0 + 5, now); await pump();
await relay.decide(cid, true); await pump();
ok(apps.hijo.coupon(cid).state === "used" && apps.hijo.vm.toast === "¡Vale canjeado!", "accepted coupon is marked used");

// ---- render every screen
const r = new PixelRenderer(fakeCanvas());
const app = apps.hijo;
const draw = (label) => { try { app.tick(now, 600, 700, 1761400000); r.draw(app); ok(true, `renders ${label}`); } catch (e) { ok(false, `renders ${label}: ${e.message}`); } };
app.go("Home", now); draw("home");
app.vm.lastSend = { startMs: now, id: "x", kind: "voice", ms: 1000, state: S.Uploading }; draw("home while sending");
app.onTouch("Down", L.btnX, L.btnY, now); for (let i = 0; i < 50; i++) app.onMicLevel(Math.random()); now += 2000; draw("recording");
app.onButton("A", now);
app.go("Incoming", now); draw("incoming heart");
app.inbox.unshift({ id: "t1", from: "papa", kind: "text", lvl: 1, txt: "¡Hola campeón! ¿Cómo te fue hoy en el colegio?", blob: "", ms: 0, tts: false, ts: 1761300000, seen: false });
draw("incoming text");
app.go("Inbox", now); draw("inbox");
Object.assign(app.vm, { playBlob: "x", playLoading: false, playProgress: 0.4 }); app.go("Player", now); draw("player");
app.go("Ask", now);
for (const ph of ["Idle", "Recording", "Thinking", "Speaking", "Answer", "Error"]) {
  Object.assign(app.vm, { askPhase: ph, question: "¿Por qué el cielo es azul?", answer: "La luz del sol tiene todos los colores. Cuando entra al aire, el azul rebota para todos lados. ¡Por eso lo vemos azul! ".repeat(2) });
  draw(`ask ${ph}`);
}
app.enterWifiSetup(now); draw("wifi scanning");
app.onWifiScan([{ ssid: "Casa Abuela", rssi: -48, secure: true }, { ssid: "Libre", rssi: -80, secure: false }]); draw("wifi list");
app.onTouch("Down", 100, L.listTop + 5, now); app.onTouch("Up", 100, L.listTop + 5, now); draw("wifi password");
for (const j of ["Joining", "Ok", "Failed"]) { app.go("WifiJoin", now); app.vm.join = j; draw(`wifi ${j}`); }
app.setUpdate = undefined; app.go("Updating", now); app.vm.updateProgress = 0.5; draw("updating");
app.go("Home", now); app.vm.toast = "¡Vale canjeado!"; app.vm.toastMs = now; draw("toast");
for (const mode of ["normal", "visit", "paused"]) { Object.assign(app.vm.bond, { known: true, fuel: 60, pos: 500, mode, trips: 1 }); draw(`home rocket ${mode}`); }
app.vm.bond.waiting = true; draw("home rocket waiting");
app.coupons = [];
app.onFrame(JSON.stringify({ v: 1, t: "coupon", id: "c1", title: "Comida china con la abuela", tag: "abuela", tier: "special", state: "new" }), now);
for (const dt of [100, 900, 1700, 2500]) { app.vm.screenSinceMs = now - dt; draw(`gift reveal at ${dt} ms`); }
app.go("Home", now); app.reveal.push("c1"); draw("home with gift to open"); app.reveal.length = 0;
app.go("Wallet", now); draw("wallet");
app.vm.couponId = "c1"; app.go("CouponView", now); draw("coupon ready");
app.coupon("c1").state = "pending"; draw("coupon pending");
app.coupon("c1").state = "used"; draw("coupon used");
app.coupons = []; app.go("Wallet", now); draw("empty wallet");
app.go("Calling", now); draw("calling");
app.go("Ringing", now); draw("ringing");
app.vm.callConnectedMs = now - 75000;
for (const fl of ["None", "Requested", "Mine", "Theirs"]) { app.go("InCall", now); app.vm.floor = fl; app.vm.peerLevel = 0.7; draw(`in call, floor ${fl}`); }
ok(ops > 1000, `renderer issued ${ops} draw calls`);

console.log(failures ? `simulator e2e: ${failures} FAILED` : "simulator e2e: all passed");
process.exitCode = failures ? 1 : 0;
