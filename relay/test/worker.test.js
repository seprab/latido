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
