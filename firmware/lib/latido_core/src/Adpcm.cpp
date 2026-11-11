#include "Adpcm.h"

namespace latido {

namespace {
const int8_t kIndexTable[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
const int16_t kStepTable[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

struct State {
  int predictor = 0;
  int index = 0;
};

int16_t decodeNibble(State& st, uint8_t code) {
  int step = kStepTable[st.index];
  int diff = step >> 3;
  if (code & 4) diff += step;
  if (code & 2) diff += step >> 1;
  if (code & 1) diff += step >> 2;
  st.predictor += (code & 8) ? -diff : diff;
  if (st.predictor > 32767) st.predictor = 32767;
  if (st.predictor < -32768) st.predictor = -32768;
  st.index += kIndexTable[code];
  if (st.index < 0) st.index = 0;
  if (st.index > 88) st.index = 88;
  return static_cast<int16_t>(st.predictor);
}

uint8_t encodeSample(State& st, int16_t sample) {
  int step = kStepTable[st.index];
  int diff = sample - st.predictor;
  uint8_t code = 0;
  if (diff < 0) {
    code = 8;
    diff = -diff;
  }
  if (diff >= step) { code |= 4; diff -= step; }
  step >>= 1;
  if (diff >= step) { code |= 2; diff -= step; }
  step >>= 1;
  if (diff >= step) { code |= 1; }
  decodeNibble(st, code);  // keep the encoder's predictor identical to the decoder's
  return code;
}

void put32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}
uint32_t get32(const uint8_t* p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
}  // namespace

std::vector<uint8_t> adpcmEncode(const int16_t* pcm, size_t count, uint32_t rate) {
  std::vector<uint8_t> out;
  out.reserve(kAdpcmHeader + (count + 1) / 2);
  out.push_back('L'); out.push_back('A'); out.push_back('D'); out.push_back('1');
  put32(out, rate);
  put32(out, static_cast<uint32_t>(count));
  State st;
  for (size_t i = 0; i < count; i += 2) {
    uint8_t lo = encodeSample(st, pcm[i]);
    uint8_t hi = (i + 1 < count) ? encodeSample(st, pcm[i + 1]) : 0;
    out.push_back(static_cast<uint8_t>(lo | (hi << 4)));
  }
  return out;
}

int32_t adpcmDurationMs(const uint8_t* d, size_t len) {
  if (len < kAdpcmHeader || d[0] != 'L' || d[1] != 'A' || d[2] != 'D' || d[3] != '1') return -1;
  uint32_t rate = get32(d + 4), n = get32(d + 8);
  if (rate < 4000 || rate > 48000) return -1;
  if (len < kAdpcmHeader + (n + 1) / 2) return -1;
  return static_cast<int32_t>(static_cast<uint64_t>(n) * 1000 / rate);
}

bool adpcmDecode(const uint8_t* d, size_t len, std::vector<int16_t>& out, uint32_t& rate) {
  if (adpcmDurationMs(d, len) < 0) return false;
  rate = get32(d + 4);
  uint32_t n = get32(d + 8);
  out.resize(n);
  State st;
  for (uint32_t i = 0; i < n; ++i) {
    uint8_t byte = d[kAdpcmHeader + i / 2];
    out[i] = decodeNibble(st, (i & 1) ? (byte >> 4) : (byte & 0x0F));
  }
  return true;
}

std::vector<uint8_t> adpcmEncodeChunk(AdpcmStream& s, const int16_t* pcm, size_t count) {
  if (count > kMaxChunkSamples) count = kMaxChunkSamples;
  std::vector<uint8_t> out;
  out.reserve(kChunkHeader + (count + 1) / 2);
  uint16_t pred = static_cast<uint16_t>(static_cast<int16_t>(s.predictor));
  out.push_back('V');
  out.push_back(0);
  out.push_back(static_cast<uint8_t>(s.seq & 0xFF));
  out.push_back(static_cast<uint8_t>(s.seq >> 8));
  out.push_back(static_cast<uint8_t>(pred & 0xFF));
  out.push_back(static_cast<uint8_t>(pred >> 8));
  out.push_back(static_cast<uint8_t>(s.index));
  out.push_back(0);
  out.push_back(static_cast<uint8_t>(count & 0xFF));
  out.push_back(static_cast<uint8_t>(count >> 8));
  State st;
  st.predictor = s.predictor;
  st.index = s.index;
  for (size_t i = 0; i < count; i += 2) {
    uint8_t lo = encodeSample(st, pcm[i]);
    uint8_t hi = (i + 1 < count) ? encodeSample(st, pcm[i + 1]) : 0;
    out.push_back(static_cast<uint8_t>(lo | (hi << 4)));
  }
  s.predictor = st.predictor;
  s.index = st.index;
  ++s.seq;
  return out;
}

bool adpcmDecodeChunk(const uint8_t* d, size_t len, std::vector<int16_t>& out, uint16_t* seq) {
  if (len < kChunkHeader || d[0] != 'V') return false;
  size_t n = d[8] | (d[9] << 8);
  if (n == 0 || n > kMaxChunkSamples || len < kChunkHeader + (n + 1) / 2 || d[6] > 88) return false;
  if (seq) *seq = static_cast<uint16_t>(d[2] | (d[3] << 8));
  State st;
  st.predictor = static_cast<int16_t>(d[4] | (d[5] << 8));
  st.index = d[6];
  for (size_t i = 0; i < n; ++i) {
    uint8_t byte = d[kChunkHeader + i / 2];
    out.push_back(decodeNibble(st, (i & 1) ? (byte >> 4) : (byte & 0x0F)));
  }
  return true;
}

}  // namespace latido
