// Rocket + coupons. Run with: npm test
import { test } from "node:test";
import assert from "node:assert/strict";
import { advance, BOND, DEFAULT_POOL, drawCoupon, interact, newBond, pointsToGo, weekKey } from "../src/bond.js";
import { MemoryStore, RelayCore } from "../src/logic.js";

const H = 3600e3, D = 24 * H;
const MONDAY = Date.UTC(2026, 10, 16, 5);  // Monday 00:00 in Bogotá

// Simulates `days` days; `plan(day)` returns [[hour, kind], ...] interactions.
function year(plan, days = 364, mode = "normal") {
  let b = { ...newBond(MONDAY), mode };
  for (let d = 0; d < days; d++) {
    for (const [h, k] of plan(d)) {
      const t = MONDAY + d * D + h * H;
      b = advance(interact(advance(b, t).bond, k, t), t).bond;
    }
    b = advance(b, MONDAY + (d + 1) * D).bond;
  }
  return b;
}
const both = [[9, "voice"], [10, "listen"], [19, "voice"], [20, "listen"]];

test("weeks are Monday-to-Sunday in Bogotá", () => {
  assert.equal(weekKey(MONDAY), "2026-11-16");
  assert.equal(weekKey(MONDAY + 6 * D + 23 * H), "2026-11-16");  // Sunday 23:00
  assert.equal(weekKey(MONDAY + 7 * D), "2026-11-23");
});

test("never more than one gift per week, even talking all day every day", () => {
  const b = year(() => Array.from({ length: 30 }, (_, i) => [i * 0.7, i % 2 ? "voice" : "listen"]));
  assert.ok(b.gifts <= 53, `${b.gifts}`);
  assert.ok(b.gifts >= 50, `${b.gifts}`);
});

test("the pace is dynamic: more contact, more gifts", () => {
  const g = (plan) => year(plan).gifts;
  const daily = g(() => both), three = g((d) => (d % 7 < 3 ? both : [])), two = g((d) => (d % 7 < 2 ? both : []));
  const weekly = g((d) => (d % 7 === 5 ? [[10, "voice"], [12, "listen"]] : [])), silent = g(() => []);
  assert.ok(daily > three && three > two && two > weekly && weekly > silent, JSON.stringify({ daily, three, two, weekly, silent }));
  assert.ok(daily >= 50 && three >= 25 && two >= 15 && weekly >= 5 && weekly <= 9, JSON.stringify({ daily, three, two, weekly }));
});

test("no interaction, no coupons: silence and time apart or together never move the rocket", () => {
  assert.equal(year(() => []).gifts, 0);
  assert.equal(year(() => [], 364, "visit").gifts, 0);
  const fuelled = { ...newBond(MONDAY), fuel: 100, pos: 99 };
  const r = advance(fuelled, MONDAY + 60 * D);
  assert.equal(r.unlocked, 0, "no coasting on old fuel");
  assert.equal(r.bond.pos, 99);
  assert.equal(r.bond.fuel, BOND.FLOOR, "the meter fades");
});

test("interactions during a visit don't move the rocket", () => {
  const b = interact({ ...newBond(MONDAY), mode: "visit" }, "voice", MONDAY + H);
  assert.equal(b.pos, 0);
});

test("one-sided weeks count: either of you keeps the rocket going", () => {
  assert.ok(year(() => [[9, "voice"], [18, "listen"]]).gifts >= 48);
});

test("hearts alone can't carry the rocket", () => {
  const hearts = year(() => Array.from({ length: 50 }, (_, i) => [8 + i * 0.2, "heart"])).gifts;
  const daily = year(() => both).gifts;
  assert.ok(hearts > 0 && hearts < daily / 4, `${hearts} vs ${daily}`);
});

test("fuel stays between the floor and 100 and the rocket never goes backwards", () => {
  let b = newBond(MONDAY), lastPos = 0, lastTrips = 0;
  for (let h = 1; h < 24 * 60; h++) {
    b = advance(b, MONDAY + h * H).bond;
    if (h % 37 === 0) b = interact(b, "voice", MONDAY + h * H);
    assert.ok(b.fuel >= BOND.FLOOR - 1e-9 && b.fuel <= 100);
    assert.ok(b.trips > lastTrips || b.pos >= lastPos - 1e-9);
    lastPos = b.pos; lastTrips = b.trips;
  }
});

test("a rocket that lands mid-week after a gift waits on the pad until Monday", () => {
  let b = { ...newBond(MONDAY), fuel: 100, pos: 95, lastGiftWeek: weekKey(MONDAY) };
  b = advance(interact(b, "voice", MONDAY + 6 * D), MONDAY + 6 * D).bond;  // Sunday: landed, but this week's gift is taken
  assert.equal(b.waiting, true);
  assert.equal(b.gifts, 0);
  const r = advance(b, MONDAY + 7 * D + H);  // Monday 01:00
  assert.equal(r.unlocked, 1);
  assert.equal(r.bond.waiting, false);
});

