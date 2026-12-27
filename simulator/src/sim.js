// Latido simulator. Injected into sim.html by tools/build.py after the shared
// ADPCM codec (adpcm.js), relay logic (logic.js) and pixel art (ART).

// ======================================================================
// Port of firmware/lib/latido_core: Layout.h, Anim.h, Keyboard, App.
// Kept close to the C++ so the simulator behaves like the device.
// ======================================================================
const L = {
  W: 320, H: 240, btnX: 160, btnY: 100, btnHitR: 58, homeBtnY: 88, homeBtnHitR: 50, pageTextY: 72, stripY0: 186, stripY1: 218,
  useX0: 60, useX1: 260, useY0: 186, useY1: 216, giftRevealMs: 1800,
  callRingMs: 30000, callMaxTalkMs: 60000, callMaxMs: 45 * 60000,
  listTop: 26, inboxRowH: 46, inboxRows: 4, wifiRowH: 36, wifiRows: 5,
  minRecMs: 700, maxNoteMs: 30000, maxAskMs: 12000, askTimeoutMs: 40000,
  // Home pages (Layout.h): a carousel (wraps around) of record, volume, Wi-Fi and power,
  // with the neighbours shown as small icons at the edges (peek*).
  homePages: 4, pageRecord: 0, pageVolume: 1, pageWifi: 2, pagePower: 3, swipeMinPx: 50, pageSlideMs: 260,
  peekCx: 28, peekW: 56, peekY0: 40, peekY1: 140,
  volTrackX0: 80, volTrackX1: 240, volTrackY: 120, volHitPadX: 20, volHitPadY: 24,
  volumeSteps: 10, volumeDefault: 7, pageTapY0: 26, powerHoldMs: 1500, wifiTapX0: 236, wifiTapY1: 30,
  offlineHintMs: 20000, offlineTapY0: 138, bootAnimMs: 2600, powerOffAnimMs: 2000,
};
const PRESS = { strip: -2, use: -3, statusWifi: -6, power: -7, volSlider: -8, wifiPage: -11, offline: -12, peekPrev: -13, peekNext: -14 };

const A = {
  clamp01: (t) => (t < 0 ? 0 : t > 1 ? 1 : t),
  progress(start, now, dur) { if (dur === 0 || now <= start) return now >= start && dur === 0 ? 1 : 0; return A.clamp01((now - start) / dur); },
  easeOutCubic(t) { t = A.clamp01(t); const u = 1 - t; return 1 - u * u * u; },
  easeInCubic(t) { t = A.clamp01(t); return t * t * t; },
  easeInOutSine(t) { return -(Math.cos(Math.PI * A.clamp01(t)) - 1) / 2; },
  heartbeat(ms, k = 1) { const t = ms % 1100, b = (x, c, w, a) => a * Math.exp(-(((x - c) / w) ** 2)); return 1 + k * (b(t, 80, 45, 0.13) + b(t, 320, 50, 0.08)); },
  easeOutBack(t) { t = A.clamp01(t); const c1 = 1.70158, c3 = c1 + 1, u = t - 1; return 1 + c3 * u * u * u + c1 * u * u; },
  lerp: (a, b, t) => a + (b - a) * t,
  breathe(ms, period = 3200) { return 0.5 - 0.5 * Math.cos((2 * Math.PI * (ms % period)) / period); },
};

class Rng {
  constructor(seed) { this.s = (seed >>> 0) || 0x9e3779b9; }
  next() { let s = this.s; s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; this.s = s >>> 0; return this.s; }
  uniform() { return (this.next() >>> 8) / 16777216; }
  range(a, b) { return a + (b - a) * this.uniform(); }
}

class ParticlePool {
  constructor(n) { this.items = Array.from({ length: n }, () => ({ alive: false })); }
  burst(x, y, count, rng, shape, smin, smax, upBias = 0) {
    let n = 0;
    for (const p of this.items) {
      if (n >= count) break;
      if (p.alive) continue;
      const a = rng.range(0, 2 * Math.PI), sp = rng.range(smin, smax);
      Object.assign(p, { x, y, vx: Math.cos(a) * sp, vy: Math.sin(a) * sp - upBias, age: 0, life: rng.range(700, 1400), shape, tint: rng.next() % 4, alive: true });
      n++;
    }
  }
  update(dt, gravity = 70) {
    const s = dt / 1000, k = Math.pow(0.9, s);
    for (const p of this.items) {
      if (!p.alive) continue;
      p.age += dt;
      if (p.age >= p.life) { p.alive = false; continue; }
      p.vy += gravity * s; p.vx *= k; p.vy *= k; p.x += p.vx * s; p.y += p.vy * s;
    }
  }
}

const KB = {
  top: 106, rowH: 26, keyW: 32, bottomY: 210, bottomH: 30, SHIFT: -1, PAGE: -2, DEL: -3, OK: -4,
  rows: [
    ["1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm-_."],
    ["1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM@#!"],
    ["!@#$%&*()?", "-_=+;:'\",.", "/\\|<>[]{}", "~`^$*"],
  ],
  rowX: (n) => (320 - n * 32) / 2,
  span(code) { return { [-1]: [0, 56], [-2]: [56, 112], 32: [112, 208], [-3]: [208, 264], [-4]: [264, 320] }[code]; },
};
class Keyboard {
  constructor() { this.reset(); }
  reset() { this.text = ""; this.page = 0; }
  row(r) { return KB.rows[this.page][r] || ""; }
  keyAt(x, y) {
    if (y >= KB.bottomY && y < KB.bottomY + KB.bottomH) {
      for (const c of [KB.SHIFT, KB.PAGE, 32, KB.DEL, KB.OK]) { const [a, b] = KB.span(c); if (x >= a && x < b) return c; }
      return 0;
    }
    if (y < KB.top || y >= KB.top + 4 * KB.rowH) return 0;
    const r = this.row(Math.floor((y - KB.top) / KB.rowH)), x0 = KB.rowX(r.length);
    if (x < x0 || x >= x0 + r.length * KB.keyW) return 0;
    return r.charCodeAt(Math.floor((x - x0) / KB.keyW));
  }
  press(code) {
    if (code === 0) return "none";
    if (code === KB.SHIFT) { this.page = this.page === 0 ? 1 : 0; return "none"; }
    if (code === KB.PAGE) { this.page = this.page === 2 ? 0 : 2; return "none"; }
    if (code === KB.DEL) { this.text = this.text.slice(0, -1); return "typed"; }
    if (code === KB.OK) return "done";
    if (this.text.length < 64) this.text += String.fromCharCode(code);
    return "typed";
  }
}

const S = { None: 0, Queued: 1, Uploading: 2, Sent: 3, Relayed: 4, Delivered: 5, Seen: 6 };
const ACK_STATE = { relayed: S.Relayed, delivered: S.Delivered, seen: S.Seen };

class App {
  constructor(cfg, seed) {
    this.cfg = { quietStartMin: 20 * 60 + 30, quietEndMin: 6 * 60 + 30, incomingTimeoutMs: 60000, retryMs: 10000, dimAfterMs: 30000, sleepAfterMs: 90000, inboxCap: 16, outboxCap: 10, brightNormal: 160, brightDim: 24, fw: "0.9.1-sim", calls: false, ...cfg };  // calls: AppConfig::calls, off on the devices
    this.rng = new Rng(seed);
    this.kb = new Keyboard();
    this.vm = {
      screen: "Home", returnTo: "Home", screenSinceMs: 0, nowMs: 0, nowEpoch: 0, connected: false, peerOnline: false, peerSeen: 0,
      quiet: false, myMinute: -1, peerMinute: -1, battery: -1, charging: false,
      recPurpose: "Note", recStartMs: 0, levels: [], lastSend: { startMs: 0, id: "", kind: "voice", ms: 0, state: S.None }, incomingSeq: 0,
      inboxPage: 0, pressedRow: -1, playBlob: "", playLoading: false, playProgress: 0,
      aiEnabled: false, aiName: "Chispa", askPhase: "Idle", askPhaseMs: 0, askId: "", question: "", answer: "",
      networks: [], scanning: false, wifiPage: 0, wifiSsid: "", join: "Joining", updateProgress: 0, toast: "", toastMs: 0,
      bond: { enabled: true, known: false, fuel: 0, pos: 0, trips: 0, gifts: 0, waiting: false, mode: "normal" },
      giftMs: 0, giftId: "", couponId: "", walletPage: 0,
      usage: { loaded: false, failed: false, today: 0, free: 10000, reserve: 0, monthCents: 500, questions: 0, dailyLimit: 0, resetsAt: 0 },
      callId: "", floor: "None", callConnectedMs: 0, floorMs: 0, peerLevel: 0,
      asleep: false, volume: L.volumeDefault, wifiCurrent: "",
      homePage: L.pageRecord, homePageFrom: L.pageRecord, homePageDir: 1, homePageMs: 0, holdStartMs: 0,
    };
    this.tracking = false; this.swiped = false; this.touchX0 = 0; this.touchY0 = 0; this.afterBoot = "Home"; this.powerOffSent = false;
    this.inbox = []; this.outbox = []; this.fx = []; this.lastActivity = 0; this.brightness = 0; this.idCounter = 0;
    this.activityAtSleep = 0; this.screenAtSleep = "Home"; this.swallowTouchUp = false;
    this.coupons = []; this.reveal = []; this.lastRing = 0;
  }
  onPeerLevel(l) { this.vm.peerLevel = l; }
  onUsage(u) { this.vm.usage = { ...u, loaded: !u.failed }; }
  sendCall(action, id, reason) {
    const f = { v: 1, t: "call", id, action, from: this.cfg.role };
    if (reason) f.reason = reason;
    this.emit("SendFrame", 0, JSON.stringify(f));
  }
  startCall(now) {
    if (!this.vm.connected) return this.toast("Sin conexión", now);
    this.vm.callId = this.newId(); this.vm.floor = "None"; this.lastRing = 0;
    this.sendCall("ring", this.vm.callId);
    this.go("Calling", now);
  }
  releaseFloor(now) {
    if (!["Requested", "Mine"].includes(this.vm.floor)) return;
    this.emit("StopRec", "Call", ""); this.sendCall("listen", this.vm.callId);
    this.vm.floor = "None"; this.vm.floorMs = now;
  }
  endCallLocal(msg, now) {
    if (["Requested", "Mine"].includes(this.vm.floor)) this.emit("StopRec", "Call", "");
    this.emit("StopPlay");
    this.vm.floor = "None"; this.vm.peerLevel = 0;
    this.go("Home", now);
    if (msg) this.toast(msg, now);
  }
  handleCall(f, now) {
    const v = this.vm, peer = this.cfg.peerName, mine = f.id === v.callId, s = v.screen;
    switch (f.action) {
      case "ring": {
        const busy = ["Calling", "Ringing", "InCall", "Recording", "Updating", "Boot", "PowerOff"].includes(s) || (s === "Ask" && v.askPhase !== "Idle");
        if (busy) return this.sendCall("decline", f.id, "busy");
        if (!this.cfg.calls) return this.sendCall("decline", f.id, "off");  // calls are off on the devices
        if (v.quiet) return this.sendCall("decline", f.id, "sleep");
        v.callId = f.id; this.lastRing = 0; this.lastActivity = now; this.go("Ringing", now);
        return;
      }
      case "accept": if (s === "Calling" && mine) { v.floor = "None"; v.callConnectedMs = now; this.go("InCall", now); this.emit("Chime", "Seen"); } return;
      case "decline":
        if (s === "Calling" && mine) { this.go("Home", now); this.toast(f.reason === "sleep" ? `${peer} está durmiendo` : f.reason === "busy" ? `${peer} está ocupado` : `${peer} no puede contestar ahora`, now); }
        return;
      case "offline": if (s === "Calling" && mine) { this.go("Home", now); this.toast(`${peer} no está conectado`, now); } return;
      case "busy": if (s === "Calling" && mine) { this.go("Home", now); this.toast("Ya hay una llamada", now); } return;
      case "taken": if (s === "Ringing" && mine) this.go("Home", now); return;
      case "end":
        if (!mine) return;
        if (s === "Ringing") { this.go("Home", now); this.toast(`Llamada perdida de ${peer}`, now); }
        else if (s === "Calling" || s === "InCall") this.endCallLocal(f.reason === "dropped" ? "Se cortó la llamada" : "Llamada terminada", now);
        return;
      case "floor_ok": if (s === "InCall" && mine && v.floor === "Requested") { v.floor = "Mine"; v.floorMs = now; } return;
      case "floor_busy":
        if (s === "InCall" && mine && v.floor === "Requested") { this.emit("StopRec", "Call", ""); v.floor = "Theirs"; this.toast(`${peer} está hablando`, now); }
        return;
      case "talk": if (s === "InCall" && mine) { v.floor = "Theirs"; v.floorMs = now; } return;
      case "listen": if (s === "InCall" && mine && v.floor === "Theirs") { v.floor = "None"; v.peerLevel = 0; v.floorMs = now; } return;
    }
  }
  wallet() { return [...this.coupons.filter((c) => c.state !== "used"), ...this.coupons.filter((c) => c.state === "used")]; }
  coupon(id) { return this.coupons.find((c) => c.id === id) || null; }
  walletPages() { return Math.max(1, Math.ceil(this.coupons.length / L.inboxRows)); }
  static inStrip(x, y) { return y >= L.stripY0 && y < L.stripY1; }
  static inUse(x, y) { return x >= L.useX0 && x < L.useX1 && y >= L.useY0 && y < L.useY1; }
  walletRowAt(x, y) {
    if (x < 6 || x >= L.W - 6 || y < L.listTop || y >= L.listTop + L.inboxRows * L.inboxRowH) return -1;
    const i = this.vm.walletPage * L.inboxRows + Math.floor((y - L.listTop) / L.inboxRowH);
    return i < this.coupons.length ? i : -1;
  }
  showNextGift(now) {
    if (!this.reveal.length) return;
    this.vm.giftId = this.reveal.shift();
    this.go("Gift", now);
    this.emit("Chime", "LevelUp");
  }
  removeCoupon(id, now) {
    const had = this.coupons.some((c) => c.id === id);
    this.coupons = this.coupons.filter((c) => c.id !== id);
    this.reveal = this.reveal.filter((r) => r !== id);
    this.outbox = this.outbox.filter((o) => o.isAck || o.id !== id);
    const v = this.vm;
    if ((v.screen === "Gift" && v.giftId === id) || (v.screen === "CouponView" && v.couponId === id)) { v.walletPage = 0; this.go("Wallet", now); }
    if (v.screen === "Wallet" && v.walletPage >= this.walletPages()) v.walletPage = this.walletPages() - 1;
    if (had) this.emit("Persist");
  }
  redeem(id, now) {
    if (this.cfg.role === "papa") return;  // only his device asks; Papá answers in the phone app
    const c = this.coupon(id);
    if (!c || c.state !== "wallet") return;
    c.state = "pending"; c.note = "";
    this.outbox.push({ id, frame: JSON.stringify({ v: 1, t: "redeem", id }), isAck: false, sent: false, lastTry: 0 });
    this.flush(now);
    this.toast(`¡Pedido enviado a ${this.cfg.peerName}!`, now);
    this.emit("Chime", "Sent"); this.emit("Persist");
  }
  handleBond(f, now) {
    const b = this.vm.bond, newGift = b.known && f.gifts > b.gifts;
    Object.assign(b, { known: true, fuel: f.fuel, pos: f.pos, trips: f.trips, gifts: f.gifts, waiting: f.waiting, mode: f.mode });
    if (newGift && this.cfg.role === "papa") {
      this.vm.giftMs = now;
      this.toast(`¡Nuevo regalo para ${this.cfg.peerName}!`, now);
      if (!this.vm.quiet) this.emit("Chime", "LevelUp");
    }
  }
  handleCoupon(f, now) {
    if (f.state === "removed") return this.removeCoupon(f.id, now);
    let c = this.coupon(f.id);
    const fresh = !c, before = fresh ? "wallet" : c.state;
    if (fresh) { c = { id: f.id }; this.coupons.unshift(c); }
    Object.assign(c, { title: f.title, tag: f.tag, tier: f.tier, note: f.note || "", state: f.state === "new" ? "wallet" : f.state });
    if (f.state !== "wallet") this.outbox = this.outbox.filter((o) => o.isAck || o.id !== f.id);
    this.emit("Persist");
    if (this.cfg.role === "papa") {  // read-only copy of his wallet; the bond frame celebrates new ones
      if (before !== "pending" && c.state === "pending") {
        this.toast(`${this.cfg.peerName} quiere usar un vale`, now);
        if (!this.vm.quiet) this.emit("Chime", "LevelUp");
      }
      return;
    }
    if (f.state === "new" && fresh) {
      this.reveal.push(f.id);
      this.vm.giftMs = now;
      if (!this.vm.quiet && this.interruptible()) { this.showNextGift(now); this.emit("Vibrate", "Strong"); }
    } else if (before === "pending" && c.state === "used") {
      this.toast("¡Vale canjeado!", now);
      if (!this.vm.quiet) this.emit("Chime", "Seen");
    } else if (before === "pending" && c.state === "wallet") {
      this.toast(c.note ? `Ahora no: ${c.note}` : "Ahora no, guárdalo", now);
    }
  }
  get peer() { return peerOf(this.cfg.role); }
  go(s, now) { Object.assign(this.vm, { screen: s, screenSinceMs: now, pressedRow: -1 }); }
  emit(type, arg = 0, a = "", b = "") { this.fx.push(type === "SendFrame" ? { type, frame: a } : { type, arg, a, b }); }
  popEffects() { const f = this.fx; this.fx = []; return f; }
  toast(s, now) { this.vm.toast = s; this.vm.toastMs = now; }
  newId() {
    const d = "0123456789abcdefghijklmnopqrstuvwxyz";
    let a = this.rng.next(), b = (this.rng.next() ^ Math.imul(++this.idCounter, 2654435761)) >>> 0, id = "";
    for (let i = 0; i < 5; i++) { id += d[a % 36]; a = Math.floor(a / 36); }
    for (let i = 0; i < 5; i++) { id += d[b % 36]; b = Math.floor(b / 36); }
    return id;
  }
  unread() { return this.inbox.filter((m) => !m.seen).length; }
  inboxPages() { return Math.max(1, Math.ceil(this.inbox.length / L.inboxRows)); }
  wifiPages() { return Math.max(1, Math.ceil(this.vm.networks.length / L.wifiRows)); }
  static inHomeButton(x, y) { const dx = x - L.btnX, dy = y - L.homeBtnY; return dx * dx + dy * dy <= L.homeBtnHitR * L.homeBtnHitR; }
  static inButton(x, y) { const dx = x - L.btnX, dy = y - L.btnY; return dx * dx + dy * dy <= L.btnHitR * L.btnHitR; }
  inboxRowAt(x, y) {
    if (x < 6 || x >= L.W - 6 || y < L.listTop || y >= L.listTop + L.inboxRows * L.inboxRowH) return -1;
    const i = this.vm.inboxPage * L.inboxRows + Math.floor((y - L.listTop) / L.inboxRowH);
    return i < this.inbox.length ? i : -1;
  }
  wifiRowAt(x, y) {
    if (x < 6 || x >= L.W - 6 || y < L.listTop || y >= L.listTop + L.wifiRows * L.wifiRowH) return -1;
    const i = this.vm.wifiPage * L.wifiRows + Math.floor((y - L.listTop) / L.wifiRowH);
    return i < this.vm.networks.length ? i : -1;
  }
  isQuietAt(m) { const s = this.cfg.quietStartMin, e = this.cfg.quietEndMin; if (m < 0 || s === e) return false; return s < e ? m >= s && m < e : m >= s || m < e; }
  interruptible() {
    const v = this.vm;
    if (["Home", "Inbox", "Incoming", "Wallet", "CouponView"].includes(v.screen)) return true;
    return v.screen === "Ask" && ["Idle", "Answer", "Error"].includes(v.askPhase);
  }
  // Mirrors App::sleepable / App::wake in App.cpp.
  sleepable() { return this.interruptible() || ["Gift", "WifiList", "WifiPass"].includes(this.vm.screen); }
  wake(now) { this.vm.asleep = false; this.lastActivity = now; }
  upgradeSend(s, now) {
    if (s <= this.vm.lastSend.state) return;
    this.vm.lastSend.state = s;
    if (s === S.Seen && !this.vm.quiet) { this.toast(this.vm.lastSend.kind === "voice" ? "¡Lo escuchó!" : "¡Lo vio!", now); this.emit("Chime", "Seen"); }
  }

