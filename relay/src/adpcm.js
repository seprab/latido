// IMA ADPCM voice codec, identical to firmware/lib/latido_core/src/Adpcm.cpp.
// Container "LAD1": magic | sampleRate u32 LE | sampleCount u32 LE | nibbles (low first).
// Used by the Worker (to hand audio to speech recognition), the phone page and the simulator.

const ADPCM_INDEX = [-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8];
const ADPCM_STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50,
  55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371,
  408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
  2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493,
  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
export const VOICE_RATE = 16000;

function adpcmStep(st, code) {
  const step = ADPCM_STEP[st.index];
  let diff = step >> 3;
  if (code & 4) diff += step;
  if (code & 2) diff += step >> 1;
  if (code & 1) diff += step >> 2;
  st.predictor += code & 8 ? -diff : diff;
  if (st.predictor > 32767) st.predictor = 32767;
  if (st.predictor < -32768) st.predictor = -32768;
  st.index += ADPCM_INDEX[code];
  if (st.index < 0) st.index = 0;
  if (st.index > 88) st.index = 88;
  return st.predictor;
}

// pcm: Int16Array (or array of ints). Returns Uint8Array.
export function adpcmEncode(pcm, rate = VOICE_RATE) {
  const n = pcm.length;
  const out = new Uint8Array(12 + Math.ceil(n / 2));
  out.set([76, 65, 68, 49]);  // "LAD1"
  const dv = new DataView(out.buffer);
  dv.setUint32(4, rate, true);
  dv.setUint32(8, n, true);
  const st = { predictor: 0, index: 0 };
  const enc = (s) => {
    let step = ADPCM_STEP[st.index];
    let diff = s - st.predictor;
    let code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    if (diff >= step) { code |= 4; diff -= step; }
    step >>= 1;
    if (diff >= step) { code |= 2; diff -= step; }
    step >>= 1;
    if (diff >= step) code |= 1;
    adpcmStep(st, code);
    return code;
  };
  for (let i = 0, o = 12; i < n; i += 2, o++) {
    const lo = enc(pcm[i]);
    const hi = i + 1 < n ? enc(pcm[i + 1]) : 0;
    out[o] = lo | (hi << 4);
  }
  return out;
}

export function adpcmInfo(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.length < 12) return null;
  if (bytes[0] !== 76 || bytes[1] !== 65 || bytes[2] !== 68 || bytes[3] !== 49) return null;
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const rate = dv.getUint32(4, true), samples = dv.getUint32(8, true);
  if (rate < 4000 || rate > 48000) return null;
  if (bytes.length < 12 + Math.ceil(samples / 2)) return null;
  return { rate, samples, ms: Math.floor((samples * 1000) / rate) };
}

// Returns { rate, pcm: Int16Array } or null if malformed.
export function adpcmDecode(bytes) {
  const info = adpcmInfo(bytes);
  if (!info) return null;
  const pcm = new Int16Array(info.samples);
  const st = { predictor: 0, index: 0 };
  for (let i = 0; i < info.samples; i++) {
    const b = bytes[12 + (i >> 1)];
    pcm[i] = adpcmStep(st, i & 1 ? b >> 4 : b & 15);
  }
  return { rate: info.rate, pcm };
}

// 16-bit mono WAV, the format speech recognition accepts.
export function pcmToWav(pcm, rate) {
  const out = new Uint8Array(44 + pcm.length * 2);
  const dv = new DataView(out.buffer);
  const str = (o, s) => [...s].forEach((c, i) => (out[o + i] = c.charCodeAt(0)));
  str(0, "RIFF"); dv.setUint32(4, 36 + pcm.length * 2, true); str(8, "WAVE");
  str(12, "fmt "); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true); dv.setUint16(22, 1, true);
  dv.setUint32(24, rate, true); dv.setUint32(28, rate * 2, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true);
  str(36, "data"); dv.setUint32(40, pcm.length * 2, true);
  for (let i = 0; i < pcm.length; i++) dv.setInt16(44 + i * 2, pcm[i], true);
  return out;
}

