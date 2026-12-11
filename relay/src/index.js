// Latido relay on Cloudflare Workers.
//
// Devices (Bearer TOKEN_PAPA / TOKEN_HIJO)
//   GET  /ws                 WebSocket: messages, acks, presence, AI config, live calls (binary audio)
//   POST /voice              upload a voice note (LAD1 ADPCM body, X-Id header)
//   GET  /voice/<id>         download a voice note
//   POST /ask                ask the AI (LAD1 body) -> spoken answer (LAD1)
//   GET  /fw/<role>.json|bin over-the-air updates
// Papá's phone (Bearer TOKEN_PHONE), web app at /app
//   POST /voice, POST /tts, POST /send, GET /inbox, POST /inbox/<id>/seen, POST /wifi, GET|POST /settings, GET /ai/log, GET /status
//   GET|POST /bond, POST /bond/reroll, POST|DELETE /coupons/<id>, GET|POST /pool, POST|DELETE /pool/<id>
import { chatText, isValidId, joinSpeech, NEURONS, parseGuard, RelayCore, runAsk, splitForSpeech, SPOKEN } from "./logic.js";
import { adpcmDecode, adpcmEncode, adpcmInfo, pcmToWav, wavToVoicePcm } from "./adpcm.js";
import { PHONE_PAGE } from "./generated/phone_page.js";

const MAX_NOTE_MS = 60000;
const MAX_ASK_MS = 15000;
const MODELS = {
  stt: "@cf/openai/whisper-large-v3-turbo",  // punctuates, and can be told the language
  chat: "@cf/meta/llama-3.3-70b-instruct-fp8-fast",  // 3.1-8b was retired 2026-05-30
  guard: "@cf/meta/llama-guard-3-8b",
  tts: "@cf/deepgram/aura-2-es",  // native Spanish voice; returns MP3, which the device plays directly
};
const VOICE = "aquila";  // male, Latin American accent
// Spanish aura-2 voices that /tts can preview ({"text", "voice"}) before switching VOICE.
const VOICES = new Set(["aquila", "sirio", "javier", "nestor", "alvaro", "celeste", "estrella", "diana", "carina", "selena"]);

function json(data, status = 200) {
  return new Response(JSON.stringify(data, null, 2), {
    status,
    headers: { "content-type": "application/json; charset=utf-8" },
  });
}

function safeEqual(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || !a || a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return diff === 0;
}

// Devices send "Authorization: Bearer <token>". Browsers can't set headers on a
// WebSocket, so the phone app sends the token as a subprotocol: ["latido", token].
function tokenFrom(request) {
  const auth = request.headers.get("authorization") || "";
  if (auth.startsWith("Bearer ")) return auth.slice(7).trim();
  const proto = (request.headers.get("sec-websocket-protocol") || "").split(",").map((p) => p.trim());
  return proto[0] === "latido" && proto[1] ? proto[1] : "";
}

function roleFor(request, env) {
  const token = tokenFrom(request);
  if (safeEqual(token, env.TOKEN_PAPA)) return "papa";
  if (safeEqual(token, env.TOKEN_HIJO)) return "hijo";
  if (safeEqual(token, env.TOKEN_PHONE)) return "phone";
  return null;
}

// ---------------------------------------------------------------- AI model calls

async function toBytes(r) {
  if (r instanceof Uint8Array) return r;
  if (r instanceof ArrayBuffer) return new Uint8Array(r);
  if (r instanceof ReadableStream) return new Uint8Array(await new Response(r).arrayBuffer());
  if (r instanceof Response) {
    if (!r.ok) throw new Error(`tts ${r.status}`);
    return new Uint8Array(await r.arrayBuffer());
  }
  if (r && typeof r.audio === "string") return Uint8Array.from(atob(r.audio), (c) => c.charCodeAt(0));
  throw new Error("unexpected audio output");
}

// Earlier turns of the same conversation, so "¿y por qué?" makes sense.
function historyMessages(history) {
  return history.flatMap((t) => [{ role: "user", content: t.q }, { role: "assistant", content: t.a }]);
}

// Fixed phrases (refusals, "try again") are spoken once and kept in R2, so they
// cost nothing afterwards and still play when the daily allowance is used up.
const FIXED = new Set(Object.values(SPOKEN));
async function cachedSpeech(env, text, make) {
  const hash = [...new Uint8Array(await crypto.subtle.digest("SHA-1", new TextEncoder().encode(text)))]
    .slice(0, 8).map((b) => b.toString(16).padStart(2, "0")).join("");
  const key = `spoken/${VOICE}/${hash}.lad1`;
  const hit = await env.BLOBS.get(key);
  if (hit) return new Uint8Array(await hit.arrayBuffer());
  const audio = await make();
  await env.BLOBS.put(key, audio);
  return audio;
}

