#include "VoiceFx.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace latido {
namespace {

const float kPi = 3.14159265358979f;

// RBJ audio-EQ-cookbook biquad, direct form I. State lives here, so the
// caller may overwrite the input buffer in place.
struct Biquad {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  float x1 = 0, x2 = 0, y1 = 0, y2 = 0;

  float run(float x) {
    float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1; x1 = x;
    y2 = y1; y1 = y;
    return y;
  }

  void set(float nb0, float nb1, float nb2, float a0, float na1, float na2) {
    b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
  }

  static Biquad highpass(float hz, float rate) {
    Biquad f;
    float w = 2 * kPi * hz / rate, c = std::cos(w), alpha = std::sin(w) / (2 * 0.70710678f);
    f.set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
    return f;
  }

  static Biquad highShelf(float hz, float db, float rate) {
    Biquad f;
    float A = std::pow(10.f, db / 40.f), w = 2 * kPi * hz / rate, c = std::cos(w);
    float alpha = std::sin(w) / 2 * std::sqrt(2.f);  // shelf slope S = 1
    float sa = 2 * std::sqrt(A) * alpha;
    f.set(A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
          (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    return f;
  }
};

struct Chain {
  Biquad hp, shelf;
  Chain(const VoiceFxConfig& cfg, float rate)
      : hp(Biquad::highpass(cfg.highpassHz, rate)), shelf(Biquad::highShelf(cfg.shelfHz, cfg.shelfDb, rate)) {}
  float run(float x) { return shelf.run(hp.run(x)); }  // x and result in full-scale units
};

float softLimit(float x, float ceiling) {
  const float knee = 0.6f * ceiling;
  float a = std::fabs(x);
  if (a <= knee) return x;
  float span = ceiling - knee;
  float y = knee + span * std::tanh((a - knee) / span);
  return x < 0 ? -y : y;
}

}  // namespace

void voicePolish(int16_t* pcm, size_t count, uint32_t sampleRate, const VoiceFxConfig& cfg) {
  if (!pcm || count == 0 || sampleRate == 0) return;
  const float rate = static_cast<float>(sampleRate);
  const float scale = 1.f / 32768.f;

  // Pass 1: measure the filtered signal's loud-frame level (input left untouched).
  const size_t frame = std::max<size_t>(1, sampleRate / 50);  // 20 ms
  std::vector<float> frameRms;
  frameRms.reserve(count / frame + 1);
  {
    Chain ch(cfg, rate);
    double acc = 0;
    size_t inFrame = 0;
    for (size_t i = 0; i < count; ++i) {
      float y = ch.run(pcm[i] * scale);
      acc += static_cast<double>(y) * y;
      if (++inFrame == frame) {
        frameRms.push_back(static_cast<float>(std::sqrt(acc / frame)));
        acc = 0;
        inFrame = 0;
      }
    }
    if (frameRms.empty()) frameRms.push_back(static_cast<float>(std::sqrt(acc / std::max<size_t>(1, inFrame))));
  }
  size_t k = (frameRms.size() - 1) * 95 / 100;
  std::nth_element(frameRms.begin(), frameRms.begin() + k, frameRms.end());
  float loud = frameRms[k];

  float gain = 1.f;
  if (loud > 1e-5f) {
    float want = std::pow(10.f, cfg.targetDbfs / 20.f) / loud;
    gain = std::min(std::max(want, std::pow(10.f, cfg.minGainDb / 20.f)), std::pow(10.f, cfg.maxGainDb / 20.f));
  }

  // Pass 2: filter again from the same input, apply gain and limit, write in place.
  Chain ch(cfg, rate);
  for (size_t i = 0; i < count; ++i) {
    float y = softLimit(ch.run(pcm[i] * scale) * gain, cfg.ceiling);
    pcm[i] = static_cast<int16_t>(std::lrint(std::max(-1.f, std::min(1.f, y)) * 32767.f));
  }
}

}  // namespace latido
