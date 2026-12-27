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
  send(role, text) { if (!online[role]) return false; if (apps[role]) queue.push(() => apps[role].onFrame(text, now)); return true; },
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
for (const role of ["papa", "hijo"]) apps[role] = new App({ role, peerName: role === "papa" ? "Nico" : "Papá" }, role === "papa" ? 1 : 2);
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

// Papá listens to the next one on the web page instead of the Core2.
const bondBefore = await relay.store.get("bond");  // these extra notes would use up today's rocket points
now += 10000;
apps.hijo.onTouch("Down", L.btnX, L.btnY, now); now += 3000; apps.hijo.onTouch("Up", L.btnX, L.btnY, now);
await pump();
const up2 = uploads.shift();
await relay.voiceUploaded("hijo", { id: up2.id, ms: 3000 });
apps.hijo.onUploadDone(up2.id, true, now);
await pump();
ok(apps.hijo.vm.lastSend.id === up2.id && apps.hijo.vm.lastSend.state === S.Delivered, "second note delivered to Papá's Core2");
now += 60000;
await relay.phoneSeen(up2.id); await pump();
ok(apps.hijo.vm.lastSend.state === S.Seen && apps.hijo.vm.toast === "¡Lo escuchó!", "listening on the web page: son sees ¡Lo escuchó!");
apps.papa.onTouch("Up", 10, 10, now); await pump(); apps.papa.onPlayDone(true, now); await pump();

// With the Core2 off, the open web page shows Papá online on his device.
online.papa = false; apps.papa.onConnection(false, now); await relay.disconnect("papa"); await pump();
ok(!apps.hijo.vm.peerOnline, "Core2 off: Papá offline");
online.phone = true; await relay.connect("phone"); await pump();
ok(apps.hijo.vm.peerOnline, "web page open: Papá online on his device");
now += 5000;
online.phone = false; await relay.disconnect("phone"); await pump();
ok(!apps.hijo.vm.peerOnline && apps.hijo.vm.peerSeen > 0, "web page closed: offline with a last-seen time");
// A note heard on the web page while the Core2 was off arrives there already heard.
apps.hijo.onTouch("Down", L.btnX, L.btnY, now); now += 3000; apps.hijo.onTouch("Up", L.btnX, L.btnY, now);
await pump();
const up3 = uploads.shift();
await relay.voiceUploaded("hijo", { id: up3.id, ms: 3000 });
apps.hijo.onUploadDone(up3.id, true, now);
await pump();
await relay.phoneSeen(up3.id); await pump();
online.papa = true; await relay.connect("papa"); apps.papa.onConnection(true, now); await pump();
ok(apps.hijo.vm.peerOnline, "Core2 back: online again");
ok(apps.papa.inbox[0].id === up3.id && apps.papa.inbox[0].seen && apps.papa.unread() === 0, "the note heard on the web isn't new on Papá's Core2");
ok(apps.papa.vm.screen === "Home", "and it doesn't take over his screen");
await relay.store.put("bond", bondBefore);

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

// ---- B and C on the home screen, as on the devices (calls are off: AppConfig::calls)
apps.hijo.go("Home", now);  // past the heart that just arrived
apps.hijo.onButton("B", now); await pump();
ok(apps.hijo.vm.screen === "Wallet", "B opens his prizes");
apps.hijo.onButton("B", now); await pump();
ok(apps.hijo.vm.screen === "Home", "B again goes back home");
apps.papa.onButton("B", now); await pump();
ok(apps.papa.vm.screen === "Wallet" && apps.hijo.vm.screen === "Home", "B on Papá's device opens the prizes, no call");
apps.papa.onButton("B", now);
apps.papa.onButton("C", now);
ok(apps.papa.vm.screen === "Usage" && !apps.papa.vm.usage.loaded, "Papá's C opens the AI usage screen");
ok(apps.papa.popEffects().some((e) => e.type === "FetchUsage"), "and asks the relay for /usage");
const u = await relay.usage();
apps.papa.onUsage({ failed: false, today: u.today, free: u.free, reserve: u.reserve, monthCents: u.month_cents, questions: u.questions, dailyLimit: u.daily_limit, resetsAt: u.resets_at });
ok(apps.papa.vm.usage.loaded && apps.papa.vm.usage.free > 0, "usage arrives");
apps.papa.onButton("B", now);
ok(apps.papa.vm.screen === "Home", "SALIR goes back home");
apps.hijo.onFrame(JSON.stringify({ v: 1, t: "call", id: "c-test", action: "ring", from: "papa" }), now);
ok(apps.hijo.vm.screen === "Home" && apps.hijo.popEffects().some((e) => e.type === "SendFrame" && e.frame.includes('"decline"') && e.frame.includes('"off"')), "a ring is declined: calls are off");