  startRecording(p, now) {
    Object.assign(this.vm, { recPurpose: p, recStartMs: now, levels: [] });
    this.emit("StartRec", p); this.emit("Vibrate", "Tap");
    if (p === "Note") this.go("Recording", now); else { this.vm.askPhase = "Recording"; this.vm.askPhaseMs = now; }
  }
  cancelRecording(now) {
    this.emit("StopRec", this.vm.recPurpose, "");
    if (this.vm.recPurpose === "Note") this.go("Home", now); else { this.vm.askPhase = "Idle"; this.vm.askPhaseMs = now; }
  }
  stopRecording(now) {
    const held = now - this.vm.recStartMs;
    if (held < L.minRecMs) { this.cancelRecording(now); this.toast("Mantén presionado para grabar", now); return; }
    const id = this.newId();
    this.emit("StopRec", this.vm.recPurpose, id);
    if (this.vm.recPurpose === "Note") {
      this.vm.lastSend = { startMs: now, id, kind: "voice", ms: held, state: S.Uploading };
      this.go("Home", now);
      this.emit("Vibrate", "Tap");
      if (!this.vm.quiet) this.emit("Chime", "Sent");
    } else {
      Object.assign(this.vm, { askId: id, askTimedOut: false, askPhase: "Thinking", askPhaseMs: now, question: "", answer: "" });
    }
  }
  onMicLevel(l) { this.vm.levels.push(A.clamp01(l)); if (this.vm.levels.length > 40) this.vm.levels.shift(); }
  onUploadDone(id, ok, now) {
    if (this.vm.lastSend.id !== id) return;
    if (ok) this.upgradeSend(S.Relayed, now);
    else if (this.vm.lastSend.state === S.Uploading) this.vm.lastSend.state = S.Queued;
  }

  onButton(b, now) {
    if (this.vm.asleep) { this.wake(now); return; }  // first press only turns the screen on
    if (this.vm.screen === "PowerOff") return;
    this.lastActivity = now;
    if (this.vm.screen === "Boot") return this.go(this.afterBoot, now);  // any button skips the intro
    const v = this.vm;
    switch (v.screen) {
      case "Home":
        if (b === "A") { if (!this.inbox.length) return this.toast("Aún no hay mensajes", now); v.inboxPage = 0; this.go("Inbox", now); }
        else if (b === "B" && this.cfg.calls) this.startCall(now);
        else if (b === "B") {  // the prizes from the rocket
          if (!v.bond.enabled) return;
          if (this.reveal.length) return this.showNextGift(now);
          v.walletPage = 0; this.go("Wallet", now);
        } else if (this.cfg.role === "papa") {  // Papá's C: how much of the free AI allowance is used
          v.usage.loaded = false; v.usage.failed = false;
          this.emit("FetchUsage"); this.go("Usage", now);
        } else {
          if (!v.aiEnabled) return;
          if (v.quiet) return this.toast(`${v.aiName} está dormido`, now);
          if (!v.connected) return this.toast("Sin conexión", now);
          v.askPhase = "Idle"; v.askPhaseMs = now; this.go("Ask", now);
        }
        break;
      case "Usage": if (b !== "B") return; this.go("Home", now); break;  // B is the only button here
      case "Recording": this.cancelRecording(now); break;
      case "Incoming": this.openItem(0, now); break;
      case "Inbox":
        if (b === "A" && v.inboxPage > 0) v.inboxPage--;
        else if (b === "C" && v.inboxPage + 1 < this.inboxPages()) v.inboxPage++;
        else if (b === "B") this.go("Home", now);
        else return;
        break;
      case "Player": this.leavePlayer(now); break;
      case "Ask":
        if (b !== "B") return;
        if (v.askPhase === "Recording") this.cancelRecording(now);
        if (v.askPhase === "Speaking") this.emit("StopPlay");
        v.askPhase = "Idle"; this.go("Home", now);
        break;
      case "WifiList":
        if (b === "A") { Object.assign(v, { scanning: true, networks: [], wifiPage: 0 }); this.emit("ScanWifi"); }
        else if (b === "C") v.wifiPage = (v.wifiPage + 1) % this.wifiPages();
        else this.go("Home", now);
        break;
      case "WifiPass": if (b !== "B") return; this.go("WifiList", now); break;
      case "WifiJoin": if (v.join !== "Failed") return; this.go("WifiPass", now); break;
      case "Gift":
        if (now - v.screenSinceMs < L.giftRevealMs) v.screenSinceMs = now - L.giftRevealMs;
        else if (this.reveal.length) this.showNextGift(now);
        else this.go("Home", now);
        break;
      case "Wallet":
        if (b === "A" && v.walletPage > 0) v.walletPage--;
        else if (b === "C" && v.walletPage + 1 < this.walletPages()) v.walletPage++;
        else if (b === "B") this.go("Home", now);
        else return;
        break;
      case "CouponView": if (b !== "B") return; this.go("Wallet", now); break;
      case "Calling": if (b !== "B") return; this.sendCall("end", v.callId); this.go("Home", now); this.toast("Llamada cancelada", now); break;
      case "Ringing": if (b !== "B") return; this.sendCall("decline", v.callId); this.go("Home", now); break;
      case "InCall": if (b !== "B") return; this.sendCall("end", v.callId); this.endCallLocal("Llamada terminada", now); break;
      default: return;
    }
    this.emit("Vibrate", "Tap");
  }

  onTouch(phase, x, y, now) {
    if (this.vm.screen === "PowerOff") return;
    if (phase === "Move") {  // mirrors App::onTouch: a sideways drag that began on home turns the page
      if (this.vm.asleep || !this.tracking || this.swiped) return;
      if (this.vm.screen === "Home" && this.vm.pressedRow === PRESS.volSlider) { this.setVolumeLevel(App.volumeAt(x), true); return; }
      const dx = x - this.touchX0, dy = y - this.touchY0;
      if (Math.abs(dx) < L.swipeMinPx || Math.abs(dx) <= Math.abs(dy)) return;
      if (this.vm.screen === "Recording" && now - this.vm.recStartMs < L.minRecMs) this.cancelRecording(now);
      if (this.vm.screen !== "Home") { this.tracking = false; return; }
      this.swiped = true; this.lastActivity = now;
      this.turnPage(dx < 0 ? 1 : -1, now);
      return;
    }
    if (this.vm.asleep) { if (phase === "Down") { this.wake(now); this.swallowTouchUp = true; } return; }
    if (this.swallowTouchUp) { this.swallowTouchUp = false; if (phase === "Up") return; }
    this.lastActivity = now;
    if (this.vm.screen === "Boot") { if (phase === "Down") { this.go(this.afterBoot, now); this.swallowTouchUp = true; } return; }
    if (this.vm.screen !== "Home" && this.vm.screen !== "Recording") this.tracking = false;
    const v = this.vm;
    switch (v.screen) {
      case "Home": this.homeTouch(phase, x, y, now); break;
      case "Gift":
        if (phase === "Up") {
          if (now - v.screenSinceMs < L.giftRevealMs) v.screenSinceMs = now - L.giftRevealMs;
          else if (this.reveal.length) this.showNextGift(now);
          else this.go("Home", now);
        }
        break;
      case "Wallet": {
        const row = this.walletRowAt(x, y);
        if (phase === "Down") { v.pressedRow = row; break; }
        if (row < 0 || row !== v.pressedRow) { v.pressedRow = -1; break; }
        v.couponId = this.wallet()[row].id;
        this.go("CouponView", now);
        break;
      }
      case "CouponView":
        if (phase === "Down" && App.inUse(x, y)) { v.pressedRow = -3; break; }
        if (phase === "Up" && v.pressedRow === -3) { v.pressedRow = -1; if (App.inUse(x, y)) this.redeem(v.couponId, now); }
        break;
      case "Recording": if (phase === "Up") { this.tracking = false; this.stopRecording(now); } break;
      case "Incoming": if (phase === "Up") this.openItem(0, now); break;
      case "Inbox": {
        const row = this.inboxRowAt(x, y);
        if (phase === "Down") v.pressedRow = row;
        else if (row >= 0 && row === v.pressedRow) this.openItem(row, now);
        else v.pressedRow = -1;
        break;
      }
      case "Player": if (phase === "Up") this.leavePlayer(now); break;
      case "Ask":
        if (phase === "Down" && App.inButton(x, y) && ["Idle", "Answer", "Error"].includes(v.askPhase)) {
          if (v.quiet || !v.aiEnabled) return this.go("Home", now);
          this.startRecording("Ask", now);
        } else if (phase === "Up" && v.askPhase === "Recording") this.stopRecording(now);
        break;
      case "WifiList": {
        const row = this.wifiRowAt(x, y);
        if (phase === "Down") { v.pressedRow = row; break; }
        if (row < 0 || row !== v.pressedRow) { v.pressedRow = -1; break; }
        const n = v.networks[row];
        v.wifiSsid = n.ssid; this.kb.reset();
        if (n.secure) this.go("WifiPass", now);
        else { v.join = "Joining"; this.emit("JoinWifi", 0, n.ssid, ""); this.go("WifiJoin", now); }
        break;
      }
      case "WifiPass": {
        const key = this.kb.keyAt(x, y);
        if (phase === "Down") { v.pressedRow = key; break; }
        if (key === 0 || key !== v.pressedRow) { v.pressedRow = -1; break; }
        v.pressedRow = -1;
        this.emit("Vibrate", "Tap");
        if (this.kb.press(key) === "done") { v.join = "Joining"; this.emit("JoinWifi", 0, v.wifiSsid, this.kb.text); this.go("WifiJoin", now); }
        break;
      }
      case "WifiJoin": if (phase === "Up" && v.join === "Failed") this.go("WifiPass", now); break;
      case "Ringing":
        if (phase === "Down" && App.inButton(x, y)) { this.sendCall("accept", v.callId); v.floor = "None"; v.callConnectedMs = now; this.go("InCall", now); }
        break;
      case "InCall":
        if (phase === "Down" && App.inButton(x, y)) {
          if (v.floor === "Theirs") { this.toast(`${this.cfg.peerName} está hablando`, now); break; }
          if (v.floor !== "None") break;
          v.floor = "Requested"; v.floorMs = now; v.levels = [];
          this.emit("StartRec", "Call"); this.sendCall("talk", v.callId); this.emit("Vibrate", "Tap");
        } else if (phase === "Up") this.releaseFloor(now);
        break;
    }
  }

  // Mirrors App::inVolumeSlider / App::volumeAt.
  static inVolumeSlider(x, y) {
    return x >= L.volTrackX0 - L.volHitPadX && x < L.volTrackX1 + L.volHitPadX && y >= L.volTrackY - L.volHitPadY && y < L.volTrackY + L.volHitPadY;
  }
  static volumeAt(x) {
    if (x <= L.volTrackX0) return 0;
    if (x >= L.volTrackX1) return L.volumeSteps;
    const span = L.volTrackX1 - L.volTrackX0;
    return Math.floor(((x - L.volTrackX0) * L.volumeSteps + Math.floor(span / 2)) / span);
  }
  offlineHint() { return !this.vm.connected && this.vm.nowMs > L.offlineHintMs; }
  setVolumeLevel(level, tick) {
    level = Math.max(0, Math.min(L.volumeSteps, level));
    if (level === this.vm.volume) return;
    this.vm.volume = level;
    this.emit("SetVolume", level);
    if (tick) this.emit("Vibrate", "Tap");
  }
  turnPage(dir, now) {
    const p = (this.vm.homePage + dir + L.homePages) % L.homePages;
    Object.assign(this.vm, { homePageFrom: this.vm.homePage, homePage: p, homePageDir: dir, homePageMs: now, pressedRow: -1 });
    this.emit("Vibrate", "Tap");
  }
  // Mirrors App::homeTouch.
  homeTouch(phase, x, y, now) {
    const v = this.vm;
    if (phase === "Down") {
      Object.assign(this, { tracking: true, swiped: false, touchX0: x, touchY0: y });
      let press = -1;
      if (x >= L.wifiTapX0 && y < L.wifiTapY1) press = PRESS.statusWifi;
      else if (v.bond.enabled && App.inStrip(x, y)) press = PRESS.strip;
      else if (y >= L.peekY0 && y < L.peekY1 && x < L.peekW) press = PRESS.peekPrev;
      else if (y >= L.peekY0 && y < L.peekY1 && x >= L.W - L.peekW) press = PRESS.peekNext;
      else if (v.homePage === L.pageRecord) {
        if (App.inHomeButton(x, y)) { this.startRecording("Note", now); return; }
        if (this.offlineHint() && y >= L.offlineTapY0 && y < L.stripY0) press = PRESS.offline;
      } else if (v.homePage === L.pageVolume) {
        if (App.inVolumeSlider(x, y)) { press = PRESS.volSlider; this.emit("Vibrate", "Tap"); this.setVolumeLevel(App.volumeAt(x), false); }
      } else if (v.homePage === L.pageWifi) {
        if (y >= L.pageTapY0 && y < L.stripY0) press = PRESS.wifiPage;
      } else if (App.inHomeButton(x, y)) { press = PRESS.power; v.holdStartMs = now; }
      v.pressedRow = press;
      return;
    }
    const press = v.pressedRow, swiped = this.swiped;
    v.pressedRow = -1; this.tracking = this.swiped = false;
    if (swiped || press === -1) return;
    if (press === PRESS.statusWifi || press === PRESS.offline || press === PRESS.wifiPage) { this.emit("Vibrate", "Tap"); this.enterWifiSetup(now); }
    else if (press === PRESS.strip) {
      if (this.reveal.length) this.showNextGift(now); else { v.walletPage = 0; this.go("Wallet", now); }
      this.emit("Vibrate", "Tap");
    }
    else if (press === PRESS.peekPrev) this.turnPage(-1, now);
    else if (press === PRESS.peekNext) this.turnPage(1, now);
    else if (press === PRESS.volSlider) {
      this.setVolumeLevel(App.volumeAt(x), true);
      if (v.volume > 0 && !v.quiet) this.emit("Chime", "RecStart");
    }
    else if (press === PRESS.power) this.toast("Mantén presionado para apagar", now);
  }
  boot(now) {
    this.afterBoot = "Home"; this.lastActivity = now;
    this.go("Boot", now);
    this.emit("Vibrate", "Heartbeat");
  }
  powerOff(now) {
    if (this.vm.screen === "PowerOff") return;
    if (this.vm.screen === "Recording") this.cancelRecording(now);
    this.tracking = this.swiped = false;
    this.emit("StopPlay"); this.emit("Persist"); this.emit("Vibrate", "Strong");
    if (!this.vm.quiet) this.emit("Chime", "PowerOff");
    Object.assign(this.vm, { asleep: false, toast: "" });
    this.powerOffSent = false;
    this.go("PowerOff", now);
  }

