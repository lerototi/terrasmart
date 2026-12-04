#pragma once

#include <esp_now.h>
#include <string.h>
#include "terrasmart_discovery_packet.h"

namespace terras_smart_discovery {
constexpr uint8_t BROADCAST_MAC[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
constexpr uint32_t BEACON_INTERVAL_MS = 1000;

inline bool ensureGatewayPeer(const uint8_t *mac, uint8_t channel) {
  if (esp_now_is_peer_exist(mac)) return true;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = channel;
  peer.ifidx = WIFI_IF_STA;
  return esp_now_add_peer(&peer) == ESP_OK;
}

inline bool sendGatewayPacket(const uint8_t *mac, const Packet &packet,
                              Profile profile = Profile::DIAGNOSTIC) {
  uint8_t wire[WIRE_SIZE];
  encode(packet, wire, profile);
  return esp_now_send(mac, wire, sizeof(wire)) == ESP_OK;
}
} // namespace terras_smart_discovery