// A 16-bit PCM WAV (mono, or stereo mixed down) -> { pcm: Int16Array at 16 kHz }, or null.
// Used to turn spoken answers into the devices' own voice-note format.
export function wavToVoicePcm(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.length < 44) return null;
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const tag = (o) => String.fromCharCode(bytes[o], bytes[o + 1], bytes[o + 2], bytes[o + 3]);
  if (tag(0) !== "RIFF" || tag(8) !== "WAVE") return null;
  let fmt = null, data = null;
  for (let o = 12; o + 8 <= bytes.length;) {
    const id = tag(o);
    let size = dv.getUint32(o + 4, true);
    if (size > bytes.length - o - 8) size = bytes.length - o - 8;  // streamed WAVs may leave sizes unset
    if (id === "fmt ") fmt = { format: dv.getUint16(o + 8, true), channels: dv.getUint16(o + 10, true), rate: dv.getUint32(o + 12, true), bits: dv.getUint16(o + 22, true) };
    if (id === "data") { data = { off: o + 8, size }; break; }
    o += 8 + size + (size & 1);
  }
  if (!fmt || !data || fmt.format !== 1 || fmt.bits !== 16 || fmt.channels < 1) return null;
  const frames = Math.floor(data.size / (2 * fmt.channels));
  if (fmt.rate === VOICE_RATE && fmt.channels === 1) {
    const pcm = new Int16Array(frames);
    for (let i = 0; i < frames; i++) pcm[i] = dv.getInt16(data.off + i * 2, true);
    return { pcm };
  }
  const f = new Float32Array(frames);
  for (let i = 0; i < frames; i++) {
    let sum = 0;
    for (let c = 0; c < fmt.channels; c++) sum += dv.getInt16(data.off + (i * fmt.channels + c) * 2, true);
    f[i] = sum / fmt.channels / 32768;
  }
  return { pcm: toVoicePcm(f, fmt.rate) };
}

// Float32 audio at any rate -> Int16 at 16 kHz (browser recording / decoded TTS).
export function toVoicePcm(float32, fromRate) {
  const ratio = fromRate / VOICE_RATE;
  const n = Math.floor(float32.length / ratio);
  const out = new Int16Array(n);
  for (let i = 0; i < n; i++) {
    const start = Math.floor(i * ratio), end = Math.max(start + 1, Math.floor((i + 1) * ratio));
    let sum = 0;
    for (let k = start; k < end && k < float32.length; k++) sum += float32[k];
    const v = Math.max(-1, Math.min(1, sum / (end - start)));
    out[i] = Math.round(v * 32767);
  }
  return out;
}

// ---- Live call audio (same layout as adpcmEncodeChunk in Adpcm.cpp):
// 'V' | flags | seq u16 LE | predictor i16 LE | index u8 | 0 | samples u16 LE | nibbles
export const CHUNK_HEADER = 10;
export const CALL_CHUNK_SAMPLES = 640;  // 40 ms at 16 kHz
export const MAX_CHUNK_SAMPLES = 1600;

export function newStream() {
  return { predictor: 0, index: 0, seq: 0 };
}

export function adpcmEncodeChunk(stream, pcm) {
  const n = Math.min(pcm.length, MAX_CHUNK_SAMPLES);
  const out = new Uint8Array(CHUNK_HEADER + Math.ceil(n / 2));
  const dv = new DataView(out.buffer);
  out[0] = 86;  // 'V'
  dv.setUint16(2, stream.seq & 0xffff, true);
  dv.setInt16(4, stream.predictor, true);
  out[6] = stream.index;
  dv.setUint16(8, n, true);
  const st = { predictor: stream.predictor, index: stream.index };
  const enc = (s) => {
    let step = ADPCM_STEP[st.index], diff = s - st.predictor, code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    if (diff >= step) { code |= 4; diff -= step; }
    step >>= 1;
    if (diff >= step) { code |= 2; diff -= step; }
    step >>= 1;
    if (diff >= step) code |= 1;
    adpcmStep(st, code);
    return code;
  };
  for (let i = 0, o = CHUNK_HEADER; i < n; i += 2, o++) out[o] = enc(pcm[i]) | ((i + 1 < n ? enc(pcm[i + 1]) : 0) << 4);
  stream.predictor = st.predictor;
  stream.index = st.index;
  stream.seq = (stream.seq + 1) & 0xffff;
  return out;
}

// Returns { seq, pcm: Int16Array } or null.
export function adpcmDecodeChunk(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.length < CHUNK_HEADER || bytes[0] !== 86) return null;
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const n = dv.getUint16(8, true);
  if (!n || n > MAX_CHUNK_SAMPLES || bytes.length < CHUNK_HEADER + Math.ceil(n / 2) || bytes[6] > 88) return null;
  const st = { predictor: dv.getInt16(4, true), index: bytes[6] };
  const pcm = new Int16Array(n);
  for (let i = 0; i < n; i++) {
    const b = bytes[CHUNK_HEADER + (i >> 1)];
    pcm[i] = adpcmStep(st, i & 1 ? b >> 4 : b & 15);
  }
  return { seq: dv.getUint16(2, true), pcm };
}