  onConnection(up, now) {
    this.vm.connected = up;
    if (!up && ["Calling", "Ringing", "InCall"].includes(this.vm.screen)) this.endCallLocal("Se cortó la llamada", now);
    if (!up) { this.vm.peerOnline = false; for (const o of this.outbox) o.sent = false; return; }
    this.emit("SendFrame", 0, JSON.stringify({ v: 1, t: "hello", from: this.cfg.role, fw: this.cfg.fw }));
    this.flush(now);
  }

  onFrame(text, now) {
    const d = decode(text);
    if (d.error) return;
    const f = d.frame, v = this.vm;
    if (f.t === "msg") this.handleMsg(f, now);
    else if (f.t === "ack") this.handleAck(f, now);
    else if (f.t === "presence" && f.role === this.peer) { v.peerOnline = f.online; if (f.seen) v.peerSeen = f.seen; }
    else if (f.t === "bond") this.handleBond(f, now);
    else if (f.t === "call") this.handleCall(f, now);
    else if (f.t === "coupon") this.handleCoupon(f, now);
    else if (f.t === "cfg") {
      v.bond.enabled = f.bond !== false;
      if (!v.bond.enabled && ["Wallet", "CouponView", "Gift"].includes(v.screen)) this.go("Home", now);
      v.aiEnabled = f.ai; if (f.ai_name) v.aiName = f.ai_name;
      if (!f.ai && v.screen === "Ask") { if (v.askPhase === "Recording") this.cancelRecording(now); this.go("Home", now); }
    } else if (f.t === "wifi") { this.emit("SaveWifi", 0, f.ssid, f.pass); this.toast(`Nueva red: ${f.ssid}`, now); }
  }

  queueAck(id, to, state) { this.outbox.push({ id, frame: JSON.stringify({ v: 1, t: "ack", id, state, from: this.cfg.role, to }), isAck: true, sent: false, lastTry: 0 }); }
  flush(now) {
    if (!this.vm.connected) return;
    for (const o of this.outbox) {
      if (o.sent) continue;
      this.emit("SendFrame", 0, o.frame); o.sent = true; o.lastTry = now;
      if (!o.isAck && o.id === this.vm.lastSend.id && this.vm.lastSend.state === S.Queued) this.vm.lastSend.state = S.Sent;
    }
    this.outbox = this.outbox.filter((o) => !(o.isAck && o.sent));
  }
  handleMsg(f, now) {
    if (f.to !== this.cfg.role || f.from !== this.peer) return;
    if (this.inbox.some((m) => m.id === f.id)) { this.queueAck(f.id, f.from, "delivered"); this.flush(now); return; }
    this.inbox.unshift({ id: f.id, from: f.from, kind: f.kind, lvl: f.lvl || 1, txt: f.txt || "", blob: f.blob || "", ms: f.ms || 0, tts: f.src === "tts", ts: f.ts || 0, seen: false });
    this.inbox.length = Math.min(this.inbox.length, this.cfg.inboxCap);
    this.vm.incomingSeq++;
    if (f.kind === "voice") this.emit("Fetch", 0, f.blob);
    this.queueAck(f.id, f.from, "delivered");
    this.flush(now);
    if (this.vm.quiet || !this.interruptible()) return;
    this.go("Incoming", now);
    this.lastActivity = now;
    this.emit("Vibrate", "Heartbeat");
    this.emit("Chime", "Incoming");
  }
  handleAck(f, now) {
    if (f.state === "seen" && f.from === this.cfg.role) return this.heardElsewhere(f.id, now);  // heard on Papá's phone app
    this.outbox = this.outbox.filter((o) => o.isAck || o.id !== f.id);
    if (this.vm.lastSend.id === f.id) this.upgradeSend(ACK_STATE[f.state], now);
  }
  heardElsewhere(id, now) {
    const m = this.inbox.find((x) => x.id === id);
    if (!m || m.seen) return;
    m.seen = true;
    this.emit("Persist");
    if (this.vm.screen === "Incoming" && this.inbox[0] && this.inbox[0].id === id) this.go("Home", now);
  }
  markSeen(i, now) {
    const m = this.inbox[i];
    if (!m || m.seen) return;
    m.seen = true;
    this.queueAck(m.id, m.from, "seen");
    this.flush(now);
    this.emit("Persist");
  }
  openItem(i, now) {
    const m = this.inbox[i];
    if (!m) return;
    const from = this.vm.screen;
    this.markSeen(i, now);
    if (m.kind !== "voice") { if (from === "Incoming") this.go("Home", now); return; }
    Object.assign(this.vm, { returnTo: from === "Inbox" ? "Inbox" : "Home", playBlob: m.blob, playLoading: true, playProgress: 0 });
    this.emit("Play", 0, m.blob);
    this.go("Player", now);
  }
  leavePlayer(now) { this.emit("StopPlay"); this.vm.playBlob = ""; this.go(this.vm.returnTo, now); }
  onPlayProgress(p) { this.vm.playLoading = false; this.vm.playProgress = A.clamp01(p); }
  onPlayDone(ok, now) {
    const v = this.vm;
    if (v.screen === "Player") { v.playBlob = ""; this.go(v.returnTo, now); if (!ok) this.toast("No se pudo reproducir", now); }
    else if (v.screen === "Ask" && v.askPhase === "Speaking") { v.askPhase = "Answer"; v.askPhaseMs = now; }
  }
  // Mirrors App::onAskResult: true if taken (only then is the answer spoken); a late
  // answer to the question still on screen is welcome, a stale one is dropped.
  onAskResult(id, ok, question, answer, now) {
    const v = this.vm;
    if (v.screen !== "Ask" || id !== v.askId) return false;
    if (v.askPhase !== "Thinking" && !(v.askPhase === "Error" && v.askTimedOut)) return false;
    v.askTimedOut = false;
    Object.assign(v, { question, answer, askPhaseMs: now });
    if (ok) v.askPhase = "Speaking";
    else { v.askPhase = "Error"; if (!v.answer) v.answer = "Algo falló. Intenta otra vez."; this.emit("Chime", "Error"); }
    return true;
  }
  enterWifiSetup(now) {
    if (this.vm.screen === "PowerOff") return;
    if (this.vm.screen === "Recording") this.cancelRecording(now);
    Object.assign(this.vm, { networks: [], scanning: true, wifiPage: 0 });
    this.emit("ScanWifi");
    if (this.vm.screen === "Boot") this.afterBoot = "WifiList"; else this.go("WifiList", now);
  }
  onWifiScan(nets) { this.vm.scanning = false; this.vm.networks = [...nets].sort((a, b) => b.rssi - a.rssi); this.vm.wifiPage = 0; }
  onWifiJoin(ok, now) {
    if (this.vm.screen !== "WifiJoin") return;
    this.vm.join = ok ? "Ok" : "Failed"; this.vm.screenSinceMs = now;
    if (ok) { this.emit("SaveWifi", 0, this.vm.wifiSsid, this.kb.text); this.emit("Chime", "LevelUp"); }
    else this.emit("Chime", "Error");
  }
  tick(now, myMinute, peerMinute, epoch) {
    const v = this.vm;
    Object.assign(v, { nowMs: now, nowEpoch: epoch || v.nowEpoch, myMinute, peerMinute, quiet: this.isQuietAt(myMinute) });
    if (v.connected) for (const o of this.outbox) if (o.sent && !o.isAck && now - o.lastTry >= this.cfg.retryMs) { this.emit("SendFrame", 0, o.frame); o.lastTry = now; }
    if (v.screen === "Recording" && now - v.recStartMs >= L.maxNoteMs) this.stopRecording(now);
    if (v.screen === "Ask" && v.askPhase === "Recording" && now - v.recStartMs >= L.maxAskMs) this.stopRecording(now);
    if (v.screen === "Ask" && v.askPhase === "Thinking" && now - v.askPhaseMs >= L.askTimeoutMs) { Object.assign(v, { askPhase: "Error", askPhaseMs: now, askTimedOut: true, question: "", answer: `${v.aiName} no responde. Intenta otra vez.` }); this.emit("Chime", "Error"); }
    if (v.screen === "Incoming" && now - v.screenSinceMs >= this.cfg.incomingTimeoutMs) this.go("Home", now);
    if (v.screen === "Calling") {
      if (now - v.screenSinceMs >= L.callRingMs) { this.sendCall("end", v.callId, "timeout"); this.go("Home", now); this.toast(`${this.cfg.peerName} no contestó. Déjale un mensaje.`, now); }
      else if (!this.lastRing || now - this.lastRing >= 2500) { this.lastRing = now; this.emit("Chime", "Ringback"); }
    } else if (v.screen === "Ringing") {
      if (now - v.screenSinceMs >= L.callRingMs + 5000) { this.go("Home", now); this.toast(`Llamada perdida de ${this.cfg.peerName}`, now); }
      else if (!this.lastRing || now - this.lastRing >= 2200) { this.lastRing = now; this.emit("Chime", "Ring"); this.emit("Vibrate", "Heartbeat"); }
    } else if (v.screen === "InCall") {
      if (v.floor === "Mine" && now - v.floorMs >= L.callMaxTalkMs) this.releaseFloor(now);
      if (now - v.callConnectedMs >= L.callMaxMs) { this.sendCall("end", v.callId); this.endCallLocal("Llamada terminada", now); }
    }
    if (v.screen === "WifiJoin" && v.join === "Ok" && now - v.screenSinceMs >= 1800) this.go("Home", now);
    if (v.screen === "Boot" && now - v.screenSinceMs >= L.bootAnimMs) this.go(this.afterBoot, now);
    if (v.screen === "Home" && v.pressedRow === PRESS.power && now - v.holdStartMs >= L.powerHoldMs) this.powerOff(now);
    if (v.screen === "PowerOff" && !this.powerOffSent && now - v.screenSinceMs >= L.powerOffAnimMs) { this.powerOffSent = true; this.emit("PowerOff"); }
    if (v.toast && now - v.toastMs >= 2500) v.toast = "";
    if (v.asleep) {
      const tookOver = v.screen !== "Home" && v.screen !== this.screenAtSleep;
      if (tookOver || this.lastActivity !== this.activityAtSleep || !this.sleepable()) this.wake(now);
    } else if (this.cfg.sleepAfterMs && this.sleepable() && now - this.lastActivity >= this.cfg.sleepAfterMs &&
               now - v.screenSinceMs >= this.cfg.sleepAfterMs) {
      if (v.screen !== "WifiList" && v.screen !== "WifiPass") this.go("Home", now);
      Object.assign(v, { homePage: L.pageRecord, homePageFrom: L.pageRecord, homePageMs: 0 });
      v.asleep = true; v.toast = ""; this.screenAtSleep = v.screen; this.activityAtSleep = this.lastActivity;
    }
    const target = v.quiet && v.screen === "Home" && now - this.lastActivity >= this.cfg.dimAfterMs ? this.cfg.brightDim : this.cfg.brightNormal;
    if (target !== this.brightness) { this.brightness = target; this.emit("Brightness", target); }
  }
}

