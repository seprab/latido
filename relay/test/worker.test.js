// The Worker's front door: who is allowed in, and how. Uses a fake Durable Object.
import { test } from "node:test";
import assert from "node:assert/strict";
import worker from "../src/index.js";

const env = {
  TOKEN_PAPA: "p".repeat(32), TOKEN_HIJO: "h".repeat(32), TOKEN_PHONE: "f".repeat(32),
  PAIR: { idFromName: () => "id", get: () => ({ fetch: async (req) => new Response(req.headers.get("x-latido-role")) }) },
};
const req = (path, headers = {}, method = "GET") => new Request(`https://latido.ponderly.co${path}`, { method, headers });

test("no token, wrong token: 401", async () => {
  assert.equal((await worker.fetch(req("/status"), env)).status, 401);
  assert.equal((await worker.fetch(req("/status", { authorization: "Bearer nope" }), env)).status, 401);
});

test("devices authenticate with a bearer header", async () => {
  const r = await worker.fetch(req("/ws", { authorization: `Bearer ${env.TOKEN_HIJO}`, upgrade: "websocket" }), env);
  assert.equal(await r.text(), "hijo");
});

test("the phone app authenticates its call socket with a subprotocol", async () => {
  const r = await worker.fetch(req("/ws", { "sec-websocket-protocol": `latido, ${env.TOKEN_PHONE}`, upgrade: "websocket" }), env);
  assert.equal(await r.text(), "phone");
});

test("a socket without the upgrade header is refused", async () => {
  assert.equal((await worker.fetch(req("/ws", { authorization: `Bearer ${env.TOKEN_PAPA}` }), env)).status, 426);
});

test("only Papá's side can use the parent endpoints", async () => {
  assert.equal((await worker.fetch(req("/settings", { authorization: `Bearer ${env.TOKEN_HIJO}` }), env)).status, 403);
  assert.equal(await (await worker.fetch(req("/settings", { authorization: `Bearer ${env.TOKEN_PHONE}` }), env)).text(), "papa");
});

test("the phone app page is served without a token", async () => {
  const r = await worker.fetch(req("/app"), env);
  assert.equal(r.status, 200);
  assert.match(await r.text(), /Latido/);
});

test("/ask answers without waiting for the log and usage writes", async () => {
  const { adpcmEncode, pcmToWav, adpcmInfo } = await import("../src/adpcm.js");
  const pcm = Int16Array.from({ length: 16000 }, (_, i) => Math.round(8000 * Math.sin(i / 6)));
  const doCalls = [];
  const aiEnv = {
    ...env,
    PAIR: { idFromName: () => "id", get: () => ({ fetch: async (req) => {
      const path = new URL(req.url).pathname;
      doCalls.push(path);
      if (path === "/ai-check") return new Response(JSON.stringify({ ok: true, settings: { ai_name: "Chispa" }, history: [] }));
      return new Response("{}");
    } }) },
    AI: { run: async (model) => {
      if (model.includes("whisper")) return { text: "¿Por qué el cielo es azul?" };
      if (model.includes("guard")) return { response: "safe" };
      if (model.includes("aura")) return pcmToWav(pcm.subarray(0, 1600), 16000);
      return { response: "Porque la luz azul rebota más en el aire." };
    } },
  };
  const waited = [];
  const ctx = { waitUntil: (p) => waited.push(p) };
  const r = await worker.fetch(new Request("https://latido.ponderly.co/ask", {
    method: "POST", headers: { authorization: `Bearer ${env.TOKEN_HIJO}`, "x-ask-session": "s1" }, body: adpcmEncode(pcm),
  }), aiEnv, ctx);
  assert.equal(r.status, 200);
  assert.equal(r.headers.get("x-status"), "ok");
  assert.equal(decodeURIComponent(r.headers.get("x-answer")), "Porque la luz azul rebota más en el aire.");
  assert.equal(adpcmInfo(new Uint8Array(await r.arrayBuffer())).ms, 100);
  assert.equal(waited.length, 1, "bookkeeping handed to waitUntil");
  await Promise.all(waited);
  assert.deepEqual(doCalls.sort(), ["/ai-check", "/ai-log", "/usage-add"]);
});
