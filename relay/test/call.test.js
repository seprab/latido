// Live calls through the relay. Run with: npm test
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { adpcmDecode, adpcmDecodeChunk, adpcmEncode, adpcmEncodeChunk, newStream } from "../src/adpcm.js";
import { MemoryStore, RelayCore } from "../src/logic.js";

const golden = JSON.parse(readFileSync(fileURLToPath(new URL("../../shared/adpcm-golden.json", import.meta.url)), "utf8"));

function setup() {
  const online = { papa: false, hijo: false, phone: false };
  const got = { papa: [], hijo: [], phone: [] };
  const audio = { papa: [], hijo: [], phone: [] };
  let t = Date.UTC(2026, 10, 20, 15);
  const relay = new RelayCore({
    store: new MemoryStore(), now: () => t,
    transport: {
      send(e, s) { if (!online[e]) return false; got[e].push(JSON.parse(s)); return true; },
      sendBinary(e, b) { if (!online[e]) return false; audio[e].push(b); return true; },
      isOnline: (e) => online[e],
    },
  });
  const plug = async (e) => { online[e] = true; if (e !== "phone") await relay.connect(e); };
  const unplug = async (e) => { online[e] = false; await relay.disconnect(e); };
  const call = (e, id, action, extra = {}) => relay.receive(e, JSON.stringify({ v: 1, t: "call", id, action, ...extra }));
  const last = (e) => got[e].filter((f) => f.t === "call").at(-1);
  return { relay, got, audio, plug, unplug, call, last, advance: (ms) => (t += ms) };
}
const chunk = (st) => adpcmEncodeChunk(st, Int16Array.from({ length: 640 }, (_, i) => Math.round(8000 * Math.sin(i / 7))));

test("chunk codec matches the golden stream shared with the firmware", () => {
  const pcm = Int16Array.from({ length: golden.samples }, (_, i) => ((i * 37) % 512 - 256) * 60 + ((i * 7919) % 2001 - 1000));
  const st = newStream();
  const hex = [];
  for (let i = 0; i < pcm.length; i += golden.chunk_samples) hex.push(Buffer.from(adpcmEncodeChunk(st, pcm.subarray(i, i + golden.chunk_samples))).toString("hex"));
  assert.deepEqual(hex, golden.chunks);
  const joined = golden.chunks.flatMap((h) => [...adpcmDecodeChunk(Uint8Array.from(Buffer.from(h, "hex"))).pcm]);
  assert.deepEqual(joined, [...adpcmDecode(adpcmEncode(pcm)).pcm], "chunks join seamlessly");
  assert.equal(adpcmDecodeChunk(new Uint8Array([86, 0, 0])), null);
});

test("son calls Papá: both of Papá's endpoints ring, the phone answers, the device stops ringing", async () => {
  const { plug, call, last } = setup();
  await plug("papa"); await plug("phone"); await plug("hijo");
  await call("hijo", "c1", "ring");
  assert.deepEqual([last("papa").action, last("phone").action], ["ring", "ring"]);
  assert.equal(last("phone").from, "hijo");
  await call("phone", "c1", "accept");
  assert.equal(last("hijo").action, "accept");
  assert.equal(last("papa").action, "taken");
});

test("talking: the floor goes to one side at a time and audio only flows from the talker", async () => {
  const { plug, call, last, relay, audio } = setup();
  await plug("papa"); await plug("hijo");
  await call("papa", "c2", "ring");
  await call("hijo", "c2", "accept");
  const st = newStream();
  assert.ok((await relay.receiveAudio("papa", chunk(st))).error, "no audio before taking the floor");
  await call("papa", "c2", "talk");
  assert.equal(last("papa").action, "floor_ok");
  assert.equal(last("hijo").action, "talk");
  await call("hijo", "c2", "talk");
  assert.equal(last("hijo").action, "floor_busy", "can't talk over each other");
  for (let i = 0; i < 5; i++) assert.ok((await relay.receiveAudio("papa", chunk(st))).ok);
  assert.ok((await relay.receiveAudio("hijo", chunk(newStream()))).error);
  assert.equal(audio.hijo.length, 5);
  assert.equal(audio.papa.length, 0);
  await call("papa", "c2", "listen");
  assert.equal(last("hijo").action, "listen");
  await call("hijo", "c2", "talk");
  assert.equal(last("hijo").action, "floor_ok");
});

test("calling someone offline, or during another call", async () => {
  const { plug, call, last } = setup();
  await plug("hijo");
  await call("hijo", "c3", "ring");
  assert.equal(last("hijo").action, "offline");
  await plug("papa");
  await call("hijo", "c4", "ring");
  await call("papa", "c5", "ring");
  assert.equal(last("papa").action, "busy");
});

test("decline carries the reason (e.g. bedtime)", async () => {
  const { plug, call, last } = setup();
  await plug("papa"); await plug("phone"); await plug("hijo");
  await call("papa", "c6", "ring");
  await call("hijo", "c6", "decline", { reason: "sleep" });
  assert.deepEqual([last("papa").action, last("papa").reason], ["decline", "sleep"]);
  await call("papa", "c7", "ring");  // free again
  assert.equal(last("hijo").action, "ring");
});

test("caller hangs up while ringing: every ringing endpoint stops", async () => {
  const { plug, call, last } = setup();
  await plug("papa"); await plug("phone"); await plug("hijo");
  await call("hijo", "c8", "ring");
  await call("hijo", "c8", "end", { reason: "timeout" });
  assert.deepEqual([last("papa").action, last("phone").action], ["end", "end"]);
  assert.equal(last("papa").reason, "timeout");
});

test("dropping off the network ends the call for the other side", async () => {
  const { plug, unplug, call, last } = setup();
  await plug("papa"); await plug("hijo");
  await call("papa", "c9", "ring");
  await call("hijo", "c9", "accept");
  await unplug("hijo");
  assert.deepEqual([last("papa").action, last("papa").reason], ["end", "dropped"]);
});

test("reconnecting before the old socket's close arrives still ends the call", async () => {
  const { plug, call, last } = setup();
  await plug("papa"); await plug("hijo");
  await call("papa", "c12", "ring");
  await call("hijo", "c12", "accept");
  await plug("hijo");  // new socket; the old one's close event never runs disconnect()
  assert.deepEqual([last("papa").action, last("papa").reason], ["end", "dropped"]);
  await call("papa", "c13", "ring");  // not "busy"
  assert.equal(last("hijo").action, "ring");
  assert.equal(last("hijo").id, "c13");
});

test("a stale ring is forgotten after a minute", async () => {
  const { plug, call, last, advance } = setup();
  await plug("papa"); await plug("hijo");
  await call("papa", "c10", "ring");
  advance(61_000);
  await call("hijo", "c11", "ring");
  assert.equal(last("papa").action, "ring");
});

test("strangers to the call can't send to it; phone sockets only carry calls", async () => {
  const { plug, call, relay } = setup();
  await plug("papa"); await plug("hijo");
  await call("papa", "c12", "ring");
  assert.ok((await call("hijo", "nope", "accept")).error);
  assert.ok((await relay.receive("phone", JSON.stringify({ v: 1, t: "redeem", id: "x" }))).error);
  assert.ok((await relay.receiveAudio("hijo", new Uint8Array(4000))).error, "oversized chunk");
});