// ======================================================================
// Pixel renderer. Mirrors firmware/src/Renderer.cpp: the scene is drawn at
// 160x120 with the shared palette, sprites and 5x7 font, then scaled 2x.
// Text that needs lowercase/accents (SSIDs, AI answers) is drawn at full res.
// ======================================================================
const ACCENTED = { "Á": ["A", "acute"], "É": ["E", "acute"], "Í": ["I", "acute"], "Ó": ["O", "acute"], "Ú": ["U", "acute"], "Ñ": ["N", "tilde"], "Ü": ["U", "diaeresis"] };
const FONT = '"Atkinson Hyperlegible", system-ui, sans-serif';
const fmtTime = (ms) => { const s = Math.max(0, Math.round(ms / 1000)); return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`; };

class PixelRenderer {
  constructor(canvas) {
    this.canvas = canvas;
    this.ctx = canvas.getContext("2d");
    this.lo = document.createElement("canvas");
    this.lo.width = 160; this.lo.height = 120;
    this.l = this.lo.getContext("2d");
    this.particles = new ParticlePool(48);
    this.rng = new Rng(0xc0ffee);
    this.stars = Array.from({ length: 26 }, () => ({ x: this.rng.next() % 160, y: 12 + (this.rng.next() % 70), p: this.rng.next() % 9 }));
    this.seen = { incoming: 0, send: 0, gift: 0, burst: "", scene: 0 };
    this.ox = 0;  // x offset for every lowres primitive (home pages sliding)
    this.last = 0;
    this.resize();
  }
  resize() {
    const r = this.canvas.getBoundingClientRect(), dpr = Math.max(1, Math.round(window.devicePixelRatio || 1));
    this.canvas.width = Math.round((r.width || 320) * dpr);
    this.canvas.height = Math.round((r.height || 240) * dpr);
  }
  // ---- primitives (lowres)
  rect(x, y, w, h, k) { this.l.fillStyle = ART.palette[k]; this.l.fillRect(Math.round(x) + this.ox, Math.round(y), Math.round(w), Math.round(h)); }
  circle(cx, cy, r, k) { cx = Math.round(cx); cy = Math.round(cy); for (let dy = -r; dy <= r; dy++) { const w = Math.floor(Math.sqrt(r * r - dy * dy)); this.rect(cx - w, cy + dy, 2 * w + 1, 1, k); } }
  ring(cx, cy, r, k) { for (let a = 0; a < 360; a += 4) { const t = (a * Math.PI) / 180; this.rect(cx + Math.round(Math.cos(t) * r), cy + Math.round(Math.sin(t) * r), 1, 1, k); } }
  sprite(name, x, y, s = 1, flip = false) {
    const rows = ART.sprites[name], w = rows[0].length;
    for (let r = 0; r < rows.length; r++) for (let c = 0; c < w; c++) {
      const k = rows[r][c]; if (k === ".") continue;
      this.rect(x + (flip ? w - 1 - c : c) * s, y + r * s, s, s, k);
    }
    return { w: rows[0].length * s, h: rows.length * s };
  }
  glyphs(str) {
    const out = [];
    for (const ch of str.toUpperCase()) {
      const acc = ACCENTED[ch];
      out.push(acc ? { g: ART.font[acc[0]], acc: ART.accents[acc[1]] } : { g: ART.font[ch] || ART.font["?"], acc: null });
    }
    return out;
  }
  textW(str, s = 1) { const n = [...str].length; return n ? n * 6 * s - s : 0; }
  text(str, x, y, k, s = 1, align = "left") {
    if (align === "center") x -= this.textW(str, s) / 2;
    if (align === "right") x -= this.textW(str, s);
    x = Math.round(x);
    for (const { g, acc } of this.glyphs(str)) {
      for (let r = 0; r < 7; r++) for (let c = 0; c < 5; c++) if (g[r] & (1 << (4 - c))) this.rect(x + c * s, y + r * s, s, s, k);
      if (acc) for (let r = 0; r < 2; r++) for (let c = 0; c < 5; c++) if (acc[r] & (1 << (4 - c))) this.rect(x + c * s, y + (r - 2) * s, s, s, k);
      x += 6 * s;
    }
  }
  // ---- full-res overlay text (after the 2x blit)
  hiText(str, x, y, size, color, align = "left", weight = 400) {
    const c = this.ctx; c.font = `${weight} ${size}px ${FONT}`; c.fillStyle = color; c.textAlign = align; c.textBaseline = "middle"; c.fillText(str, x, y);
  }
  hiWidth(str, size) { this.ctx.font = `400 ${size}px ${FONT}`; return this.ctx.measureText(str).width; }

  draw(app) {
    const v = app.vm, t = v.nowMs;
    const dt = Math.min(100, this.last ? t - this.last : 16); this.last = t;
    if (v.incomingSeq !== this.seen.incoming) { this.seen.incoming = v.incomingSeq; if (v.screen === "Incoming") this.particles.burst(80, 56, 26, this.rng, 1, 30, 90, 30); }
    if (v.lastSend.startMs && v.lastSend.startMs !== this.seen.send) { this.seen.send = v.lastSend.startMs; this.particles.burst(80, 54, 16, this.rng, v.lastSend.kind === "heart" ? 0 : 1, 25, 70, 40); }
    if (v.giftMs && v.giftMs !== this.seen.gift) { this.seen.gift = v.giftMs; this.particles.burst(80, 100, 20, this.rng, 1, 30, 90, 40); }
    const intro = v.screen === "Boot" && t - v.screenSinceMs >= 1250;
    if ((intro || v.screen === "PowerOff") && this.seen.scene !== v.screenSinceMs + 1) {
      this.seen.scene = v.screenSinceMs + 1;
      if (intro) this.particles.burst(80, 52, 18, this.rng, 0, 80, 140, 30); else this.particles.burst(80, 32, 12, this.rng, 0, 15, 45, 60);
    }
    if (v.screen === "Gift" && t - v.screenSinceMs >= 1600 && this.seen.burst !== v.giftId) {
      this.seen.burst = v.giftId;
      this.particles.burst(80, 52, 40, this.rng, 1, 40, 120, 30); this.particles.burst(80, 52, 14, this.rng, 0, 30, 90, 30);
    }
    this.particles.update(dt);

    this.background(app);
    const scene = { Home: this.home, Recording: this.recording, Incoming: this.incoming, Inbox: this.inboxScreen, Player: this.player, Ask: this.ask,
      WifiList: this.wifiList, WifiPass: this.wifiPass, WifiJoin: this.wifiJoin, Updating: this.updating,
      Gift: this.gift, Wallet: this.walletScreen, CouponView: this.couponView, Usage: this.usageScreen,
      Calling: this.calling, Ringing: this.ringing, InCall: this.inCall, Boot: this.bootScene, PowerOff: this.powerOffScene }[v.screen];
    const overlay = scene.call(this, app) || (() => {});
    this.drawParticles();
    const bare = v.screen === "Boot" || v.screen === "PowerOff";
    if (!bare && !["WifiList", "WifiPass", "WifiJoin", "Updating"].includes(v.screen)) this.hud(app);
    if (!bare) this.toastDraw(app);
    if (v.screen === "PowerOff") this.powerOffCollapse(app);

    const c = this.ctx, W = this.canvas.width, H = this.canvas.height;
    c.setTransform(1, 0, 0, 1, 0, 0);
    c.imageSmoothingEnabled = false;
    c.drawImage(this.lo, 0, 0, 160, 120, 0, 0, W, H);
    c.setTransform(W / 320, 0, 0, H / 240, 0, 0);
    overlay();
  }

  background(app) {
    const v = app.vm, t = v.nowMs;
    this.rect(0, 0, 160, 120, "0");
    const bare = v.screen === "Boot" || v.screen === "PowerOff";
    if (!bare) {
      this.rect(0, 84, 160, 36, "1");
      for (let x = 0; x < 160; x += 2) this.rect(x + ((x / 2) % 2), 82, 1, 1, "1");
    }
    const shown = v.screen === "Boot" ? Math.floor(26 * A.progress(v.screenSinceMs, t, 700)) : 26;
    for (const s of this.stars.slice(0, shown)) {
      const x = ((s.x - Math.floor(t / 400)) % 160 + 160) % 160;
      if ((Math.floor(t / 300) + s.p) % 9 > 1) this.rect(x, s.y, 1, 1, s.p % 3 ? "a" : "7");
    }
    if (v.screen === "Recording" && Math.floor(t / 500) % 2 === 0) {
      this.rect(0, 11, 160, 1, "3"); this.rect(0, 109, 160, 1, "3"); this.rect(0, 11, 1, 99, "3"); this.rect(159, 11, 1, 99, "3");
    }
  }
  line(x0, y0, x1, y1, k) {
    x0 = Math.round(x0); y0 = Math.round(y0); x1 = Math.round(x1); y1 = Math.round(y1);
    const dx = Math.abs(x1 - x0), dy = -Math.abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    let err = dx + dy;
    for (let i = 0; i < 400; i++) {
      if (x0 + this.ox >= 0 && x0 + this.ox < 160) this.rect(x0, y0, 1, 1, k);
      if (x0 === x1 && y0 === y1) break;
      const e2 = 2 * err;
      if (e2 >= dy) { err += dy; x0 += sx; }
      if (e2 <= dx) { err += dx; y0 += sy; }
    }
  }

  hud(app) {
    const v = app.vm;
    this.rect(0, 0, 160, 11, "b");
    this.rect(3, 4, 3, 3, v.peerOnline ? "5" : "a");
    const name = app.cfg.peerName.toUpperCase();
    this.text(name, 9, 2, "7");
    let x = 9 + this.textW(name) + 5;
    if (v.peerMinute >= 0 && x < 70) {
      const h = Math.floor(v.peerMinute / 60), night = h < 6 || h >= 20;
      if (night) { this.circle(x + 2, 5, 2, "7"); this.rect(x + 3, 2, 3, 3, "b"); } else { this.circle(x + 2, 5, 2, "4"); }
      this.text(`${h % 12 === 0 ? 12 : h % 12}:${String(v.peerMinute % 60).padStart(2, "0")}`, x + 7, 2, "a");
    }
    if (v.bond.enabled && v.bond.known) this.rect(0, 10, Math.round((160 * v.bond.fuel) / 100), 1, "4");
    if (v.connected) { for (let i = 0; i < 3; i++) this.rect(128 + i * 3, 8 - (i + 1) * 2, 2, (i + 1) * 2, "7"); }
    else this.text("X", 129, 2, "3");
    this.rect(141, 2, 14, 7, "a"); this.rect(142, 3, 12, 5, "b"); this.rect(155, 4, 1, 3, "a");
    if (v.battery >= 0) this.rect(142, 3, Math.round((12 * v.battery) / 100), 5, v.battery <= 15 ? "3" : v.charging ? "5" : "7");
  }

  hints(a, b, c, badge = 0) {
    const xs = [27, 80, 133];
    [a, b, c].forEach((s, i) => { if (s) this.text(s, xs[i], 112, "a", 1, "center"); });
    if (badge > 0) { const bx = 133 + this.textW(c) / 2 + 6; this.circle(bx, 115, 4, "3"); this.text(String(Math.min(9, badge)), bx - 2, 112, "7"); }
  }

  toastDraw(app) {
    const v = app.vm;
    if (!v.toast) return;
    const p = A.progress(v.toastMs, v.nowMs, 250), out = A.progress(v.toastMs + 2100, v.nowMs, 400);
    const y = Math.round(A.lerp(-12, 14, A.easeOutBack(p)) - 30 * A.easeInCubic(out));
    const w = this.textW(v.toast) + 8;
    this.rect(80 - w / 2, y, w, 11, "4");
    this.text(v.toast, 80, y + 2 + (this.glyphs(v.toast).some((g) => g.acc) ? 1 : 0), "b", 1, "center");
  }

  drawParticles() {
    const tints = ["3", "4", "6", "5"];
    for (const p of this.particles.items) {
      if (!p.alive) continue;
      const k = p.age / p.life > 0.7 ? "a" : tints[p.tint], x = Math.round(p.x), y = Math.round(p.y);
      if (p.shape === 0) { this.rect(x - 1, y, 3, 1, k); this.rect(x, y + 1, 1, 1, k); this.rect(x - 1, y - 1, 1, 1, k); this.rect(x + 1, y - 1, 1, 1, k); }
      else if (p.shape === 1) { this.rect(x - 1, y, 3, 1, k); this.rect(x, y - 1, 1, 3, k); }
      else this.rect(x, y, 1, 1, k);
    }
  }

  statusText(v) {
    const ls = v.lastSend;
    if (!ls.startMs || (v.nowMs - ls.startMs > 7000 && ls.state !== S.Queued && ls.state !== S.Uploading)) return null;
    const voice = ls.kind === "voice";
    return { [S.Queued]: ["SE ENVIARÁ AL CONECTAR", "a"], [S.Uploading]: ["ENVIANDO...", "a"], [S.Sent]: ["ENVIANDO...", "a"],
      [S.Relayed]: ["ENVIADO", "7"], [S.Delivered]: ["ENTREGADO", "5"], [S.Seen]: [voice ? "¡LO ESCUCHÓ!" : "¡LO VIO!", "4"] }[ls.state] || null;
  }

  // Mirrors Renderer::home and the page scenes in Renderer.cpp.
  home(app) {
    const v = app.vm, t = v.nowMs;
    for (let page = 0; page < L.homePages; page++) {
      const off = this.pageOffset(v, page);
      if (off === null) continue;
      this.ox = off;
      [this.recordPage, this.volumePage, this.wifiPage, this.powerPage][page].call(this, app);
    }
    this.ox = 0;
    for (let p = 0; p < L.homePages; p++) this.rect(80 - L.homePages * 3 + p * 6, 89, 3, 2, p === v.homePage ? "4" : "a");
    const nudge = Math.floor(t / 150) % 20 === 0 ? 1 : 0;
    this.peekIcon((v.homePage + L.homePages - 1) % L.homePages, L.peekCx / 2 - nudge, L.homeBtnY / 2, v.pressedRow === PRESS.peekPrev);
    this.peekIcon((v.homePage + 1) % L.homePages, 160 - L.peekCx / 2 + nudge, L.homeBtnY / 2, v.pressedRow === PRESS.peekNext);
    if (v.bond.enabled) this.strip(app);
    this.hints("BUZÓN", v.bond.enabled ? "PREMIOS" : "", app.cfg.role === "papa" ? "USO" : (v.aiEnabled ? v.aiName.toUpperCase() : ""), 0);
    if (app.unread() > 0) { const bx = 27 + this.textW("BUZÓN") / 2 + 6; this.circle(bx, 115, 4, "3"); this.text(String(Math.min(9, app.unread())), bx - 2, 112, "7"); }
    const off = this.pageOffset(v, L.pageWifi);
    if (off === null) return null;
    const none = !v.wifiCurrent;
    return () => this.hiText(none ? (v.connected ? "Conectado" : "Sin conexión") : v.wifiCurrent.slice(0, 26), 160 + off * 2, 108, 16, ART.palette[none && !v.connected ? "3" : "7"], "center");
  }
  pageOffset(v, page) {
    const e = v.homePageMs ? A.easeOutCubic(A.progress(v.homePageMs, v.nowMs, L.pageSlideMs)) : 1;
    if (e >= 1 || v.homePageFrom === v.homePage) return page === v.homePage ? 0 : null;
    const dir = v.homePageDir;
    if (page === v.homePage) return Math.round(dir * 160 * (1 - e));
    if (page === v.homePageFrom) return Math.round(-dir * 160 * e);
    return null;
  }
  // Mirrors Renderer::peekIcon.
  peekIcon(page, cx, cy, pressed) {
    this.circle(cx, cy, 10, pressed ? "4" : "1");
    this.circle(cx, cy, 9, pressed ? "4" : page === L.pageRecord ? "3" : "2");
    const k = pressed ? "b" : "7";
    if (page === L.pageRecord) this.sprite("mic", cx - 5, cy - 7, 1);
    else if (page === L.pageVolume) {
      this.rect(cx - 5, cy - 2, 3, 5, k);
      for (let i = 0; i < 4; i++) this.rect(cx - 2 + i, cy - 2 - i, 1, 5 + 2 * i, k);
      this.rect(cx + 4, cy - 2, 1, 5, k);
      this.rect(cx + 6, cy - 4, 1, 9, k);
    } else if (page === L.pageWifi) {
      for (let r = 3; r <= 7; r += 4)
        for (let a = 225; a <= 315; a += 8) {
          const rad = (a * Math.PI) / 180;
          this.rect(cx + Math.round(Math.cos(rad) * r), cy + 4 + Math.round(Math.sin(rad) * r), 1, 1, k);
        }
      this.rect(cx, cy + 3, 2, 2, k);
    } else {
      for (let a = 0; a < 360; a += 15) {
        if (a > 240 && a < 300) continue;
        const rad = (a * Math.PI) / 180;
        this.rect(cx + Math.round(Math.cos(rad) * 5), cy + 1 + Math.round(Math.sin(rad) * 5), 1, 1, k);
      }
      this.rect(cx, cy - 6, 1, 6, k);
    }
  }
  recordPage(app) {
    const v = app.vm, t = v.nowMs;
    this.circle(80, L.homeBtnY / 2, 23 + Math.round(A.breathe(t, 2000) * 2), "c");
    this.circle(80, L.homeBtnY / 2, 21, "3");
    this.circle(74, L.homeBtnY / 2 - 6, 5, "c");
    this.sprite("mic", 70, L.homeBtnY / 2 - 14, 2);
    if (v.lastSend.startMs && t - v.lastSend.startMs < 900) {
      const y = Math.round(A.lerp(40, -20, A.easeInCubic(A.progress(v.lastSend.startMs, t, 900))));
      if (v.lastSend.kind === "heart") this.sprite("heart", 76, y, 1); else this.sprite("envelope", 66, y, 1);
    }
    let st = this.statusText(v);
    if (!st && app.offlineHint()) st = [Math.floor(t / 2500) % 2 ? "SIN CONEXIÓN" : "TOCA AQUÍ PARA EL WI-FI", v.pressedRow === PRESS.offline ? "4" : "3"];
    if (st) this.text(st[0], 80, L.pageTextY, st[1], 1, "center");
    else if (Math.floor(t / 700) % 4 !== 3) this.text("MANTÉN PARA HABLAR", 80, L.pageTextY, "7", 1, "center");
  }
  // Mirrors Renderer::volumePage.
  volumePage(app) {
    const v = app.vm, held = v.pressedRow === PRESS.volSlider;
    this.text("VOLUMEN", 80, 16, "7", 1, "center");
    const sx = 74, sy = 40;
    this.rect(sx - 6, sy - 3, 4, 7, "7");
    for (let i = 0; i < 5; i++) this.rect(sx - 2 + i, sy - 3 - i, 1, 7 + 2 * i, "7");
    if (v.volume === 0) { this.line(sx + 6, sy - 4, sx + 13, sy + 3, "3"); this.line(sx + 13, sy - 4, sx + 6, sy + 3, "3"); }
    else {
      const waves = v.volume <= 3 ? 1 : v.volume <= 6 ? 2 : 3;
      for (let w = 0; w < waves; w++)
        for (let a = -50; a <= 50; a += 10) {
          const rad = (a * Math.PI) / 180, r = 7 + w * 4;
          this.rect(sx + 1 + Math.round(Math.cos(rad) * r), sy + Math.round(Math.sin(rad) * r), 1, 1, "5");
        }
    }
    const x0 = L.volTrackX0 / 2, x1 = L.volTrackX1 / 2, ty = L.volTrackY / 2;
    const kx = x0 + Math.floor(((x1 - x0) * v.volume) / L.volumeSteps);
    this.rect(x0, ty - 1, x1 - x0, 2, "1");
    if (kx > x0) this.rect(x0, ty - 1, kx - x0, 2, v.volume > 7 ? "4" : "5");
    for (let i = 0; i <= L.volumeSteps; i++) this.rect(x0 + Math.floor(((x1 - x0) * i) / L.volumeSteps), ty + 3, 1, 1, i <= v.volume ? "a" : "1");
    this.circle(kx, ty, held ? 5 : 4, held ? "4" : "7");
    if (v.volume === 0) this.text("SILENCIO", 80, L.pageTextY, "3", 1, "center");
    else this.text(`${v.volume} DE ${L.volumeSteps}`, 80, L.pageTextY, "a", 1, "center");
  }
  wifiPage(app) {
    const v = app.vm, cx = 80, cy = 44, k = v.connected ? "5" : v.wifiCurrent ? "4" : "a";
    this.text("WI-FI", 80, 16, "7", 1, "center");
    for (let r = 6; r <= 18; r += 6) for (let w = 0; w < 2; w++) for (let a = 225; a <= 315; a += 5) {
      const rad = (a * Math.PI) / 180; this.rect(cx + Math.round(Math.cos(rad) * (r - w)), cy + Math.round(Math.sin(rad) * (r - w)), 1, 1, k);
    }
    this.rect(cx - 1, cy - 2, 3, 3, k);
    if (!v.connected) { this.line(cx + 12, cy - 12, cx + 18, cy - 6, "3"); this.line(cx + 18, cy - 12, cx + 12, cy - 6, "3"); }
    const on = v.pressedRow === PRESS.wifiPage;
    this.rect(34, 63, 92, 11, on ? "4" : "3");
    this.text("CAMBIAR DE RED", 80, 66, on ? "b" : "7", 1, "center");
  }
  powerPage(app) {
    const v = app.vm, t = v.nowMs, holding = v.pressedRow === PRESS.power;
    this.circle(80, L.homeBtnY / 2, 23 + (holding ? 0 : Math.round(A.breathe(t, 2400) * 2)), "2");
    this.circle(80, L.homeBtnY / 2, 21, holding ? "c" : "b");
    for (let w = 0; w < 3; w++) for (let a = 0; a < 360; a += 4) {
      if (a > 235 && a < 305) continue;
      const rad = (a * Math.PI) / 180; this.rect(80 + Math.round(Math.cos(rad) * (9 - w)), L.homeBtnY / 2 + 2 + Math.round(Math.sin(rad) * (9 - w)), 1, 1, "7");
    }
    this.rect(79, L.homeBtnY / 2 - 11, 3, 12, "7");
    if (holding) {
      const p = A.progress(v.holdStartMs, t, L.powerHoldMs);
      for (let w = 0; w < 3; w++) for (let a = 0; a < 360 * p; a += 3) {
        const rad = ((a - 90) * Math.PI) / 180; this.rect(80 + Math.round(Math.cos(rad) * (24 + w)), L.homeBtnY / 2 + Math.round(Math.sin(rad) * (24 + w)), 1, 1, "4");
      }
      this.text("SIGUE PRESIONANDO...", 80, L.pageTextY, "4", 1, "center");
    } else if (Math.floor(t / 700) % 4 !== 3) this.text("MANTÉN PARA APAGAR", 80, L.pageTextY, "7", 1, "center");
  }
  bootScene(app) {
    const v = app.vm, t = v.nowMs, e = t - v.screenSinceMs;
    const pts = [[0, 60], [58, 60], [62, 57], [66, 60], [70, 62], [74, 38], [79, 74], [84, 60], [92, 55], [98, 60], [160, 60]];
    const sweep = 160 * A.easeInOutSine(A.progress(v.screenSinceMs + 150, t, 750)), heart = e >= 850;
    let hx = -1, hy = 60;
    for (let i = 0; i + 1 < pts.length && pts[i][0] < sweep; i++) {
      let [x0, y0] = pts[i], [x1, y1] = pts[i + 1];
      if (x1 > sweep) { const f = (sweep - x0) / (x1 - x0); x1 = x0 + Math.round((x1 - x0) * f); y1 = y0 + Math.round((y1 - y0) * f); }
      this.line(x0, y0, x1, y1, heart ? "2" : "3"); hx = x1; hy = y1;
    }
    if (!heart && hx >= 0 && sweep < 160) this.rect(hx - 1, hy - 1, 3, 3, "7");
    if (heart) {
      let s = Math.max(1, Math.round(A.easeOutBack(A.progress(v.screenSinceMs + 850, t, 400)) * 5));
      if (e > 1250 && A.heartbeat(e - 1250) > 1.06) s++;
      this.sprite("heart", 80 - Math.floor((9 * s) / 2), 52 - Math.floor((8 * s) / 2), s);
    }
    const word = "LATIDO", x = 80 - Math.floor(this.textW(word, 2) / 2);
    for (let i = 0; i < 6; i++) {
      const at = 1300 + i * 90; if (e < at) break;
      const drop = Math.round(A.lerp(-8, 0, A.easeOutBack(A.progress(v.screenSinceMs + at, t, 240))));
      this.text(word[i], x + i * 12, 88 + drop, "7", 2);
    }
  }
  powerOffScene(app) {
    const v = app.vm, e = v.nowMs - v.screenSinceMs, s = 4 + (e < 900 && A.heartbeat(e) > 1.06 ? 1 : 0);
    this.sprite("heart", 80 - Math.floor((9 * s) / 2), 48 - Math.floor((8 * s) / 2), s);
    this.text("¡HASTA PRONTO!", 80, 84, "7", 1, "center");
  }
  powerOffCollapse(app) {
    const v = app.vm, t = v.nowMs, since = v.screenSinceMs, e = t - since, l = this.l;
    const fill = (x, y, w, h, c) => { l.fillStyle = c; l.fillRect(x, y, w, h); };
    if (e < 900) return;
    if (e < 1400) {
      const h = Math.max(2, Math.round(120 * (1 - A.easeInCubic(A.progress(since + 900, t, 500))))), top = 60 - Math.floor(h / 2);
      fill(0, 0, 160, top, "#000"); fill(0, top + h, 160, 120 - top - h, "#000");
      if (h <= 6) fill(0, top, 160, h, ART.palette["7"]);
      return;
    }
    fill(0, 0, 160, 120, "#000");
    if (e < 1700) { const w = Math.max(2, Math.round(160 * (1 - A.easeInCubic(A.progress(since + 1400, t, 300))))); fill(80 - Math.floor(w / 2), 59, w, 2, ART.palette["7"]); }
    else if (e < 1900) fill(79, 59, 2, 2, ART.palette[Math.floor(e / 60) % 2 ? "7" : "a"]);
  }

  recording(app) {
    const v = app.vm, t = v.nowMs, held = t - v.recStartMs;
    if (Math.floor(t / 400) % 2 === 0) this.circle(8, 18, 2, "3");
    this.text("REC", 13, 15, "3");
    this.text(fmtTime(held), 80, 15, "7", 1, "center");
    this.text("0:30", 154, 15, "a", 1, "right");
    const lv = v.levels;
    for (let i = 0; i < 40; i++) {
      const l = lv[lv.length - 40 + i] || 0, h = 1 + Math.round(l * 28);
      this.rect(20 + i * 3, 50 - Math.floor(h / 2), 2, h, l > 0.6 ? "4" : "3");
    }
    this.rect(20, 76, 120, 4, "1");
    this.rect(20, 76, Math.round(120 * A.clamp01(held / L.maxNoteMs)), 4, "4");
    this.text("SUELTA PARA ENVIAR", 80, 88, "7", 1, "center");
    this.text("BOTÓN: CANCELAR", 80, 112, "a", 1, "center");
  }

  incoming(app) {
    const v = app.vm, t = v.nowMs, since = v.screenSinceMs, m = app.inbox[0];
    if (!m) return;
    const y = Math.round(A.lerp(-16, 14, A.easeOutBack(A.progress(since, t, 350))));
    const title = m.kind === "heart" ? "¡UN CORAZÓN!" : "¡NUEVO MENSAJE!";
    this.rect(14, y, 132, 13, "3");
    this.text(title, 80, y + 4, "4", 1, "center");
    this.text(`DE ${app.cfg.peerName.toUpperCase()}`, 80, 32, "a", 1, "center");
    const bob = Math.round(Math.sin(t / 220) * 2);
    if (m.kind === "heart") { const s = 3 + (Math.floor(t / 300) % 2); this.sprite("heart", 80 - (9 * s) / 2, 52 - (8 * s) / 2 + bob, s); }
    else this.sprite("envelope", 59, 44 + bob, 3);
    if (m.kind === "voice") {
      if (Math.floor(t / 600) % 3 !== 2) this.text("TOCA PARA ESCUCHAR", 80, 92, "7", 1, "center");
      this.text(fmtTime(m.ms), 80, 102, "a", 1, "center");
    } else this.text("TOCA PARA CERRAR", 80, 96, "7", 1, "center");
    if (m.kind === "text") {
      return () => {
        this.ctx.fillStyle = ART.palette["7"]; this.ctx.beginPath(); this.ctx.roundRect(24, 120, 272, 56, 10); this.ctx.fill();
        const lines = wrapLines(this, m.txt, 252, 16).slice(0, 2);
        lines.forEach((ln, i) => this.hiText(ln, 160, 138 + i * 20, 16, ART.palette.b, "center"));
      };
    }
  }

  player(app) {
    const v = app.vm, t = v.nowMs, m = app.inbox.find((x) => x.blob === v.playBlob) || { ms: 0, tts: false };
    this.text(app.cfg.peerName.toUpperCase() + (m.tts ? " (ESCRITO)" : ""), 80, 16, "7", 1, "center");
    this.sprite("speaker", 24, 34, 3);
    for (let i = 0; i < 10; i++) {
      const h = v.playLoading ? 2 : 3 + Math.round(Math.abs(Math.sin(t / (90 + i * 23) + i * 1.7)) * 22);
      this.rect(72 + i * 7, 52 - Math.floor(h / 2), 5, h, i % 2 ? "5" : "6");
    }
    this.rect(20, 82, 120, 4, "1");
    this.rect(20, 82, Math.round(120 * v.playProgress), 4, "5");
    this.text(v.playLoading ? "CARGANDO..." : `${fmtTime(m.ms * v.playProgress)} / ${fmtTime(m.ms)}`, 80, 92, "a", 1, "center");
    this.text("TOCA PARA PARAR", 80, 112, "a", 1, "center");
  }

  inboxScreen(app) {
    const v = app.vm, now = v.nowEpoch;
    for (let r = 0; r < L.inboxRows; r++) {
      const i = v.inboxPage * L.inboxRows + r, m = app.inbox[i];
      if (!m) break;
      const y = 13 + r * 23;
      this.rect(3, y, 154, 21, v.pressedRow === i ? "2" : "1");
      if (m.kind === "heart") this.sprite("heart", 8, y + 6); else this.sprite("envelope", 6, y + 5);
      const label = m.kind === "voice" ? `MENSAJE ${fmtTime(m.ms)}` : m.kind === "heart" ? "CORAZÓN" : m.txt.slice(0, 19);
      this.text(label, 25, y + 4, m.seen ? "a" : "7");
      const ago = m.ts && now ? timeAgoEs(now - m.ts) : "";
      this.text(ago + (m.tts ? " - ESCRITO" : ""), 25, y + 13, "a");
      if (!m.seen) this.rect(149, y + 8, 4, 4, "3");
    }
    const pages = app.inboxPages();
    if (pages > 1) for (let p = 0; p < pages; p++) this.rect(80 - pages * 3 + p * 6, 106, 3, 2, p === v.inboxPage ? "4" : "a");
    this.hints(v.inboxPage > 0 ? "< ANTES" : "", "VOLVER", v.inboxPage + 1 < pages ? "MÁS >" : "");
  }

  ask(app) {
    const v = app.vm, t = v.nowMs, ph = v.askPhase;
    const bob = Math.round(Math.sin(t / 400) * 2), rx = 56, ry = 12 + bob, s = 3;
    if (ph === "Thinking" && Math.floor(t / 150) % 2) this.sprite("spark", rx + 22, ry - 5);
    this.sprite("robot", rx, ry, s);
    const vx = rx + 4 * s, vy = ry + 8 * s;  // visor interior (8x3 sprite pixels)
    if (ph === "Idle" || ph === "Answer") {
      const blink = t % 3000 < 120;
      for (const ex of [1, 5]) this.rect(vx + ex * s, vy + (blink ? 1 : 0) * s, 2 * s, (blink ? 1 : 2) * s, "6");
    } else if (ph === "Recording") {
      for (const ex of [1, 5]) this.rect(vx + ex * s, vy, 2 * s, 3 * s, "4");
      const r = 30 + (Math.floor(t / 120) % 4) * 3;
      this.ring(80, ry + 24, r, "4");
    } else if (ph === "Thinking") {
      const pos = Math.round((Math.sin(t / 180) + 1) * 3);
      this.rect(vx + pos * s, vy + s, 2 * s, s, "8");
    } else if (ph === "Speaking") {
      for (const ex of [1, 5]) { this.rect(vx + ex * s, vy + s, 2 * s, s, "5"); this.rect(vx + ex * s + (ex === 1 ? 0 : s), vy, s, s, "5"); }
      if (Math.floor(t / 110) % 2) this.rect(rx + 6 * s, ry + 13 * s, 4 * s, s, "c");
    } else if (ph === "Error") {
      for (const ex of [1, 5]) { this.rect(vx + ex * s, vy, s, s, "3"); this.rect(vx + (ex + 1) * s, vy + s, s, s, "3"); this.rect(vx + ex * s, vy + 2 * s, s, s, "3"); this.rect(vx + (ex + 1) * s, vy, s, s, "3"); this.rect(vx + (ex + 1) * s, vy + 2 * s, s, s, "3"); }
    }
    const name = v.aiName.toUpperCase();
    if (ph === "Idle") { this.text(`PREGÚNTALE A ${name}`, 80, 68, "7", 1, "center"); this.text("MANTÉN Y HABLA", 80, 80, "a", 1, "center"); }
    if (ph === "Recording") this.text("TE ESCUCHO...", 80, 70, "4", 1, "center");
    if (ph === "Thinking") this.text("PENSANDO" + ".".repeat(Math.floor(t / 300) % 4), 50, 70, "8");
    this.hints("", "SALIR", "");
    if (!["Speaking", "Answer", "Error"].includes(ph)) return;
    return () => {
      const c = this.ctx;
      c.fillStyle = ART.palette["7"]; c.beginPath(); c.roundRect(10, 132, 300, 88, 12); c.fill();
      c.beginPath(); c.moveTo(150, 132); c.lineTo(160, 120); c.lineTo(170, 132); c.fill();
      if (v.question) this.hiText(`Tú: ${v.question}`.slice(0, 44), 22, 146, 13, ART.palette.a);
      const lines = wrapLines(this, v.answer, 276, 15);
      const shown = 3, scroll = lines.length > shown ? Math.min(lines.length - shown, Math.floor((t - v.askPhaseMs) / 2600)) : 0;
      lines.slice(scroll, scroll + shown).forEach((ln, i) => this.hiText(ln, 22, (v.question ? 166 : 152) + i * 19, 15, ART.palette.b));
      if (ph !== "Speaking") this.hiText("Mantén para otra pregunta", 160, 228, 12, ART.palette.a, "center");
    };
  }

  strip(app) {
    const v = app.vm, b = v.bond, t = v.nowMs;
    this.rect(0, 93, 160, 15, "0"); this.rect(0, 93, 160, 1, "2");
    this.sprite("city", 2, 98); this.sprite("mountains", 146, 100);
    const toBogota = b.trips % 2 === 0, p = b.pos / 1000;
    const rx = Math.round(toBogota ? A.lerp(14, 134, p) : A.lerp(134, 14, p));
    for (let x = 15; x < 144; x += 3) this.rect(x, 101, 1, 1, (toBogota ? x < rx : x > rx + 10) ? "4" : "2");
    if (app.reveal.length) {
      this.sprite("gift", 74, 94 - (Math.floor(t / 250) % 2));
      if (Math.floor(t / 400) % 2) this.text("¡ABRE!", 98, 97, "4");
      return;
    }
    const y = 99 + Math.round(Math.sin(t / 300));
    if (b.mode === "paused") { this.sprite("rocket", rx, y, 1, !toBogota); this.text("PAUSA", 80, 95, "a", 1, "center"); return; }
    const flame = 1 + Math.floor(b.fuel / 25) + (Math.floor(t / 90) % 2);
    for (let i = 0; i < flame; i++) this.rect(toBogota ? rx + 1 - i : rx + 10 + i, y + 2, 1, 1, i < 2 ? "4" : "9");
    this.sprite("rocket", rx, y, 1, !toBogota);
    if (b.mode === "visit") this.text("♥", rx + 3, y - 8, "3");
    if (b.waiting && Math.floor(t / 500) % 2) this.text("¡LISTO!", 80, 95, "4", 1, "center");
  }

  gift(app) {
    const v = app.vm, t = v.nowMs, e = t - v.screenSinceMs;
    if (e < 1600) {
      const y = Math.round(A.lerp(-40, 34, A.easeOutBack(A.progress(v.screenSinceMs, t, 600))));
      const shake = e > 600 ? Math.round(Math.sin(t / 25) * (1 + (e - 600) / 300)) : 0;
      this.sprite("gift", 58 + shake, y, 4);
      this.text("¡UN REGALO!", 80, 16, "4", 1, "center");
      return;
    }
    if (e < 1800) for (let r = 4; r < 70; r += 9) this.ring(80, 52, r + Math.floor((e - 1600) / 6), "4");
    this.text("¡GANASTE UN VALE!", 80, 14, "4", 1, "center");
    if (e >= 1800 && Math.floor(t / 600) % 3 !== 2) this.text("TOCA PARA GUARDAR", 80, 104, "7", 1, "center");
    const c = app.coupon(v.giftId);
    if (e < 1800 || !c) return;
    return () => this.couponCard(c, Math.round(A.lerp(240, 34, A.easeOutBack(A.progress(v.screenSinceMs + 1800, t, 450)))));
  }

  walletScreen(app) {
    const v = app.vm, w = app.wallet();
    if (!w.length) {
      this.sprite("gift", 69, 30, 2);
      this.text("AÚN NO HAY VALES", 80, 60, "7", 1, "center");
      this.text("¡SIGAN HABLANDO!", 80, 72, "a", 1, "center");
      this.hints("", "VOLVER", "");
      return;
    }
    for (let r = 0; r < L.inboxRows; r++) {
      const i = v.walletPage * L.inboxRows + r, c = w[i];
      if (!c) break;
      const y = 13 + r * 23, used = c.state === "used";
      this.rect(3, y, 154, 21, v.pressedRow === i ? "2" : "1");
      this.sprite("gift", 6, y + 6);
      this.text([...c.title].length > 21 ? [...c.title].slice(0, 21).join("") + "." : c.title, 21, y + 4, used ? "a" : "7");
      const state = used ? "USADO" : c.state === "pending" ? "ESPERANDO" : "LISTO";
      this.text(`${c.tag === "abuela" ? "CON LA ABUELA" : "CON PAPÁ"} - ${state}`, 21, y + 13, used ? "a" : c.state === "pending" ? "4" : "5");
    }
    const pages = app.walletPages();
    if (pages > 1) for (let p = 0; p < pages; p++) this.rect(80 - pages * 3 + p * 6, 106, 3, 2, p === v.walletPage ? "4" : "a");
    this.hints(v.walletPage > 0 ? "< ANTES" : "", "VOLVER", v.walletPage + 1 < pages ? "MÁS >" : "");
  }

  couponView(app) {
    const v = app.vm, c = app.coupon(v.couponId);
    if (!c) return;
    const papa = app.cfg.role === "papa";
    if (c.state === "pending") {
      if (papa) this.text("QUIERE USARLO: RESPONDE EN LA APP", 80, 98, "4", 1, "center");
      else if (Math.floor(v.nowMs / 500) % 2) this.text(`ESPERANDO A ${app.cfg.peerName.toUpperCase()}...`, 80, 98, "4", 1, "center");
    } else if (c.state === "used") this.text(papa ? "YA LO USÓ" : "¡YA LO USASTE!", 80, 98, "a", 1, "center");
    else if (papa) this.text("LO TIENE GUARDADO", 80, 98, "5", 1, "center");
    this.hints("", "VOLVER", "");
    return () => {
      this.couponCard(c, 26);
      const cx = this.ctx;
      if (c.state === "wallet" && !papa) {
        cx.fillStyle = ART.palette[v.pressedRow === -3 ? "c" : "3"]; cx.beginPath(); cx.roundRect(L.useX0, L.useY0, L.useX1 - L.useX0, L.useY1 - L.useY0, 10); cx.fill();
        this.hiText("USAR ESTE VALE", 160, (L.useY0 + L.useY1) / 2, 16, ART.palette["7"], "center", 700);
      }
      if (c.state === "used") {
        cx.save(); cx.translate(245, 135); cx.rotate(-0.2); cx.strokeStyle = ART.palette["3"]; cx.lineWidth = 3; cx.strokeRect(-45, -15, 90, 30);
        this.hiText("USADO", 0, 0, 18, ART.palette["3"], "center", 700); cx.restore();
      }
    };
  }

  couponCard(c, y) {
    const cx = this.ctx, x = 20, w = 280, h = 148;
    cx.fillStyle = ART.palette["7"]; cx.beginPath(); cx.roundRect(x, y, w, h, 10); cx.fill();
    cx.fillStyle = ART.palette["0"];
    for (const nx of [x, x + w]) { cx.beginPath(); cx.arc(nx, y + h / 2, 10, 0, Math.PI * 2); cx.fill(); }
    cx.fillStyle = ART.palette.a; for (let dx = x + 16; dx < x + w - 16; dx += 8) cx.fillRect(dx, y + 30, 4, 1);
    this.hiText("VALE POR:", x + 16, y + 17, 13, ART.palette.a, "left", 700);
    const tier = { common: 0, special: 1, rare: 2 }[c.tier] || 0;
    cx.fillStyle = ART.palette["4"]; for (let i = 0; i <= tier; i++) { cx.beginPath(); cx.arc(x + w - 18 - i * 12, y + 17, 4, 0, Math.PI * 2); cx.fill(); }
    const lines = wrapLines(this, c.title, w - 32, 22).slice(0, 3), top = y + 74 - lines.length * 14 + 14;
    lines.forEach((ln, i) => this.hiText(ln, x + w / 2, top + i * 28, 22, ART.palette.b, "center", 700));
    this.hiText(c.tag === "abuela" ? "Con la abuela" : "Con Papá", x + w / 2, y + h - 18, 13, ART.palette.c, "center", 700);
    if (c.note && c.state === "wallet") this.hiText(`Papá: ${c.note}`, 160, Math.min(182, y + h + 2), 13, ART.palette.a, "center");
  }

  // Papá's C: mirrors Renderer::usageScreen and usagePanel.
  usageScreen(app) {
    const v = app.vm, u = v.usage;
    this.text("USO DE LA IA HOY", 80, 14, "4", 1, "center");
    if (!u.loaded) this.text(u.failed ? "NO SE PUDO LEER" : "CARGANDO...", 80, 56, u.failed ? "3" : "7", 1, "center");
    this.hints("", "SALIR", "");
    if (!u.loaded) return null;
    return () => {
      const c = this.ctx, x = 14, w = 292, grouped = (n) => Number(n).toLocaleString("es-CO");
      c.fillStyle = ART.palette["1"]; c.beginPath(); c.roundRect(8, 46, 304, 154, 10); c.fill();
      this.hiText(grouped(u.today), x + 6, 64, 24, ART.palette["7"], "left", 700);
      this.hiText(`de ${grouped(u.free)} gratis`, x + 14 + this.hiWidth(grouped(u.today), 24), 66, 14, ART.palette.a);
      const bx = x + 4, by = 80, bw = w - 8, bh = 14, f = u.free > 0 ? Math.min(1, u.today / u.free) : 0;
      c.fillStyle = ART.palette.b; c.beginPath(); c.roundRect(bx, by, bw, bh, 5); c.fill();
      if (f > 0) { c.fillStyle = ART.palette[f < 0.6 ? "5" : f < 0.86 ? "4" : "3"]; c.beginPath(); c.roundRect(bx, by, Math.max(8, bw * f), bh, 5); c.fill(); }
      if (u.free > 0 && u.reserve > 0) { c.fillStyle = ART.palette["7"]; c.fillRect(bx + (bw * (u.free - u.reserve)) / u.free, by - 3, 2, bh + 6); }
      this.hiText(`${Math.round(f * 100)}% de lo gratis de hoy`, x + 6, 106, 12, ART.palette["7"]);
      this.hiText(`Chispa hoy: ${u.questions} de ${u.dailyLimit} preguntas`, x + 6, 126, 14, ART.palette["7"]);
      this.hiText(`Este mes: US$${Math.floor(u.monthCents / 100)}.${String(u.monthCents % 100).padStart(2, "0")}`, x + 6, 146, 14, ART.palette[u.monthCents > 500 ? "4" : "5"]);
      this.hiText(u.monthCents > 500 ? "(más de los 5 del plan)" : "(solo el plan)", x + 172, 147, 12, ART.palette.a);
      const left = u.resetsAt > 0 && v.nowEpoch > 0 ? u.resetsAt - v.nowEpoch : -1;
      if (left >= 0) this.hiText(`Se renueva en ${Math.floor(left / 3600)} h ${String(Math.floor(left / 60) % 60).padStart(2, "0")} min`, x + 6, 166, 12, ART.palette.a);
      this.hiText("Chispa para antes de la línea blanca", x + 6, 184, 12, ART.palette.a);
    };
  }

  calling(app) {
    const v = app.vm, t = v.nowMs, e = t - v.screenSinceMs;
    for (let i = 0; i < 3; i++) { const r = 24 + ((Math.floor(e / 40) + i * 12) % 36); this.ring(80, 50, r, r < 44 ? "5" : "2"); }
    this.circle(80, 50, 22, "5");
    this.sprite("phone", 68, 38, 2);
    this.text(`LLAMANDO A ${app.cfg.peerName.toUpperCase()}${".".repeat(Math.floor(t / 400) % 4)}`, 80, 82, "7", 1, "center");
    this.hints("", "COLGAR", "");
  }

  ringing(app) {
    const v = app.vm, t = v.nowMs;
    this.text(`¡${app.cfg.peerName.toUpperCase()} TE LLAMA!`, 80, Math.round(A.lerp(-12, 14, A.easeOutBack(A.progress(v.screenSinceMs, t, 350)))), "4", 1, "center");
    this.circle(80, 50, 25 + Math.round(A.breathe(t, 700) * 3), "2");
    this.circle(80, 50, 23, "5");
    this.sprite("phone", 68 + Math.round(Math.sin(t / 30) * (Math.floor(t / 600) % 2 ? 2 : 0)), 38, 2);
    if (Math.floor(t / 500) % 3 !== 2) this.text("TOCA PARA CONTESTAR", 80, 82, "7", 1, "center");
    this.hints("", "NO CONTESTAR", "");
  }

  inCall(app) {
    const v = app.vm, t = v.nowMs, secs = Math.floor((t - v.callConnectedMs) / 1000);
    this.text("EN LLAMADA", 6, 14, "5");
    this.text(`${Math.floor(secs / 60)}:${String(secs % 60).padStart(2, "0")}`, 154, 14, "a", 1, "right");
    if (v.floor === "None" || v.floor === "Requested") {
      this.circle(80, 50, 24, v.floor === "None" ? "5" : "4");
      this.sprite("mic", 70, 36, 2);
      this.text(v.floor === "None" ? "MANTÉN PARA HABLAR" : "UN MOMENTO...", 80, 82, v.floor === "None" ? "7" : "4", 1, "center");
    } else if (v.floor === "Mine") {
      this.circle(80, 50, 26 + Math.round(A.breathe(t, 600) * 2), "c");
      this.circle(80, 50, 24, "3");
      this.sprite("mic", 70, 36, 2);
      this.text("SUELTA PARA ESCUCHAR", 80, 82, "7", 1, "center");
      const lv = v.levels;
      for (let i = 0; i < 20; i++) { const h = 1 + Math.round((lv[lv.length - 20 + i] || 0) * 10); this.rect(40 + i * 4, 98 - Math.floor(h / 2), 2, h, "3"); }
    } else {
      this.sprite("speaker", 30, 34, 3);
      for (let i = 0; i < 8; i++) {
        const l = v.peerLevel * (0.6 + 0.4 * Math.abs(Math.sin(t / (80 + i * 17) + i))), h = 2 + Math.round(A.clamp01(l) * 30);
        this.rect(78 + i * 7, 50 - Math.floor(h / 2), 5, h, i % 2 ? "5" : "6");
      }
      this.text(`${app.cfg.peerName.toUpperCase()} ESTÁ HABLANDO`, 80, 82, "5", 1, "center");
    }
    this.hints("", "COLGAR", "");
  }

  setupTitle(s) { this.rect(0, 0, 160, 11, "b"); this.text(s, 80, 2, "4", 1, "center"); }

  wifiList(app) {
    const v = app.vm, t = v.nowMs;
    this.setupTitle("ELIGE TU WI-FI");
    if (v.scanning) {
      for (let i = 0; i < 8; i++) { const a = (i / 8) * Math.PI * 2 + t / 200; this.rect(80 + Math.round(Math.cos(a) * 8), 50 + Math.round(Math.sin(a) * 8), 2, 2, i === 0 ? "4" : "a"); }
      this.text("BUSCANDO REDES...", 80, 70, "7", 1, "center");
      return;
    }
    const rows = [];
    for (let r = 0; r < L.wifiRows; r++) {
      const i = v.wifiPage * L.wifiRows + r, n = v.networks[i];
      if (!n) break;
      const y = 13 + r * 18;
      this.rect(3, y, 154, 16, v.pressedRow === i ? "2" : "1");
      const bars = n.rssi > -60 ? 3 : n.rssi > -75 ? 2 : 1;
      for (let b = 0; b < 3; b++) this.rect(144 + b * 3, y + 12 - (b + 1) * 3, 2, (b + 1) * 3, b < bars ? "7" : "2");
      if (n.secure) this.sprite("lock", 134, y + 5);
      rows.push([n.ssid, y]);
    }
    if (!v.networks.length) this.text("NO HAY REDES", 80, 50, "a", 1, "center");
    this.hints("BUSCAR", "SALIR", app.wifiPages() > 1 ? "MÁS" : "");
    return () => rows.forEach(([s, y]) => this.hiText(s.slice(0, 26), 16, y * 2 + 16, 15, ART.palette["7"]));
  }

  wifiPass(app) {
    const v = app.vm, kb = app.kb, t = v.nowMs;
    this.setupTitle("ESCRIBE LA CLAVE");
    return () => {
      const c = this.ctx;
      this.hiText(v.wifiSsid, 160, 34, 14, ART.palette.a, "center");
      c.fillStyle = ART.palette["7"]; c.beginPath(); c.roundRect(10, 46, 300, 40, 8); c.fill();
      const shown = kb.text.length > 24 ? "…" + kb.text.slice(-23) : kb.text;
      this.hiText(shown + (Math.floor(t / 500) % 2 ? "|" : ""), 20, 66, 18, ART.palette.b);
      for (let r = 0; r < 4; r++) {
        const row = kb.row(r), x0 = KB.rowX(row.length);
        for (let i = 0; i < row.length; i++) {
          const code = row.charCodeAt(i), pressed = v.pressedRow === code;
          c.fillStyle = ART.palette[pressed ? "2" : "1"]; c.beginPath(); c.roundRect(x0 + i * 32 + 1, KB.top + r * 26 + 1, 30, 24, 4); c.fill();
          this.hiText(row[i], x0 + i * 32 + 16, KB.top + r * 26 + 13, 15, ART.palette["7"], "center");
        }
      }
      const labels = { [KB.SHIFT]: kb.page === 1 ? "abc" : "ABC", [KB.PAGE]: kb.page === 2 ? "abc" : "#+=", 32: "espacio", [KB.DEL]: "borrar", [KB.OK]: "OK" };
      for (const code of [KB.SHIFT, KB.PAGE, 32, KB.DEL, KB.OK]) {
        const [a, b] = KB.span(code);
        c.fillStyle = ART.palette[code === KB.OK ? "4" : v.pressedRow === code ? "2" : "1"]; c.beginPath(); c.roundRect(a + 1, KB.bottomY + 1, b - a - 2, KB.bottomH - 3, 4); c.fill();
        this.hiText(labels[code], (a + b) / 2, KB.bottomY + 14, 13, ART.palette[code === KB.OK ? "b" : "7"], "center", code === KB.OK ? 700 : 400);
      }
    };
  }

  wifiJoin(app) {
    const v = app.vm, t = v.nowMs;
    this.setupTitle("WI-FI");
    if (v.join === "Joining") {
      for (let i = 0; i < 8; i++) { const a = (i / 8) * Math.PI * 2 + t / 200; this.rect(80 + Math.round(Math.cos(a) * 10), 46 + Math.round(Math.sin(a) * 10), 2, 2, i === 0 ? "4" : "a"); }
      this.text("CONECTANDO...", 80, 70, "7", 1, "center");
    } else if (v.join === "Ok") {
      this.circle(80, 46, 14, "5");
      this.line(73, 46, 78, 52, "b"); this.line(78, 52, 88, 40, "b"); this.line(73, 47, 78, 53, "b"); this.line(78, 53, 88, 41, "b");
      this.text("¡CONECTADO!", 80, 70, "5", 1, "center");
    } else {
      this.circle(80, 46, 14, "3");
      this.line(74, 40, 86, 52, "7"); this.line(86, 40, 74, 52, "7");
      this.text("NO SE PUDO CONECTAR", 80, 70, "3", 1, "center");
      this.text("TOCA PARA REVISAR LA CLAVE", 80, 84, "7", 1, "center");
    }
    return () => this.hiText(v.wifiSsid, 160, 186, 15, ART.palette.a, "center");
  }

  updating(app) {
    const v = app.vm;
    this.setupTitle("ACTUALIZANDO");
    this.rect(20, 56, 120, 6, "1");
    this.rect(20, 56, Math.round(120 * v.updateProgress), 6, "5");
    this.text("NO LO APAGUES", 80, 72, "7", 1, "center");
  }
}

function wrapLines(r, text, maxW, size) {
  const words = String(text || "").split(/\s+/).filter(Boolean), lines = [];
  let line = "";
  for (const w of words) {
    const cand = line ? line + " " + w : w;
    if (r.hiWidth(cand, size) <= maxW) line = cand; else { if (line) lines.push(line); line = w; }
  }
  if (line) lines.push(line);
  return lines;
}

function timeAgoEs(s) {
  if (s < 60) return "HACE UN MOMENTO";
  if (s < 3600) return `HACE ${Math.floor(s / 60)} MIN`;
  if (s < 86400) return `HACE ${Math.floor(s / 3600)} H`;
  return s < 172800 ? "AYER" : `HACE ${Math.floor(s / 86400)} DÍAS`;
}

// ======================================================================
// The simulated world: two devices, the relay, R2 storage, Workers AI.
// ======================================================================
const $ = (s) => document.querySelector(s);
const TZ = { papa: "America/Toronto", hijo: "America/Bogota" };
const net = { online: { papa: false, hijo: false }, latency: 180 };
const r2 = new Map();  // voice id -> { bytes, ttsText }
let simOffset = 0;      // fast-forward
const simNow = () => Date.now() + simOffset;
const devices = {};
let sample = null, audioCtx = null;
const actx = () => (audioCtx = audioCtx || new (window.AudioContext || window.webkitAudioContext)());
const nowMs = () => Math.floor(performance.now());
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const roleName = (r) => (r === "papa" ? "Montréal" : "Bogotá");

function minuteIn(tz) {
  const p = new Intl.DateTimeFormat("en-US", { timeZone: tz, hour: "numeric", minute: "numeric", hourCycle: "h23" }).formatToParts(new Date());
  const g = (t) => +p.find((x) => x.type === t).value;
  return (g("hour") % 24) * 60 + g("minute");
}

function log(dir, text, cls) {
  const div = document.createElement("div");
  if (cls === "note") { div.className = "note"; div.textContent = text; }
  else { const d = document.createElement("span"); d.className = `dir ${cls}`; d.textContent = dir + "  "; div.append(d, document.createTextNode(text)); }
  $("#log").append(div);
  while ($("#log").children.length > 250) $("#log").firstChild.remove();
  $("#log").scrollTop = $("#log").scrollHeight;
}

// ---- packets along the arc
const arcPath = $("#arcPath");
function flyPacket(role, toRelay, glyph) {
  if (matchMedia("(prefers-reduced-motion: reduce)").matches || !arcPath.getBoundingClientRect().width) return;
  const len = arcPath.getTotalLength(), a = role === "papa" ? 0.18 : 0.82, [s, e] = toRelay ? [a, 0.5] : [0.5, a];
  const el = document.createElementNS("http://www.w3.org/2000/svg", "text");
  el.textContent = glyph; el.setAttribute("text-anchor", "middle"); el.setAttribute("dominant-baseline", "central");
  el.setAttribute("font-size", 13); el.setAttribute("fill", toRelay ? "var(--pink)" : "var(--mint)");
  $("#packets").append(el);
  const svg = $("#arc"), vb = svg.viewBox.baseVal, box = svg.getBoundingClientRect(), sx = vb.width / box.width, sy = vb.height / box.height;
  el.setAttribute("transform", `scale(${sx} ${sy})`);
  const start = performance.now(), dur = Math.max(250, net.latency);
  (function step(now) {
    const p = Math.min(1, (now - start) / dur), pt = arcPath.getPointAtLength((s + (e - s) * A.easeOutCubic(p)) * len);
    el.setAttribute("x", pt.x / sx); el.setAttribute("y", pt.y / sy);
    if (p < 1) requestAnimationFrame(step); else el.remove();
  })(start);
}
function glyphFor(text) {
  try { const o = JSON.parse(text); if (o.t === "call") return "☎"; if (o.t === "msg") return o.kind === "heart" ? "♥" : o.kind === "voice" ? "♪" : "✉"; if (o.t === "ack") return "✓"; if (o.t === "cfg") return "⚙"; if (o.t === "coupon" || o.t === "redeem") return "🎁"; } catch {}
  return "•";
}

// ---- relay
const relay = new RelayCore({
  store: new MemoryStore(),
  now: simNow,
  transport: {
    send(role, text) {
      if (!net.online[role]) return false;
      const quiet = text.startsWith('{"v":1,"t":"bond"');  // hourly snapshots: too chatty to log
      if (!quiet) { log(`relay → ${roleName(role)}`, text, "from-relay"); flyPacket(role, false, glyphFor(text)); }
      setTimeout(() => net.online[role] && devices[role].app.onFrame(text, nowMs()), net.latency);
      return true;
    },
    sendBinary(role, bytes) {
      if (!net.online[role]) return false;
      setTimeout(() => devices[role] && devices[role].callRx.push(bytes), net.latency);
      return true;
    },
    isOnline: (role) => !!net.online[role],
  },
  log: (m) => log("", `relay: ${m}`, "note"),
});

// ---- the Worker's HTTP endpoints, simulated
const worker = {
  async uploadVoice(role, id, bytes, ttsText = "") {
    const info = adpcmInfo(bytes);
    log(`${role === "phone" ? "phone" : roleName(role)} → POST /voice`, `X-Id: ${id}, ${(bytes.length / 1024).toFixed(1)} KB, ${info.ms} ms${ttsText ? ", tts" : ""}`, "to-relay");
    flyPacket(role === "phone" ? "papa" : role, true, "♪");
    await wait(net.latency + bytes.length / 400);  // ~400 KB/s upload
    r2.set(id, { bytes, ttsText });
    return relay.voiceUploaded(role === "phone" ? "papa" : role, { id, ms: info.ms, tts: !!ttsText });
  },
  async getVoice(role, id) {
    log(`${roleName(role)} → GET /voice/${id}`, "", "to-relay");
    await wait(net.latency * 2);
    return r2.get(id) || null;
  },
  async ask(role, bytes, heard) {
    log(`${roleName(role)} → POST /ask`, `${(bytes.length / 1024).toFixed(1)} KB of audio`, "to-relay");
    flyPacket(role, true, "?");
    const check = await relay.aiCheck(role);
    const settings = await relay.settings();
    if (!check.ok) return { status: check.reason, question: "", answer: SPOKEN[check.reason] };
    const r = await runAsk(simAiDeps(heard), { wav: null, name: settings.ai_name });
    await relay.aiLog({ role, status: r.status, q: r.question, a: r.answer });
    renderAiLog();
    return r;
  },
};

// Chispa in the simulator: real Claude via the page's `sample` capability, with
// the same child-safety system prompt and two-way safety check as production.
function simAiDeps(heard) {
  const demo = { "¿Por qué el cielo es azul?": "La luz del sol tiene todos los colores. Cuando entra al aire, el azul rebota para todos lados, ¡por eso vemos el cielo azul!" };
  return {
    transcribe: async () => heard,
    chat: async (system, q) => {
      if (!sample) return demo[q] || "En el simulador no tengo IA conectada, pero en tu dispositivo te respondería de verdad.";
      const r = await sample(`${system}\n\nPregunta del niño: "${q}"\n\nResponde solo con lo que dirías en voz alta.`, { modelTier: "quick", cache: false });
      return r.text;
    },
    guard: async (q, a) => {
      if (!sample) return { safe: true };
      const what = a === undefined ? `esta pregunta de un niño de 8 años: "${q}"` : `esta respuesta a un niño de 8 años: "${a}"`;
      const r = await sample.json(`Eres un filtro de seguridad infantil. ¿Es apropiado y seguro responder ${what}? Contesta solo JSON: {"safe": true} o {"safe": false}.`, { modelTier: "quick", cache: false });
      return { safe: r && r.safe === true };
    },
    speak: async (text) => new TextEncoder().encode(text),  // the device speaks it with speechSynthesis
  };
}

// ---- audio helpers
function chiptune(notes) {
  if (!$("#sound").checked) return;
  const c = actx();
  let t = c.currentTime;
  for (const [f, ms] of notes) {
    const o = c.createOscillator(), g = c.createGain();
    o.type = "square"; o.frequency.value = f;
    g.gain.setValueAtTime(0.0001, t); g.gain.exponentialRampToValueAtTime(0.05, t + 0.005); g.gain.exponentialRampToValueAtTime(0.0001, t + ms / 1000);
    o.connect(g).connect(c.destination); o.start(t); o.stop(t + ms / 1000 + 0.02);
    t += ms / 1000;
  }
}
const CHIMES = { PowerOff: [[784, 90], [659, 90], [523, 90], [392, 260]], Ring: [[1047, 110], [1319, 110], [1047, 110], [1319, 160]], Ringback: [[440, 380]], Incoming: [[659, 90], [988, 90], [1319, 180]], Sent: [[784, 60], [1175, 90]], Seen: [[1047, 70], [1568, 120]], LevelUp: [[523, 80], [659, 80], [784, 80], [1047, 200]], Error: [[330, 120], [220, 200]], RecStart: [[880, 50]] };

// Placeholder "voice" when the microphone isn't available: a little chiptune babble.
function babble(ms) {
  const n = Math.floor((ms / 1000) * VOICE_RATE), pcm = new Int16Array(n), rng = new Rng(n);
  let f = 300;
  for (let i = 0; i < n; i++) {
    if (i % 1600 === 0) f = 220 + (rng.next() % 300);
    const env = Math.sin(((i % 1600) / 1600) * Math.PI);
    pcm[i] = Math.round(Math.sin((2 * Math.PI * f * i) / VOICE_RATE) * 6000 * env);
  }
  return pcm;
}

class Mic {
  constructor(onLevel) { this.onLevel = onLevel; }
  async start() {
    this.chunks = []; this.rate = 16000; this.real = false; this.started = nowMs();
    try {
      this.stream = await navigator.mediaDevices.getUserMedia({ audio: true });
      const c = actx(); await c.resume();
      this.rate = c.sampleRate;
      this.src = c.createMediaStreamSource(this.stream);
      this.proc = c.createScriptProcessor(2048, 1, 1);
      this.proc.onaudioprocess = (e) => {
        const d = e.inputBuffer.getChannelData(0);
        this.chunks.push(new Float32Array(d));
        let s = 0; for (let i = 0; i < d.length; i += 8) s += d[i] * d[i];
        this.onLevel(Math.min(1, Math.sqrt(s / (d.length / 8)) * 6));
      };
      this.src.connect(this.proc); this.proc.connect(c.destination);
      this.real = true;
    } catch {
      this.timer = setInterval(() => this.onLevel(0.2 + Math.random() * 0.6), 60);
    }
  }
  stop() {
    clearInterval(this.timer);
    if (this.real) {
      this.proc.disconnect(); this.src.disconnect(); this.stream.getTracks().forEach((t) => t.stop());
      const all = new Float32Array(this.chunks.reduce((n, c) => n + c.length, 0));
      let o = 0; for (const c of this.chunks) { all.set(c, o); o += c.length; }
      return toVoicePcm(all, this.rate);
    }
    return babble(nowMs() - this.started);
  }
}

// ---- live call audio: 40 ms chunks, the same codec and relay path as the device
class CallTx {
  constructor(dev) { this.dev = dev; this.on = false; }
  async start() {
    this.on = true; this.stream = newStream(); this.held = []; this.buf = []; this.fake = false;
    try {
      this.media = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true } });
      const c = actx(); await c.resume();
      if (!this.on) { this.media.getTracks().forEach((t) => t.stop()); return; }
      this.src = c.createMediaStreamSource(this.media);
      this.proc = c.createScriptProcessor(2048, 1, 1);
      this.proc.onaudioprocess = (e) => {
        for (const v of toVoicePcm(e.inputBuffer.getChannelData(0), c.sampleRate)) this.buf.push(v);
        while (this.buf.length >= CALL_CHUNK_SAMPLES) this.chunk(Int16Array.from(this.buf.splice(0, CALL_CHUNK_SAMPLES)));
      };
      this.src.connect(this.proc); this.proc.connect(c.destination);
    } catch {
      this.fake = true;  // no microphone here: stream a placeholder babble instead
      let n = 0;
      const voice = babble(60000);
      this.timer = setInterval(() => { this.chunk(voice.subarray(n, n + CALL_CHUNK_SAMPLES)); n = (n + CALL_CHUNK_SAMPLES) % (voice.length - CALL_CHUNK_SAMPLES); }, 40);
    }
  }
  chunk(pcm) {
    const app = this.dev.app, bytes = adpcmEncodeChunk(this.stream, pcm);
    let sum = 0; for (let i = 0; i < pcm.length; i += 4) sum += pcm[i] * pcm[i];
    app.onMicLevel(Math.sqrt(sum / (pcm.length / 4)) / 6000);
    const send = (b) => setTimeout(() => net.online[this.dev.role] && relay.receiveAudio(this.dev.role, b), net.latency);
    if (app.vm.floor === "Mine") { this.held.splice(0).forEach(send); send(bytes); }
    else if (app.vm.floor === "Requested" && this.held.length < 25) this.held.push(bytes);
  }
  stop() {
    this.on = false;
    clearInterval(this.timer);
    if (this.proc) { this.proc.disconnect(); this.src.disconnect(); this.media.getTracks().forEach((t) => t.stop()); this.proc = null; }
  }
}

class CallRx {
  constructor(dev) { this.dev = dev; this.next = 0; this.quietTimer = null; }
  push(bytes) {
    const app = this.dev.app;
    if (app.vm.screen !== "InCall") return;
    const d = adpcmDecodeChunk(bytes);
    if (!d) return;
    let sum = 0; for (let i = 0; i < d.pcm.length; i += 4) sum += d.pcm[i] * d.pcm[i];
    app.onPeerLevel(Math.sqrt(sum / (d.pcm.length / 4)) / 6000);
    clearTimeout(this.quietTimer);
    this.quietTimer = setTimeout(() => app.onPeerLevel(0), 300);
    const c = actx(), buf = c.createBuffer(1, d.pcm.length, VOICE_RATE), ch = buf.getChannelData(0);
    for (let i = 0; i < d.pcm.length; i++) ch[i] = d.pcm[i] / 32768;
    const src = c.createBufferSource(); src.buffer = buf;
    const g = c.createGain(); g.gain.value = $("#sound").checked ? 1 : 0;
    src.connect(g).connect(c.destination);
    if (this.next < c.currentTime) this.next = c.currentTime + 0.16;  // jitter buffer after a gap
    src.start(this.next);
    this.next += buf.duration;
  }
  reset() { this.next = 0; }
}

// ---- devices
function makeDevice(role) {
  const app = new App({ role, peerName: role === "papa" ? "Nico" : "Papá", quietStartMin: role === "papa" ? 23 * 60 : 20 * 60 + 30 }, role === "papa" ? 11 : 22);
  app.vm.battery = role === "papa" ? 100 : 76; app.vm.charging = role === "papa";
  const canvas = $(`#scr-${role}`), body = $(`#dev-${role}`);
  const dev = { role, app, canvas, body, renderer: new PixelRenderer(canvas), cache: new Map(), player: null, recognition: null, heard: "" };
  dev.mic = new Mic((l) => app.onMicLevel(l));
  dev.callTx = new CallTx(dev);
  dev.callRx = new CallRx(dev);
  devices[role] = dev;

  const toLocal = (e) => { const r = canvas.getBoundingClientRect(); return [((e.clientX - r.left) / r.width) * 320, ((e.clientY - r.top) / r.height) * 240]; };
  let down = false, last = [0, 0];
  canvas.addEventListener("pointerdown", (e) => {
    canvas.setPointerCapture(e.pointerId);
    if (dev.off) {  // the power button, in the simulator: tap the dark screen
      dev.off = false; app.boot(nowMs());
      if ($(`#net-${role}`).checked) setOnline(role, true);
      return;
    }
    down = true; last = toLocal(e); app.onTouch("Down", ...last, nowMs());
  });
  canvas.addEventListener("pointermove", (e) => { if (down) { last = toLocal(e); app.onTouch("Move", ...last, nowMs()); } });
  const up = (e) => { if (!down) return; down = false; if (e.clientX !== undefined) last = toLocal(e); app.onTouch("Up", ...last, nowMs()); };
  canvas.addEventListener("pointerup", up);
  canvas.addEventListener("pointercancel", up);
  canvas.addEventListener("keydown", (e) => { if ((e.key === " " || e.key === "Enter") && !e.repeat) { e.preventDefault(); app.onTouch("Down", L.btnX, L.btnY, nowMs()); } });
  canvas.addEventListener("keyup", (e) => { if (e.key === " " || e.key === "Enter") { e.preventDefault(); app.onTouch("Up", L.btnX, L.btnY, nowMs()); } });
  return dev;
}

