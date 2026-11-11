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
  float highpassHz = 120.f;
  float shelfHz = 1800.f;
  float shelfDb = 9.f;
  float targetDbfs = -14.f;  // RMS of the loud (95th percentile) 20 ms frames
  float maxGainDb = 18.f;
  float minGainDb = -6.f;
  float ceiling = 0.95f;     // soft limiter output never exceeds this (of full scale)
};

// Playback preset for the Core2's small speaker, applied to every voice note
// before it plays. The speaker reproduces almost nothing below ~400 Hz, so the
// low fundamentals of a voice only add buzz and steal headroom; cutting them
// and lifting presence makes speech clearer and louder at the same volume.
inline VoiceFxConfig speakerVoiceFx() {
  VoiceFxConfig c;
  c.highpassHz = 250.f;
  c.shelfHz = 2500.f;
  c.shelfDb = 4.f;
  c.targetDbfs = -12.f;
  c.maxGainDb = 12.f;
  c.minGainDb = -6.f;
  return c;
}

// Processes `pcm` in place. Safe for count == 0 and for silence.
void voicePolish(int16_t* pcm, size_t count, uint32_t sampleRate, const VoiceFxConfig& cfg = VoiceFxConfig());

}  // namespace latido