test("paused: nothing moves or fades; visit: no fading", () => {
  const p = advance({ ...newBond(MONDAY), mode: "paused" }, MONDAY + 30 * D).bond;
  assert.equal(p.pos, 0);
  assert.equal(p.fuel, BOND.START);
  const v = advance({ ...newBond(MONDAY), mode: "visit" }, MONDAY + 3 * D).bond;
  assert.equal(v.fuel, BOND.START);
  assert.equal(v.pos, 0);
});

test("daily cap: a burst of messages doesn't fill the tank in one day", () => {
  let b = { ...newBond(MONDAY), fuel: 10, pos: 0 };
  for (let i = 0; i < 30; i++) b = interact(b, "voice", MONDAY + 10 * H + i * 60000);
  assert.equal(b.fuel, 10 + BOND.DAILY_CAP);
  assert.equal(b.pos, BOND.DAILY_CAP, "the rocket moves by the same capped points");
  b = interact(b, "voice", MONDAY + D + 10 * H);  // next day counts again
  assert.equal(b.fuel, 10 + BOND.DAILY_CAP + BOND.POINTS.voice);
});

test("points to go for the phone app", () => {
  const b = { ...newBond(MONDAY), pos: 62.5 };
  assert.equal(pointsToGo(b), 38);
  assert.equal(pointsToGo({ ...b, waiting: true }), 0);
  assert.equal(pointsToGo({ ...b, mode: "paused" }), null);
});

test("coupon draws: no repeats in a cycle, rare ones stay rare", () => {
  const pool = structuredClone(DEFAULT_POOL);
  const seen = new Set();
  for (let i = 0; i < pool.length; i++) {
    const c = drawCoupon(pool);
    assert.ok(!seen.has(c.id), "no repeats until the pool is used up");
    seen.add(c.id); c.drawn = true;
  }
  assert.ok(drawCoupon(pool), "then a new cycle starts");
  let seed = 7;
  const rand = () => ((seed = (seed * 16807) % 2147483647) / 2147483647);
  const counts = { common: 0, special: 0, rare: 0 };
  for (let i = 0; i < 4000; i++) counts[drawCoupon(structuredClone(DEFAULT_POOL), rand).tier]++;
  assert.ok(counts.common > counts.special && counts.special > counts.rare * 2, JSON.stringify(counts));
});

// ---------------------------------------------------------------- through the relay

function setup() {
  const online = { papa: false, hijo: false };
  const inbox = { papa: [], hijo: [] };
  let t = MONDAY, n = 0;
  const relay = new RelayCore({
    store: new MemoryStore(), now: () => t, makeId: () => `id${++n}`,
    transport: { send(r, s) { if (!online[r]) return false; inbox[r].push(JSON.parse(s)); return true; }, isOnline: (r) => online[r] },
  });
  return { relay, inbox, online, advance: (ms) => (t += ms), plug: async (r) => { online[r] = true; await relay.connect(r); } };
}
const of = (list, t) => list.filter((f) => f.t === t);
const nearlyLanded = async (relay) => relay.store.put("bond", { ...(await relay.loadBond()), fuel: 100, pos: 98 });

test("only his messages move the rocket; Papá's messages and listens don't", async () => {
  const { relay, inbox, plug } = setup();
  await plug("papa"); await plug("hijo");
  const start = await relay.bondStatus();
  await relay.voiceUploaded("papa", { id: "v1", ms: 3000 });                   // Papá's device
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "ack", id: "v1", state: "seen" }));  // he listens
  assert.ok((await relay.phoneSend({ text: "hola" })).id);                     // Papá's phone
  let st = await relay.bondStatus();
  assert.equal(st.fuel, start.fuel, "Papá's note and his listen don't fuel");
  assert.equal(st.pos, start.pos, "and don't move the rocket");

  await relay.voiceUploaded("hijo", { id: "v2", ms: 3000 });                   // his note
  await relay.receive("papa", JSON.stringify({ v: 1, t: "ack", id: "v2", state: "seen" }));  // Papá listens
  await relay.receive("papa", JSON.stringify({ v: 1, t: "ack", id: "v2", state: "seen" }));
  st = await relay.bondStatus();
  assert.equal(st.fuel, start.fuel + BOND.POINTS.voice, "his note counts, once; Papá's listen doesn't");
  assert.ok(st.pos > start.pos, "his note moves the rocket");
  assert.ok(of(inbox.hijo, "bond").length >= 2 && of(inbox.papa, "bond").length >= 2);
});

