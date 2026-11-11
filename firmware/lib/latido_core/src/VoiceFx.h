// Voice-note clean-up applied on the device before ADPCM encoding.
//
// The Core2's PDM mic sits behind the case and records boomy, muffled speech:
// measured on a real note, 2-4 kHz (consonants, intelligibility) was ~15 dB
// below normal speech balance, with rumble under 100 Hz and a low average level.
// This pass fixes all three:
//   1. high-pass (2nd-order Butterworth) to drop rumble and handling noise
//   2. high shelf to bring back presence / consonants
//   3. level normalization on the loud speech frames, capped so a silent room
//      is not pumped up, followed by a soft limiter so nothing clips
#pragma once

#include <cstddef>
#include <cstdint>

namespace latido {

struct VoiceFxConfig {
  float highpassHz = 100.f;
  float shelfHz = 1800.f;
  float shelfDb = 9.f;
  float targetDbfs = -14.f;  // RMS of the loud (95th percentile) 20 ms frames
  float maxGainDb = 18.f;
  float minGainDb = -6.f;
  float ceiling = 0.95f;     // soft limiter output never exceeds this (of full scale)
};

// Processes `pcm` in place. Safe for count == 0 and for silence.
void voicePolish(int16_t* pcm, size_t count, uint32_t sampleRate, const VoiceFxConfig& cfg = VoiceFxConfig());

}  // namespace latido