function buzz(dev, kind) {
  if (matchMedia("(prefers-reduced-motion: reduce)").matches) return;
  dev.body.classList.remove("buzz-tap", "buzz-strong", "buzz-beat");
  void dev.body.offsetWidth;
  dev.body.classList.add(kind === "Heartbeat" ? "buzz-beat" : kind === "Strong" ? "buzz-strong" : "buzz-tap");
}

function stopPlayback(dev) {
  if (dev.player) { try { dev.player.stop(); } catch {} clearInterval(dev.player.timer); dev.player = null; }
  if (dev.speaking) { speechSynthesis.cancel(); dev.speaking = false; }
}

// Plays a stored note: recorded audio through WebAudio, typed notes through speech synthesis.
function playEntry(dev, entry, onProgress, onDone) {
  stopPlayback(dev);
  if (entry.ttsText) return speak(dev, entry.ttsText, onProgress, onDone);
  const d = adpcmDecode(entry.bytes);
  if (!d) return onDone(false);
  const c = actx(), buf = c.createBuffer(1, d.pcm.length, d.rate), ch = buf.getChannelData(0);
  for (let i = 0; i < d.pcm.length; i++) ch[i] = d.pcm[i] / 32768;
  const src = c.createBufferSource(); src.buffer = buf;
  const gain = c.createGain(); gain.gain.value = $("#sound").checked ? 1 : 0;
  src.connect(gain).connect(c.destination);
  const start = c.currentTime;
  src.onended = () => { if (dev.player === src) { clearInterval(src.timer); dev.player = null; onDone(true); } };
  src.timer = setInterval(() => onProgress((c.currentTime - start) / buf.duration), 80);
  dev.player = src;
  src.start();
}