test("landing unlocks a coupon that reaches his device (even if offline), then he redeems it", async () => {
  const { relay, inbox, online, advance: adv, plug } = setup();
  const preview = (await relay.bondStatus()).next;
  assert.ok(preview, "Papá can see the next gift");
  await nearlyLanded(relay);
  adv(2 * D);
  await relay.tickBond();
  assert.equal((await relay.bondStatus()).gifts, 0, "time alone doesn't land it");
  await relay.bump("text");
  let st = await relay.bondStatus();
  assert.ok(st.gifts >= 1);
  assert.equal(st.coupons[st.coupons.length - 1].title, preview.title, "the previewed coupon is the one he gets");

  await plug("hijo");
  const fresh = of(inbox.hijo, "coupon").filter((c) => c.state === "new");
  assert.ok(fresh.length >= 1);
  const id = fresh[0].id;

  await relay.receive("hijo", JSON.stringify({ v: 1, t: "redeem", id }));
  assert.equal((await relay.bondStatus()).pending.length, 1);
  assert.ok((await relay.receive("hijo", JSON.stringify({ v: 1, t: "redeem", id }))).error, "can't redeem twice");
  assert.ok((await relay.receive("papa", JSON.stringify({ v: 1, t: "redeem", id }))).error, "only his device redeems");

  await relay.decide(id, false, "En mi próxima visita");
  let c = of(inbox.hijo, "coupon").at(-1);
  assert.deepEqual([c.state, c.note], ["wallet", "En mi próxima visita"]);

  await relay.receive("hijo", JSON.stringify({ v: 1, t: "redeem", id }));
  await relay.decide(id, true);
  c = of(inbox.hijo, "coupon").at(-1);
  assert.equal(c.state, "used");
  assert.ok((await relay.decide(id, true)).error, "already used");
  online.hijo = false;
});

test("on reconnect his device gets the whole wallet", async () => {
  const { relay, inbox, advance: adv, plug } = setup();
  await nearlyLanded(relay);
  await relay.bump("voice");
  await plug("hijo");
  const w = of(inbox.hijo, "coupon").filter((c) => c.state === "wallet");
  assert.ok(w.length >= 1);
});

test("Papá's device sees every coupon change and the whole list on reconnect", async () => {
  const { relay, inbox, online, advance: adv, plug } = setup();
  await plug("papa");
  await nearlyLanded(relay);
  await relay.bump("voice");
  const fresh = of(inbox.papa, "coupon").filter((c) => c.state === "new");
  assert.equal(fresh.length, 1, "live push when his gift lands");
  const id = fresh[0].id;
  await plug("hijo");
  await relay.receive("hijo", JSON.stringify({ v: 1, t: "redeem", id }));
  assert.equal(of(inbox.papa, "coupon").at(-1).state, "pending", "Papá sees the request");
  await relay.decide(id, true);
  assert.equal(of(inbox.papa, "coupon").at(-1).state, "used");
  online.papa = false; inbox.papa.length = 0;
  await plug("papa");
  const snap = of(inbox.papa, "coupon");
  assert.deepEqual(snap.map((c) => [c.id, c.state]), [[id, "used"]], "used ones included for Papá");
  assert.equal((await relay.store.list("q:papa:coupon")).length, 0, "nothing queued for Papá");
});

test("Papá can take a coupon back: both devices drop it, even one that was offline", async () => {
  const { relay, inbox, online, plug } = setup();
  await plug("papa");
  await nearlyLanded(relay);
  await relay.bump("voice");
  const { coupons, gifts } = await relay.bondStatus();
  const id = coupons[0].id;
  assert.equal(gifts, 1);
  await relay.store.put("fw:hijo", "0.9.0");
  assert.match((await relay.removeCoupon(id)).error, /needs firmware/, "old firmware would keep it: refuse");
  await relay.store.put("fw:hijo", "0.10.0");
  assert.ok((await relay.removeCoupon(id)).ok);
  assert.equal(of(inbox.papa, "coupon").at(-1).state, "removed");
  assert.equal(of(inbox.papa, "bond").at(-1).gifts, 0);
  const st = await relay.bondStatus();
  assert.deepEqual([st.coupons.length, st.gifts], [0, 0]);
  assert.ok((await relay.removeCoupon(id)).error, "unknown once removed");
  await plug("hijo");  // was offline the whole time: gets the gift, then its removal
  assert.deepEqual(of(inbox.hijo, "coupon").map((c) => c.state), ["new", "removed"]);
  online.papa = false; inbox.papa.length = 0;
  await plug("papa");
  assert.equal(of(inbox.papa, "coupon").length, 0);
});

test("pool editing and validation", async () => {
  const { relay } = setup();
  const r = await relay.addPoolItem({ title: "Un día de pesca", tag: "papa", tier: "special" });
  assert.ok(r.ok);
  assert.ok((await relay.addPoolItem({ title: "" })).error);
  assert.ok((await relay.addPoolItem({ title: "x", tag: "tio" })).error);
  assert.ok((await relay.updatePoolItem(r.item.id, { enabled: false })).ok);
  assert.ok((await relay.deletePoolItem(r.item.id)).ok);
  const next = (await relay.bondStatus()).next;
  const re = await relay.rerollNext();
  assert.ok(re.next && re.next.id !== next.id, "reroll picks a different next gift");
});

test("turning the rocket off hides it on both devices and freezes it", async () => {
  const { relay, inbox, plug, advance: adv } = setup();
  await plug("hijo");
  await relay.setBond({ enabled: false });
  assert.equal(of(inbox.hijo, "cfg").at(-1).bond, false);
  adv(60 * D);
  assert.equal((await relay.bondStatus()).gifts, 0);
  assert.ok((await relay.setBond({ mode: "turbo" })).error);
});
