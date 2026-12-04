#pragma once

#include <stdint.h>

namespace terras_smart_discovery {
namespace quality {
constexpr uint16_t SCORE_MAX = 1000;
constexpr uint16_t SCORE_MIN_REPLY = 100;
constexpr uint32_t LATENCY_FLOOR_MS = 50;
constexpr uint8_t EMA_HISTORY_WEIGHT = 3;
constexpr uint16_t SWITCH_MARGIN = 100; // 10 percent hysteresis.
constexpr uint8_t SWITCH_CONFIRMATIONS = 3;

inline uint16_t responseScore(uint32_t latencyMs, uint32_t timeoutMs) {
  if (!timeoutMs || latencyMs >= timeoutMs) return SCORE_MIN_REPLY;
  if (latencyMs <= LATENCY_FLOOR_MS) return SCORE_MAX;
  const uint32_t span = timeoutMs - LATENCY_FLOOR_MS;
  const uint32_t penalty = (latencyMs - LATENCY_FLOOR_MS) *
      (SCORE_MAX - SCORE_MIN_REPLY) / span;
  return static_cast<uint16_t>(SCORE_MAX - penalty);
}

inline uint16_t update(uint16_t current, uint8_t &samples, uint16_t sample) {
  if (samples == 0) current = sample;
  else current = static_cast<uint16_t>(
      (static_cast<uint32_t>(current) * EMA_HISTORY_WEIGHT + sample) /
      (EMA_HISTORY_WEIGHT + 1));
  if (samples < 255) ++samples;
  return current;
}

inline uint16_t onReply(uint16_t current, uint8_t &samples, uint32_t latencyMs,
                        uint32_t timeoutMs) {
  return update(current, samples, responseScore(latencyMs, timeoutMs));
}

inline uint16_t onTimeout(uint16_t current, uint8_t &samples) {
  return update(current, samples, 0);
}

inline bool materiallyBetter(uint16_t candidate, uint16_t selected) {
  const uint32_t threshold = static_cast<uint32_t>(selected) +
      (static_cast<uint32_t>(selected) * SWITCH_MARGIN) / SCORE_MAX;
  return candidate > threshold;
}
} // namespace quality
} // namespace terras_smart_discovery
