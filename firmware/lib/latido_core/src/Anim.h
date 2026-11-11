// Animation helpers: easing curves, the "lub-dub" heartbeat, and a tiny
// deterministic particle system. Pure math, no drawing, so it is unit tested.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace latido {
namespace anim {

static const float kPi = 3.14159265f;

inline float clamp01(float t) { return t < 0.f ? 0.f : (t > 1.f ? 1.f : t); }

// Normalized progress of an animation that started at `start` and lasts `dur`.
inline float progress(uint32_t start, uint32_t now, uint32_t dur) {
  if (dur == 0 || now <= start) return now >= start && dur == 0 ? 1.f : 0.f;
  return clamp01(static_cast<float>(now - start) / static_cast<float>(dur));
}

inline float linear(float t) { return clamp01(t); }
inline float easeOutCubic(float t) {
  t = clamp01(t);
  float u = 1.f - t;
  return 1.f - u * u * u;
}
inline float easeInCubic(float t) {
  t = clamp01(t);
  return t * t * t;
}
inline float easeInOutSine(float t) { return -(std::cos(kPi * clamp01(t)) - 1.f) / 2.f; }
inline float easeOutBack(float t) {
  t = clamp01(t);
  const float c1 = 1.70158f, c3 = c1 + 1.f;
  float u = t - 1.f;
  return 1.f + c3 * u * u * u + c1 * u * u;
}
inline float easeOutElastic(float t) {
  t = clamp01(t);
  if (t == 0.f || t == 1.f) return t;
  const float c4 = (2.f * kPi) / 3.f;
  return std::pow(2.f, -10.f * t) * std::sin((t * 10.f - 0.75f) * c4) + 1.f;
}

inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

// Heart scale over time: two quick beats ("lub-dub") then rest.
// Period ~1.1 s (about 55 bpm, a calm resting heart).
inline float heartbeat(uint32_t ms, float intensity = 1.f) {
  const float period = 1100.f;
  float t = std::fmod(static_cast<float>(ms), period);
  auto bump = [](float x, float c, float w, float a) {
    float d = (x - c) / w;
    return a * std::exp(-d * d);
  };
  return 1.f + intensity * (bump(t, 80.f, 45.f, 0.13f) + bump(t, 320.f, 50.f, 0.08f));
}

// Gentle 0..1 breathing used for glows and idle hints.
inline float breathe(uint32_t ms, float periodMs = 3200.f) {
  return 0.5f - 0.5f * std::cos(2.f * kPi * std::fmod(static_cast<float>(ms), periodMs) / periodMs);
}

// xorshift32: fast, deterministic, good enough for sparkles.
struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  float uniform() { return static_cast<float>(next() >> 8) * (1.f / 16777216.f); }
  float range(float a, float b) { return a + (b - a) * uniform(); }
};

struct Particle {
  float x = 0, y = 0, vx = 0, vy = 0;
  float age = 0, life = 0, size = 0;
  uint8_t shape = 0;  // 0 = heart, 1 = sparkle, 2 = dot
  uint8_t tint = 0;   // palette index chosen by the renderer
  bool alive = false;
  float fade() const { return life <= 0 ? 0.f : 1.f - clamp01(age / life); }
};

template <size_t N>
class ParticlePool {
 public:
  // Spawns up to `count` particles flying outward from (x, y). Returns how many spawned.
  size_t burst(float x, float y, int count, Rng& rng, uint8_t shape, float speedMin,
               float speedMax, float upBias = 0.f) {
    size_t spawned = 0;
    for (size_t i = 0; i < N && static_cast<int>(spawned) < count; ++i) {
      Particle& p = items_[i];
      if (p.alive) continue;
      float a = rng.range(0.f, 2.f * kPi);
      float sp = rng.range(speedMin, speedMax);
      p.x = x;
      p.y = y;
      p.vx = std::cos(a) * sp;
      p.vy = std::sin(a) * sp - upBias;
      p.age = 0;
      p.life = rng.range(700.f, 1400.f);
      p.size = rng.range(5.f, 13.f);
      p.shape = shape;
      p.tint = static_cast<uint8_t>(rng.next() % 4);
      p.alive = true;
      ++spawned;
    }
    return spawned;
  }

  // Advances the simulation. Velocities are px/s, gravity px/s^2.
  void update(float dtMs, float gravity = 140.f, float drag = 0.9f) {
    float dt = dtMs / 1000.f;
    float k = std::pow(drag, dt);
    for (auto& p : items_) {
      if (!p.alive) continue;
      p.age += dtMs;
      if (p.age >= p.life) {
        p.alive = false;
        continue;
      }
      p.vy += gravity * dt;
      p.vx *= k;
      p.vy *= k;
      p.x += p.vx * dt;
      p.y += p.vy * dt;
    }
  }

  size_t alive() const {
    size_t n = 0;
    for (const auto& p : items_) n += p.alive ? 1 : 0;
    return n;
  }
  void clear() {
    for (auto& p : items_) p.alive = false;
  }
  const Particle* begin() const { return items_; }
  const Particle* end() const { return items_ + N; }

 private:
  Particle items_[N];
};

}  // namespace anim
}  // namespace latido
