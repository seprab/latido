// IMA ADPCM voice codec (4 bits per sample, 4:1 vs 16-bit PCM).
// Container "LAD1": magic(4) | sampleRate u32 LE | sampleCount u32 LE | nibbles (low first).
// The same algorithm lives in relay/src/adpcm.js; shared/adpcm-golden.json keeps them identical.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace latido {

static const uint32_t kVoiceRate = 16000;
static const size_t kAdpcmHeader = 12;

std::vector<uint8_t> adpcmEncode(const int16_t* pcm, size_t count, uint32_t sampleRate);
// Returns false on a malformed buffer. `out` receives the decoded samples.
bool adpcmDecode(const uint8_t* data, size_t len, std::vector<int16_t>& out, uint32_t& sampleRate);
// Reads the header only (cheap): duration in ms, or -1 if malformed.
int32_t adpcmDurationMs(const uint8_t* data, size_t len);

// ---- Live call audio: a continuous stream cut into small binary chunks.
// Each chunk carries the codec state it starts from, so the stream has no
// clicks at chunk boundaries and any chunk can be decoded on its own.
// Layout: 'V' | flags | seq u16 LE | predictor i16 LE | index u8 | 0 | samples u16 LE | nibbles
static const size_t kChunkHeader = 10;
static const size_t kCallChunkSamples = 640;  // 40 ms at 16 kHz
static const size_t kMaxChunkSamples = 1600;

struct AdpcmStream {
  int predictor = 0;
  int index = 0;
  uint16_t seq = 0;
};

std::vector<uint8_t> adpcmEncodeChunk(AdpcmStream& st, const int16_t* pcm, size_t count);
// Decodes one chunk into `out` (appending). Returns false if malformed.
bool adpcmDecodeChunk(const uint8_t* data, size_t len, std::vector<int16_t>& out, uint16_t* seq = nullptr);

}  // namespace latido