// ---- rocket: a landing unlocks a coupon, he redeems it, Papá says not now, then yes
await relay.store.put("bond", { ...(await relay.loadBond()), fuel: 100, pos: 99.5, at: Date.now() - 30 * 24 * 3600e3 });
now += 1000;
await relay.tickBond(); await pump();
ok((await relay.bondStatus()).pos < 1000 && !apps.hijo.reveal.length && apps.hijo.vm.screen !== "Gift", "a month of silence doesn't land the rocket");
await relay.bump("text"); await pump();  // one more message does
ok(apps.hijo.vm.screen === "Gift" || apps.hijo.reveal.length === 1, "a landing opens the gift box on his device");
const cid = apps.hijo.vm.giftId || apps.hijo.reveal[0];
ok(!!apps.hijo.coupon(cid), "coupon is in his wallet");
ok(apps.papa.vm.toast.includes("Nuevo regalo"), "your device celebrates his gift");
ok(apps.papa.coupon(cid)?.state === "wallet" && apps.papa.reveal.length === 0, "the coupon shows up in Papá's PREMIOS, no gift box");
apps.hijo.onButton("B", now); apps.hijo.onButton("B", now);
apps.hijo.vm.couponId = cid; apps.hijo.go("CouponView", now);
apps.hijo.onTouch("Down", 160, L.useY0 + 5, now); apps.hijo.onTouch("Up", 160, L.useY0 + 5, now); await pump();
ok((await relay.bondStatus()).pending.length === 1, "redeem request reaches the relay");
ok(apps.papa.coupon(cid).state === "pending" && apps.papa.vm.toast.includes("quiere usar"), "Papá's device hears the request");
await relay.decide(cid, false, "En mi próxima visita"); await pump();
ok(apps.hijo.coupon(cid).state === "wallet" && apps.hijo.vm.toast.startsWith("Ahora no"), "'not now' puts it back in his wallet");
apps.hijo.onTouch("Down", 160, L.useY0 + 5, now); apps.hijo.onTouch("Up", 160, L.useY0 + 5, now); await pump();
await relay.decide(cid, true); await pump();
ok(apps.hijo.coupon(cid).state === "used" && apps.hijo.vm.toast === "¡Vale canjeado!", "accepted coupon is marked used");
await relay.removeCoupon(cid); await pump();
ok(!apps.hijo.coupon(cid) && !apps.papa.coupon(cid), "Papá takes it back: gone from both devices");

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
app.go("Usage", now); app.vm.usage.loaded = false; draw("usage loading");
app.vm.usage.failed = true; draw("usage failed");
app.onUsage({ failed: false, today: 6400, free: 10000, reserve: 1500, monthCents: 512, questions: 7, dailyLimit: 20, resetsAt: app.vm.nowEpoch + 3600 }); draw("usage");
app.go("Calling", now); draw("calling");
app.go("Ringing", now); draw("ringing");
app.vm.callConnectedMs = now - 75000;
for (const fl of ["None", "Requested", "Mine", "Theirs"]) { app.go("InCall", now); app.vm.floor = fl; app.vm.peerLevel = 0.7; draw(`in call, floor ${fl}`); }
// ---- home pages, swipes, power off and on
app.go("Home", now);
const swipeLeft = (t) => { app.onTouch("Down", 280, 60, t); app.onTouch("Move", 200, 62, t + 20); app.onTouch("Move", 60, 64, t + 40); app.onTouch("Up", 60, 64, t + 60); };
swipeLeft(now);
ok(app.vm.homePage === L.pageVolume, "a swipe to the left shows the volume page");
now += 120; draw("volume page sliding in");
now += 400; draw("volume page");
const vx = (lvl) => L.volTrackX0 + ((L.volTrackX1 - L.volTrackX0) * lvl) / L.volumeSteps;
app.onTouch("Down", vx(4), L.volTrackY, now); app.onTouch("Move", vx(9), L.volTrackY + 6, now + 50); draw("volume knob dragged");
ok(app.vm.volume === 9 && app.vm.homePage === L.pageVolume, "dragging the knob sets the level and doesn't turn the page");
app.onTouch("Up", vx(9), L.volTrackY + 6, now + 80);
ok(app.popEffects().some((e) => e.type === "Chime"), "a beep at the new level on release");
app.vm.volume = 0; draw("volume page, silent");
swipeLeft(now); now += 400; draw("wifi page, offline");
app.vm.connected = true; app.vm.wifiCurrent = "Casa Abuela"; draw("wifi page, connected");
swipeLeft(now); now += 400; draw("power page");
ok(app.vm.homePage === L.pagePower, "four pages");
swipeLeft(now); now += 120; draw("carousel wrapping to the record page");
ok(app.vm.homePage === L.pageRecord && app.vm.homePageDir === 1, "left of the last page is the first");
app.onTouch("Down", 10, L.btnY, now); draw("previous-page icon pressed"); app.onTouch("Up", 10, L.btnY, now);
ok(app.vm.homePage === L.pagePower && app.vm.homePageDir === -1, "the left icon turns back, around to the last page");
now += 400;
app.onTouch("Down", L.btnX, L.btnY, now); now += 700; draw("power button half held");
now += 900; app.tick(now, 600, 700, 1761400000);
ok(app.vm.screen === "PowerOff", "holding the power button starts the goodbye");
const start = app.vm.screenSinceMs;
for (const dt of [100, 1000, 1300, 1500, 1800, 1950]) { now = start + dt; draw(`power off at ${dt} ms`); }
app.popEffects(); now = start + L.powerOffAnimMs; app.tick(now, 600, 700, 1761400000);
ok(app.popEffects().some((e) => e.type === "PowerOff"), "then asks main.cpp to cut the power");
app.boot(now);
for (const dt of [0, 300, 700, 1000, 1300, 1700, 2400]) { const t0 = app.vm.screenSinceMs; now = t0 + dt; draw(`boot at ${dt} ms`); app.vm.screenSinceMs = t0; }
now = app.vm.screenSinceMs + L.bootAnimMs; app.tick(now, 600, 700, 1761400000);
ok(app.vm.screen === "Home", "home after the intro");
app.vm.connected = false; app.vm.nowMs = 60000; now = 60000; app.go("Home", now);
Object.assign(app.vm, { homePage: L.pageRecord, homePageFrom: L.pageRecord, homePageMs: 0, lastSend: { startMs: 0, id: "", kind: "voice", ms: 0, state: S.None } });
draw("record page, offline hint");
app.onTouch("Down", 160, L.offlineTapY0 + 8, now); app.onTouch("Up", 160, L.offlineTapY0 + 8, now);
ok(app.vm.screen === "WifiList", "the offline line opens Wi-Fi setup");
ok(ops > 1000, `renderer issued ${ops} draw calls`);

console.log(failures ? `simulator e2e: ${failures} FAILED` : "simulator e2e: all passed");
process.exitCode = failures ? 1 : 0;
