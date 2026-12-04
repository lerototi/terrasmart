#pragma once

#include <stdint.h>

namespace terras_smart_discovery {
namespace quality {
constexpr uint16_t SCORE_MAX = 1000;
constexpr uint16_t SCORE_MIN_REPLY = 100;
constexpr uint32_t FAST_LATENCY_MS = 2;
constexpr uint32_t LATENCY_KNEE_MS = 20;
constexpr uint16_t FAST_PENALTY_PER_MS = 30;
constexpr uint16_t KNEE_SCORE = SCORE_MAX -
    (LATENCY_KNEE_MS - FAST_LATENCY_MS) * FAST_PENALTY_PER_MS;
constexpr uint8_t EMA_HISTORY_WEIGHT = 3;
constexpr uint8_t SWITCH_MARGIN_PCT = 10;
constexpr uint8_t SWITCH_CONFIRMATIONS = 3;
constexpr uint8_t MIN_SAMPLES = 6;
constexpr uint32_t HOLD_MS = 30000;

inline uint16_t responseScore(uint32_t latencyMs, uint32_t timeoutMs) {
  if (latencyMs >= timeoutMs) return 0;
  if (latencyMs <= FAST_LATENCY_MS) return SCORE_MAX;
  if (latencyMs <= LATENCY_KNEE_MS)
    return SCORE_MAX - (latencyMs - FAST_LATENCY_MS) * FAST_PENALTY_PER_MS;
  const uint32_t span = timeoutMs - LATENCY_KNEE_MS;
  const uint64_t penalty = static_cast<uint64_t>(latencyMs - LATENCY_KNEE_MS) *
      (KNEE_SCORE - SCORE_MIN_REPLY) / span;
  return static_cast<uint16_t>(KNEE_SCORE - penalty);
}

inline uint16_t update(uint16_t current, uint8_t &samples, uint16_t sample) {
  if (samples == 0) current = sample;
  else {
    const int32_t delta = static_cast<int32_t>(sample) - current;
    const int32_t step = delta / (EMA_HISTORY_WEIGHT + 1);
    // Let sustained equal samples converge even after integer rounding.
    current += step ? step : (delta > 0) - (delta < 0);
  }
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
  return static_cast<uint32_t>(candidate) * 100 >
      static_cast<uint32_t>(selected) * (100 + SWITCH_MARGIN_PCT);
}

inline bool eligible(uint32_t now, uint32_t selectedAt, uint16_t candidate,
                     uint8_t candidateSamples, uint16_t selected, uint8_t selectedSamples) {
  return now - selectedAt >= HOLD_MS && candidateSamples >= MIN_SAMPLES &&
         selectedSamples >= MIN_SAMPLES && materiallyBetter(candidate, selected);
}

inline bool observeAdvantage(uint8_t &streak, bool eligibleNow, bool challengerReply) {
  if (!eligibleNow) streak = 0;
  else if (challengerReply && streak < SWITCH_CONFIRMATIONS) ++streak;
  return challengerReply && streak >= SWITCH_CONFIRMATIONS;
}
} // namespace quality
} // namespace terras_smart_discovery