// meter.n collects the estimated neurons of everything this request ran on Workers AI.
function aiDeps(env, meter = { n: 0 }) {
  const spend = (n) => { meter.n += n; };
  return {
    transcribe: async (wav) => {
      spend(NEURONS.stt);
      let bin = "";
      for (let i = 0; i < wav.length; i += 0x8000) bin += String.fromCharCode(...wav.subarray(i, i + 0x8000));
      return (await env.AI.run(MODELS.stt, { audio: btoa(bin), language: "es" })).text || "";
    },
    chat: async (system, question, history = []) => {
      if (env.ANTHROPIC_API_KEY) {
        const res = await fetch("https://api.anthropic.com/v1/messages", {
          method: "POST",
          headers: {
            "content-type": "application/json",
            "x-api-key": env.ANTHROPIC_API_KEY,
            "anthropic-version": "2023-06-01",
          },
          body: JSON.stringify({
            model: env.ANTHROPIC_MODEL || "claude-haiku-5-5",
            max_tokens: 300,
            system,
            messages: [...historyMessages(history), { role: "user", content: question }],
          }),
        });
        if (!res.ok) throw new Error(`anthropic ${res.status}`);
        const data = await res.json();
        return data.content.filter((c) => c.type === "text").map((c) => c.text).join(" ");
      }
      spend(NEURONS.chatWorkers);
      const r = await env.AI.run(env.CHAT_MODEL || MODELS.chat, {
        messages: [{ role: "system", content: system }, ...historyMessages(history), { role: "user", content: question }],
        max_tokens: 300,
      });
      return chatText(r);
    },
    guard: async (question, answer) => {
      const messages = [{ role: "user", content: question }];
      if (answer !== undefined) messages.push({ role: "assistant", content: answer });
      spend(NEURONS.guard);
      return parseGuard(await env.AI.run(MODELS.guard, { messages }));
    },
    // Devices get the answer in their own voice-note format (LAD1 ADPCM, 16 kHz):
    // the same path that plays voice notes, with no MP3 decoder on the device.
    speak: async (text) => {
      const make = async () => {
        spend(text.length * NEURONS.ttsPerChar);
        // A few sentences per request, all at once (see splitForSpeech); any failed piece fails the whole.
        const pcms = await Promise.all(splitForSpeech(text).map(async (part) => {
          const wav = await toBytes(await env.AI.run(MODELS.tts, { text: part, speaker: VOICE, encoding: "linear16", container: "wav", sample_rate: 16000 }));
          const v = wavToVoicePcm(wav);
          if (!v || !v.pcm.length) throw new Error("tts returned no usable audio");
          return v.pcm;
        }));
        return adpcmEncode(joinSpeech(pcms));
      };
      return FIXED.has(text) ? cachedSpeech(env, text, make) : make();
    },
    speakMp3: async (text, voice = VOICE) => {
      spend(text.length * NEURONS.ttsPerChar);
      return toBytes(await env.AI.run(MODELS.tts, { text, speaker: voice, encoding: "mp3" }));
    },
    log: (m) => console.log(m),
  };
}

function audioResponse(audio, status, question, answer) {
  return new Response(audio, {
    headers: {
      "content-type": "application/x-latido-lad1",
      "x-status": status,
      "x-question": encodeURIComponent(question || ""),
      "x-answer": encodeURIComponent(answer || ""),
    },
  });
}

// ---------------------------------------------------------------- Durable Object

