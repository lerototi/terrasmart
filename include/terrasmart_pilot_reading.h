#pragma once

#include <fdrs_datatypes.h>
#include "terrasmart_data_v1.h"
#include "terrasmart_discovery_packet.h"

namespace terras_smart_pilot {
constexpr uint32_t READING_INTERVAL_MS = 2000;

inline bool encodeReading(const uint8_t *source, const uint8_t *destination,
                          uint32_t bootId, uint32_t sequence, uint8_t *wire) {
  using namespace terras_smart_data_v1;
  Frame frame = {};
  frame.networkId = TERRASMART_DISCOVERY_NETWORK_ID;
  memcpy(frame.source, source, 6);
  memcpy(frame.destination, destination, 6);
  frame.bootId = bootId;
  frame.sequence = sequence;
  frame.hopLimit = 1;
  // Synthetic FDRS reading keeps sensor wiring independent from the radio test.
  frame.reading = {42, LEVEL_T, 23.5f};
  return encode(frame, wire, FRAME_SIZE);
}
} // namespace terras_smart_pilot