function speak(dev, text, onProgress, onDone) {
  if (!("speechSynthesis" in window)) { const t0 = nowMs(), dur = 60 * text.length; const iv = setInterval(() => { const p = (nowMs() - t0) / dur; onProgress(p); if (p >= 1) { clearInterval(iv); onDone(true); } }, 80); return; }
  const u = new SpeechSynthesisUtterance(text);
  u.lang = "es-CO"; u.rate = 1.0; u.pitch = 1.15; u.volume = $("#sound").checked ? 1 : 0;
  const est = Math.max(1500, text.length * 65), t0 = nowMs();
  const iv = setInterval(() => onProgress(Math.min(0.98, (nowMs() - t0) / est)), 100);
  u.onend = u.onerror = () => { clearInterval(iv); dev.speaking = false; onProgress(1); onDone(true); };
  dev.speaking = true;
  speechSynthesis.cancel();
  speechSynthesis.speak(u);
}

function startRecognition(dev) {
  dev.heard = "";
  const SR = window.SpeechRecognition || window.webkitSpeechRecognition;
  if (!SR) return;
  try {
    const r = new SR(); r.lang = "es-CO"; r.interimResults = false;
    r.onresult = (e) => { dev.heard = [...e.results].map((x) => x[0].transcript).join(" "); };
    r.onerror = () => {};
    r.start(); dev.recognition = r;
  } catch {}
}