export class Pair {
  constructor(ctx, env) {
    this.ctx = ctx;
    this.env = env;
    this.ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair("ping", "pong"));
    const storage = ctx.storage;
    const store = {
      get: (k) => storage.get(k),
      put: (k, v) => storage.put(k, v),
      delete: (k) => storage.delete(k),
      list: async (prefix) => [...(await storage.list({ prefix })).entries()],
    };
    const transport = {
      send: (role, text) => {
        let ok = false;
        for (const ws of ctx.getWebSockets(role)) {
          try { ws.send(text); ok = true; } catch {}
        }
        return ok;
      },
      sendBinary: (role, bytes) => {
        let ok = false;
        for (const ws of ctx.getWebSockets(role)) {
          try { ws.send(bytes); ok = true; } catch {}
        }
        return ok;
      },
      isOnline: (role) => ctx.getWebSockets(role).length > 0,
    };
    this.core = new RelayCore({ store, transport, log: (m) => console.log(m) });
  }

  // The rocket keeps flying on quiet days: an alarm wakes the object every hour.
  async ensureAlarm() {
    if ((await this.ctx.storage.getAlarm()) == null) await this.ctx.storage.setAlarm(Date.now() + 3600_000);
  }

  async alarm() {
    await this.core.tickBond();
    for (const id of await this.core.expiredBlobs()) {
      try { await this.env.BLOBS.delete(`voice/${id}`); } catch (e) { console.log(`expire ${id}: ${e.message}`); }
    }
    await this.ctx.storage.setAlarm(Date.now() + 3600_000);
  }

  async fetch(request) {
    await this.ensureAlarm();
    const url = new URL(request.url);
    const role = request.headers.get("x-latido-role");
    const body = () => request.json().catch(() => ({}));
    const reply = (r) => json(r, r && r.error ? 400 : 200);

    switch (url.pathname) {
      case "/ws": {
        const [client, server] = Object.values(new WebSocketPair());
        for (const old of this.ctx.getWebSockets(role)) {
          try { old.close(4000, "replaced by a newer connection"); } catch {}
        }
        this.ctx.acceptWebSocket(server, [role]);
        if (role !== "phone") await this.core.connect(role);  // the phone app only uses its socket for calls
        else await this.core.endpointClosed("phone");
        const proto = (request.headers.get("sec-websocket-protocol") || "").startsWith("latido");
        return new Response(null, { status: 101, webSocket: client, headers: proto ? { "Sec-WebSocket-Protocol": "latido" } : {} });
      }
      case "/send": return reply(await this.core.phoneSend(await body()));
      case "/inbox": return json(await this.core.phoneInbox());
      case "/inbox-seen": { const b = await body(); return reply(await this.core.phoneSeen(b.id)); }
      case "/status": return json(await this.core.status());
      case "/voice-uploaded": return reply(await this.core.voiceUploaded(role, await body()));
      case "/wifi": return reply(await this.core.pushWifi(await body()));
      case "/settings":
        return request.method === "POST" ? reply(await this.core.setSettings(await body())) : json(await this.core.settings());
      case "/usage": return json(await this.core.usage());
      case "/usage-add": { const { n } = await body(); await this.core.addUsage(Number(n)); return json({ ok: true }); }
      case "/ai-check": {
        const { session } = await body();
        return json({ ...(await this.core.aiCheck(role)), settings: await this.core.settings(),
          history: await this.core.askHistory(role, session) });
      }
      case "/bond":
        return request.method === "POST" ? reply(await this.core.setBond(await body())) : json(await this.core.bondStatus());
      case "/bond-reroll": return reply(await this.core.rerollNext());
      case "/reset": return reply(await this.core.resetForHandover());
      case "/coupon-remove": { const b = await body(); return reply(await this.core.removeCoupon(b.id)); }
      case "/decide": { const b = await body(); return reply(await this.core.decide(b.id, !!b.accept, b.note)); }
      case "/pool": return request.method === "POST" ? reply(await this.core.addPoolItem(await body())) : json(await this.core.pool());
      case "/pool-update": { const b = await body(); return reply(await this.core.updatePoolItem(b.id, b)); }
      case "/pool-delete": { const b = await body(); return reply(await this.core.deletePoolItem(b.id)); }
      case "/ai-log":
        if (request.method === "POST") {
          const { session, ...entry } = await body();
          await this.core.aiLog(entry);
          if (entry.status === "ok") await this.core.rememberAsk(role, session, entry.q, entry.a);
          return json({ ok: true });
        }
        return json(await this.core.getAiLog());
    }
    return json({ error: "not found" }, 404);
  }

  async webSocketMessage(ws, message) {
    const [role] = this.ctx.getTags(ws);
    if (typeof message === "string") await this.core.receive(role, message);
    else {  // live call audio
      const t0 = Date.now();
      const r = await this.core.receiveAudio(role, new Uint8Array(message));
      const st = (this.audioStats ||= { n: 0, busy: 0, first: t0, errors: 0 });
      st.n++; st.busy += Date.now() - t0; if (r && r.error) st.errors++;
      if (st.n === 50) {
        console.log(`call audio from ${role}: 50 chunks in ${t0 - st.first} ms, ${(st.busy / 50).toFixed(1)} ms each, ${st.errors} rejected`);
        this.audioStats = null;
      }
    }
  }
  async webSocketClose(ws, code, reason) {
    await this.closed(ws);
    try { ws.close(code, reason); } catch {}
  }
  async webSocketError(ws) {
    await this.closed(ws);
  }
  async closed(ws) {
    const [role] = this.ctx.getTags(ws);
    if (this.ctx.getWebSockets(role).filter((w) => w !== ws).length === 0) await this.core.disconnect(role);
  }
}

// ---------------------------------------------------------------- Worker entry

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    const path = url.pathname;
    if (path === "/") return new Response("Latido relay is running.\n");
    if (path === "/app") return new Response(PHONE_PAGE, { headers: { "content-type": "text/html; charset=utf-8" } });

    const who = roleFor(request, env);
    if (!who) return json({ error: "missing or wrong token" }, 401);
    const device = who === "papa" || who === "hijo";
    const asPapa = who === "phone" || who === "papa";
    const sender = who === "phone" ? "papa" : who;  // the phone speaks for Papá

    const stub = env.PAIR.get(env.PAIR.idFromName("family"));
    const toDO = (p, init = {}) => stub.fetch(new Request(`https://do${p}`, {
      method: init.method || "GET",
      headers: { "x-latido-role": init.role || sender, "content-type": "application/json" },
      body: init.body ? JSON.stringify(init.body) : undefined,
    }));

    // WebSocket for devices
    if (path === "/ws") {
      if (request.headers.get("upgrade") !== "websocket") return json({ error: "expected a WebSocket upgrade" }, 426);
      const headers = new Headers(request.headers);
      headers.set("x-latido-role", who);
      return stub.fetch(new Request(request, { headers }));
    }

    // Voice notes
    if (path === "/voice" && request.method === "POST") {
      const id = request.headers.get("x-id") || "";
      if (!isValidId(id)) return json({ error: "X-Id header must be 1-24 chars [A-Za-z0-9_-]" }, 400);
      const bytes = new Uint8Array(await request.arrayBuffer());
      const info = adpcmInfo(bytes);
      if (!info || info.ms < 300 || info.ms > MAX_NOTE_MS) return json({ error: "body must be a LAD1 note, 0.3-60 s" }, 400);
      await env.BLOBS.put(`voice/${id}`, bytes, { customMetadata: { from: sender } });
      const tts = request.headers.get("x-src") === "tts";
      return toDO("/voice-uploaded", { method: "POST", body: { id, ms: info.ms, tts } });
    }
    const voice = path.match(/^\/voice\/([A-Za-z0-9_-]{1,24})$/);
    if (voice && request.method === "GET") {
      const obj = await env.BLOBS.get(`voice/${voice[1]}`);
      if (!obj) return json({ error: "not found" }, 404);
      return new Response(obj.body, { headers: { "content-type": "application/octet-stream" } });
    }

    // Ask the AI (devices)
    if (path === "/ask" && request.method === "POST") {
      if (!device) return json({ error: "devices only" }, 403);
      const meter = { n: 0 };
      const deps = aiDeps(env, meter);
      const sid = request.headers.get("x-ask-session") || "";
      const session = /^[A-Za-z0-9_-]{1,32}$/.test(sid) ? sid : "";  // follow-ups share it
      // The permission check (hours, daily limit, kill switch) runs while the recording
      // is still arriving; nothing reaches a model before it says yes.
      const [check, body] = await Promise.all([
        toDO("/ai-check", { method: "POST", role: who, body: { session } }).then((res) => res.json()),
        request.arrayBuffer(),
      ]);
      // Bookkeeping after the answer is on its way. The log entry is written before the
      // device can ask a follow-up (that needs a new recording), so history stays complete.
      const later = (p) => (ctx && ctx.waitUntil ? ctx.waitUntil(p.catch((e) => console.log(`ask bookkeeping: ${e.message}`))) : p);
      if (!check.ok) {
        const answer = SPOKEN[check.reason] || SPOKEN.off;
        const audio = await deps.speak(answer);
        await later(toDO("/usage-add", { method: "POST", body: { n: meter.n } }));
        return audioResponse(audio, check.reason, "", answer);
      }
      const bytes = new Uint8Array(body);
      const info = adpcmInfo(bytes);
      if (!info || info.ms > MAX_ASK_MS) return json({ error: "body must be a LAD1 recording up to 15 s" }, 400);
      const { pcm, rate } = adpcmDecode(bytes);
      const r = await runAsk(deps, { wav: pcmToWav(pcm, rate), name: check.settings.ai_name, history: check.history || [] });
      await later(Promise.all([
        toDO("/ai-log", { method: "POST", role: who, body: { role: who, status: r.status, q: r.question, a: r.answer, session } }),
        toDO("/usage-add", { method: "POST", body: { n: meter.n } }),
      ]));
      if (!r.audio) return json({ error: "speech failed", status: r.status, answer: r.answer }, 502);
      return audioResponse(r.audio, r.status, r.question, r.answer);
    }

    // Firmware updates
    const fw = path.match(/^\/fw\/(papa|hijo)\.(json|bin)$/);
    if (fw) {
      if (fw[1] !== who) return json({ error: "wrong device" }, 403);
      const obj = await env.BLOBS.get(`fw/${fw[1]}.${fw[2]}`);
      if (!obj) return json({ error: "no firmware published" }, 404);
      const headers = { "content-type": fw[2] === "json" ? "application/json" : "application/octet-stream" };
      if (obj.size) headers["content-length"] = String(obj.size);
      return new Response(obj.body, { headers });
    }

    if (path === "/status") return toDO("/status");

    // Everything below is Papá-only
    if (!asPapa) return json({ error: "only Papá can do that" }, 403);
    if (path === "/send" && request.method === "POST") return toDO("/send", { method: "POST", body: await request.json().catch(() => ({})) });
    if (path === "/inbox" && request.method === "GET") return toDO("/inbox");
    const seen = path.match(/^\/inbox\/([A-Za-z0-9_-]{1,24})\/seen$/);
    if (seen && request.method === "POST") return toDO("/inbox-seen", { method: "POST", body: { id: seen[1] } });
    if (path === "/wifi" && request.method === "POST") return toDO("/wifi", { method: "POST", body: await request.json().catch(() => ({})) });
    if (path === "/settings") {
      return request.method === "POST"
        ? toDO("/settings", { method: "POST", body: await request.json().catch(() => ({})) })
        : toDO("/settings");
    }
    if (path === "/ai/log") return toDO("/ai-log");
    if (path === "/usage") return toDO("/usage");
    const jsonBody = () => request.json().catch(() => ({}));
    if (path === "/bond") return request.method === "POST" ? toDO("/bond", { method: "POST", body: await jsonBody() }) : toDO("/bond");
    if (path === "/bond/reroll" && request.method === "POST") return toDO("/bond-reroll", { method: "POST" });
    if (path === "/reset" && request.method === "POST") {
      if ((await jsonBody()).confirm !== "reset") return json({ error: 'send {"confirm":"reset"}' }, 400);
      const r = await (await toDO("/reset", { method: "POST" })).json();
      if (r.error) return json(r, 409);
      let voices = 0, cursor;
      do {  // every voice note goes too (all received ones were test notes)
        const page = await env.BLOBS.list({ prefix: "voice/", cursor });
        if (page.objects.length) { await env.BLOBS.delete(page.objects.map((o) => o.key)); voices += page.objects.length; }
        cursor = page.truncated ? page.cursor : undefined;
      } while (cursor);
      return json({ ...r, voices });
    }
    const coupon = path.match(/^\/coupons\/([A-Za-z0-9_-]{1,24})$/);
    if (coupon && request.method === "POST") return toDO("/decide", { method: "POST", body: { ...(await jsonBody()), id: coupon[1] } });
    if (coupon && request.method === "DELETE") return toDO("/coupon-remove", { method: "POST", body: { id: coupon[1] } });
    if (path === "/pool") return request.method === "POST" ? toDO("/pool", { method: "POST", body: await jsonBody() }) : toDO("/pool");
    const item = path.match(/^\/pool\/([A-Za-z0-9_-]{1,32})$/);
    if (item && request.method === "POST") return toDO("/pool-update", { method: "POST", body: { ...(await jsonBody()), id: item[1] } });
    if (item && request.method === "DELETE") return toDO("/pool-delete", { method: "POST", body: { id: item[1] } });
    if (path === "/tts" && request.method === "POST") {
      const { text, voice } = await request.json().catch(() => ({}));
      if (typeof text !== "string" || !text.trim() || text.length > 400) return json({ error: "text must be 1-400 chars" }, 400);
      if (voice !== undefined && !VOICES.has(voice)) return json({ error: "unknown voice" }, 400);
      const usage = await (await toDO("/usage")).json();
      if (usage.today + text.length * NEURONS.ttsPerChar > NEURONS.free) return json({ error: "daily free voice allowance used up" }, 429);
      const meter = { n: 0 };
      const mp3 = await aiDeps(env, meter).speakMp3(text.trim(), voice);
      await toDO("/usage-add", { method: "POST", body: { n: meter.n } });
      return new Response(mp3, { headers: { "content-type": "audio/mpeg" } });
    }
    return json({ error: "not found" }, 404);
  },
};