async function runEffects(dev) {
  const { app, role } = dev;
  for (const e of app.popEffects()) {
    switch (e.type) {
      case "SendFrame":
        if (!net.online[role]) break;
        log(`${roleName(role)} → relay`, e.frame, "to-relay");
        flyPacket(role, true, glyphFor(e.frame));
        setTimeout(() => net.online[role] && relay.receive(role, e.frame).then(updateStatus), net.latency);
        break;
      case "Vibrate": buzz(dev, e.arg); break;
      case "Chime": chiptune(CHIMES[e.arg] || CHIMES.Sent); break;
      case "Brightness": dev.bright = e.arg; break;
      case "PowerOff":
        dev.off = true;
        log("", `${roleName(role)} device switched off (tap its screen to turn it on)`, "note");
        setOnline(role, false);
        break;
      case "StartRec":
        stopPlayback(dev);
        if (e.arg === "Call") { dev.callTx.start(); break; }
        dev.mic.start();
        if (e.arg === "Ask") startRecognition(dev);
        break;
      case "StopRec": {
        if (e.arg === "Call") { dev.callTx.stop(); break; }
        const pcm = dev.mic.stop();
        if (dev.recognition) { try { dev.recognition.stop(); } catch {} dev.recognition = null; }
        if (!e.a) break;
        const bytes = adpcmEncode(pcm);
        if (e.arg === "Note") {
          const id = e.a;
          (async () => {
            let ok = false;
            while (!ok) {
              if (net.online[role]) ok = !(await worker.uploadVoice(role, id, bytes)).error;
              app.onUploadDone(id, ok, nowMs());
              if (!ok) await wait(3000);  // main.cpp retries the same way
            }
            updateStatus();
          })();
        } else {
          const id = e.a;
          (async () => {
            await wait(400);  // let the recognizer deliver its result
            const heard = dev.heard || $("#askText").value.trim();
            if (!net.online[role]) { app.onAskResult(id, false, "", "Sin conexión.", nowMs()); return; }
            const r = await worker.ask(role, bytes, heard);
            const ok = r.status !== "error";
            if (app.onAskResult(id, ok, r.question, r.answer, nowMs()) && ok) speak(dev, r.answer, (p) => app.onPlayProgress(p), (k) => app.onPlayDone(k, nowMs()));
          })();
        }
        break;
      }
      case "Fetch":
        if (!dev.cache.has(e.a)) worker.getVoice(role, e.a).then((entry) => entry && dev.cache.set(e.a, entry));
        break;
      case "Play": {
        const id = e.a;
        (async () => {
          const entry = dev.cache.get(id) || (await worker.getVoice(role, id));
          if (!entry) { app.onPlayDone(false, nowMs()); return; }
          dev.cache.set(id, entry);
          if (app.vm.screen !== "Player" || app.vm.playBlob !== id) return;
          playEntry(dev, entry, (p) => app.onPlayProgress(p), (ok) => app.onPlayDone(ok, nowMs()));
        })();
        break;
      }
      case "StopPlay": stopPlayback(dev); dev.callRx.reset(); break;
      case "ScanWifi":
        setTimeout(() => app.onWifiScan([
          { ssid: "Casa Abuela", rssi: -48, secure: true }, { ssid: "Casa Tía 5G", rssi: -66, secure: true },
          { ssid: "Vecinos_2.4", rssi: -79, secure: true }, { ssid: "Biblioteca Libre", rssi: -71, secure: false },
          { ssid: "Invitados", rssi: -84, secure: true }, { ssid: "Panadería", rssi: -88, secure: true },
        ]), 1300);
        break;
      case "JoinWifi":
        setTimeout(() => app.onWifiJoin(e.a !== "Casa Abuela" || e.b === "latido123", nowMs()), 1500);
        break;
      case "SaveWifi": log("", `${roleName(role)} saved Wi-Fi “${e.a}”`, "note"); break;
      case "FetchUsage":
        if (!net.online[role]) { setTimeout(() => app.onUsage({ failed: true }), net.latency); break; }
        log(`${roleName(role)} → GET /usage`, "", "to-relay");
        relay.usage().then((u) => setTimeout(() => app.onUsage({ failed: false, today: u.today, free: u.free, reserve: u.reserve, monthCents: u.month_cents,
          questions: u.questions, dailyLimit: u.daily_limit, resetsAt: u.resets_at }), net.latency)).catch(() => app.onUsage({ failed: true }));
        break;
    }
  }
}

async function setOnline(role, on) {
  if (on === net.online[role]) return;
  const app = devices[role].app;
  if (!on) {
    net.online[role] = false;
    app.onConnection(false, nowMs());
    log("", `${roleName(role)} Wi-Fi off`, "note");
    await relay.disconnect(role);
  } else {
    log("", `${roleName(role)} Wi-Fi on, connecting…`, "note");
    await wait(300 + net.latency);
    net.online[role] = true;
    await relay.connect(role);
    app.onConnection(true, nowMs());
  }
  updateStatus();
}

async function updateStatus() {
  const s = await relay.status();
  $("#worldNote").textContent = `Montréal ${s.papa.online ? "online" : "offline"}, Bogotá ${s.hijo.online ? "online" : "offline"}${s.hijo.queued ? `, ${s.hijo.queued} waiting for Bogotá` : ""}. Wi-Fi setup: “Casa Abuela” password is latido123.`;
}

async function renderAiLog() {
  const box = $("#aiLog"), entries = (await relay.getAiLog()).slice(-4).reverse();
  box.innerHTML = "";
  for (const e of entries) {
    const d = document.createElement("div"), q = document.createElement("div");
    q.className = "q"; q.textContent = e.q || "(not understood)";
    d.append(q, document.createTextNode(`${e.a}${e.status !== "ok" ? ` [${e.status}]` : ""}`));
    box.append(d);
  }
}

// ---- rocket panel (the phone app's "Cohete" tab)
async function renderBond() {
  const st = await relay.bondStatus();
  const eta = st.points_to_go == null ? "paused" : `${st.points_to_go} points to go`;
  $("#bondStatus").textContent = `Fuel ${st.fuel}%, trip ${Math.round(st.pos / 10)}%, next gift ${st.waiting ? "waiting for Monday" : eta}, ${st.gifts} unlocked so far`;
  document.querySelectorAll(".mode").forEach((b) => b.setAttribute("aria-checked", b.dataset.mode === st.mode));
  const nx = $("#nextGift");
  nx.innerHTML = "";
  if (st.next) {
    nx.append(document.createTextNode(`Next gift (hidden from him): “${st.next.title}”, ${st.next.tag === "abuela" ? "with grandma" : "with you"}, ${st.next.tier}. `));
    const b = document.createElement("button"); b.className = "btn ghost"; b.type = "button"; b.textContent = "Change";
    b.onclick = async () => { await relay.rerollNext(); renderBond(); };
    nx.append(b);
  }
  const box = $("#requests");
  box.innerHTML = "";
  for (const c of st.pending) {
    const d = document.createElement("div"); d.className = "req";
    const t = document.createElement("strong"); t.textContent = `He wants to use: ${c.title}`;
    const row = document.createElement("div"); row.className = "row";
    const note = document.createElement("input"); note.type = "text"; note.value = "En mi próxima visita"; note.setAttribute("aria-label", "Reason for not now");
    const yes = document.createElement("button"); yes.className = "btn"; yes.type = "button"; yes.textContent = "Accept";
    const no = document.createElement("button"); no.className = "btn ghost"; no.type = "button"; no.textContent = "Not now";
    yes.onclick = async () => { await relay.decide(c.id, true); renderBond(); };
    no.onclick = async () => { await relay.decide(c.id, false, note.value); renderBond(); };
    row.append(yes, no);
    d.append(t, row, note);
    box.append(d);
  }
}
document.querySelectorAll(".mode").forEach((b) => b.addEventListener("click", async () => { await relay.setBond({ mode: b.dataset.mode }); renderBond(); }));
document.querySelectorAll("[data-ff]").forEach((b) => b.addEventListener("click", async () => {
  const days = +b.dataset.ff;
  for (let i = 0; i < days * 4; i++) { simOffset += 6 * 3600e3; await relay.tickBond(); }
  log("", `Fast-forwarded ${days} day${days > 1 ? "s" : ""}`, "note");
  renderBond();
}));
setInterval(async () => { await relay.tickBond(); renderBond(); }, 4000);

// ---- main loop
function frame() {
  const now = nowMs(), epoch = Math.floor(simNow() / 1000), night = $("#night-hijo").checked;
  const mins = { papa: minuteIn(TZ.papa), hijo: night ? 21 * 60 + 30 : minuteIn(TZ.hijo) };
  for (const role of ["papa", "hijo"]) {
    const d = devices[role];
    d.app.tick(now, mins[role], mins[peerOf(role)], epoch);
    runEffects(d);
    d.renderer.draw(d.app);
    // Asleep: the real panel is off; keep a faint image so the simulator stays readable.
    d.canvas.style.filter = `brightness(${d.off ? 0 : d.app.vm.asleep ? 0.12 : Math.max(0.3, (d.bright ?? 160) / 160)})`;
  }
  const fmt = (m) => `${Math.floor(m / 60)}:${String(m % 60).padStart(2, "0")}`;
  $("#clock-papa").textContent = fmt(mins.papa);
  $("#clock-hijo").textContent = fmt(mins.hijo) + (night ? " (simulated)" : "");
  requestAnimationFrame(frame);
}

// ---- controls
document.querySelectorAll(".btns button").forEach((b) => b.addEventListener("click", () => { actx(); devices[b.dataset.role].app.onButton(b.dataset.btn, nowMs()); }));
$("#wifiSetup").addEventListener("click", () => devices.hijo.app.enterWifiSetup(nowMs()));
$("#net-papa").addEventListener("change", (e) => setOnline("papa", e.target.checked));
$("#net-hijo").addEventListener("change", (e) => setOnline("hijo", e.target.checked));
$("#latency").addEventListener("input", (e) => { net.latency = +e.target.value; $("#latencyVal").textContent = `${net.latency} ms`; });
$("#aiOn").addEventListener("change", async (e) => { await relay.setSettings({ ai_enabled: e.target.checked }); log("", `AI ${e.target.checked ? "enabled" : "disabled"} from the phone`, "note"); });
$("#aiLimit").addEventListener("change", (e) => relay.setSettings({ daily_limit: +e.target.value }));

const phoneMic = new Mic(() => {});
const phoneRec = $("#phoneRec");
phoneRec.addEventListener("pointerdown", (e) => { e.preventDefault(); phoneRec.setPointerCapture(e.pointerId); phoneRec.classList.add("on"); phoneRec.textContent = "Recording… release to send"; phoneMic.start(); });
const phoneUp = async () => {
  if (!phoneRec.classList.contains("on")) return;
  phoneRec.classList.remove("on"); phoneRec.textContent = "Hold to record";
  const pcm = phoneMic.stop();
  if (pcm.length < VOICE_RATE * 0.7) { $("#phoneMsg").textContent = "Too short. Hold while you talk."; return; }
  const r = await worker.uploadVoice("phone", Math.random().toString(36).slice(2, 12), adpcmEncode(pcm));
  $("#phoneMsg").textContent = r.pushed ? "Sent. It's on his screen." : "Sent. It will arrive when he's online.";
};
phoneRec.addEventListener("pointerup", phoneUp);
phoneRec.addEventListener("pointercancel", phoneUp);
$("#phoneHeart").addEventListener("click", async () => { const r = await relay.phoneSend({ heart: 1 }); $("#phoneMsg").textContent = r.error || "Heart sent."; });

$("#themeBtn").addEventListener("click", () => {
  const root = document.documentElement, cur = root.dataset.theme || (matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light");
  root.dataset.theme = cur === "dark" ? "light" : "dark";
});
window.addEventListener("resize", () => Object.values(devices).forEach((d) => d.renderer.resize()));

(async function start() {
  try { await document.fonts.ready; } catch {}
  makeDevice("papa");
  makeDevice("hijo");
  for (const d of Object.values(devices)) d.app.boot(nowMs());  // the opening animation
  log("", "Simulator started. Both devices are connecting to the relay.", "note");
  await Promise.all([setOnline("papa", true), setOnline("hijo", true)]);
  renderBond();
  requestAnimationFrame(frame);
  if (window.claude && window.claude.use) {
    try { sample = await window.claude.use("sample"); } catch { sample = null; }
    log("", sample ? "Chispa uses real Claude in this simulator (asks your permission on first use)." : "Chispa runs in demo mode (no AI available in this view).", "note");
  }
})();
