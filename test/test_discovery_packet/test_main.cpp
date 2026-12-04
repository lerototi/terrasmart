#include <unity.h>
#include <string.h>
#include "terrasmart_discovery_packet.h"
#include "terrasmart_discovery_quality.h"

using namespace terras_smart_discovery;

void test_wire_format_and_sequence() {
  const Packet packet = {PROBE, 1, 0x12345678, 0x89abcdef};
  const uint8_t expected[] = {'T', 'S', 2, 2, 1, 0x78, 0x56, 0x34, 0x12,
                              0xef, 0xcd, 0xab, 0x89};
  uint8_t wire[WIRE_SIZE] = {};
  encode(packet, wire);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, wire, sizeof(expected));
  Packet decoded = {};
  TEST_ASSERT_TRUE(decode(wire, sizeof(wire), 1, 0x12345678, decoded) == DecodeResult::OK);
  TEST_ASSERT_EQUAL_UINT32(0x89abcdef, decoded.sequence);
  TEST_ASSERT_EQUAL_UINT8(PROBE, decoded.type);
}

void test_rejects_malformed_and_other_network() {
  const Packet packet = {BEACON, 1, 0x12345678, 42};
  uint8_t wire[WIRE_SIZE + 1] = {};
  encode(packet, wire);
  Packet decoded = {};
  TEST_ASSERT_TRUE(decode(nullptr, WIRE_SIZE, 1, packet.networkId, decoded) == DecodeResult::INVALID);
  for (size_t length = 0; length < WIRE_SIZE; ++length)
    TEST_ASSERT_TRUE(decode(wire, length, 1, packet.networkId, decoded) == DecodeResult::INVALID);
  TEST_ASSERT_TRUE(decode(wire, sizeof(wire), 1, packet.networkId, decoded) == DecodeResult::INVALID);
  TEST_ASSERT_TRUE(decode(wire, WIRE_SIZE, 1, 0x12345679, decoded) == DecodeResult::WRONG_NETWORK);
  TEST_ASSERT_TRUE(decode(wire, WIRE_SIZE, 6, packet.networkId, decoded) == DecodeResult::INVALID);
  wire[2] = 1;
  TEST_ASSERT_TRUE(decode(wire, WIRE_SIZE, 1, packet.networkId, decoded) == DecodeResult::INVALID);
  wire[2] = VERSION; wire[3] = 0xff;
  TEST_ASSERT_TRUE(decode(wire, WIRE_SIZE, 1, packet.networkId, decoded) == DecodeResult::INVALID);
  wire[3] = BEACON; wire[0] = 'X';
  TEST_ASSERT_TRUE(decode(wire, WIRE_SIZE, 1, packet.networkId, decoded) == DecodeResult::INVALID);
}

void test_data_pilot_wire_types_cannot_cross_discovery_profiles() {
  const uint32_t network = TERRASMART_DISCOVERY_NETWORK_ID;
  const uint8_t expectedTypes[] = {4, 5, 6};
  for (uint8_t type = BEACON; type <= REPLY; ++type) {
    const Packet packet = {type, 1, network, 0x1234};
    uint8_t wire[WIRE_SIZE];
    Packet decoded = {};
    encode(packet, wire, Profile::DATA_PILOT);
    TEST_ASSERT_EQUAL_UINT8(expectedTypes[type - BEACON], wire[3]);
    TEST_ASSERT_TRUE(decode(wire, sizeof(wire), 1, network, decoded) == DecodeResult::INVALID);
    TEST_ASSERT_TRUE(decode(wire, sizeof(wire), 1, network, decoded, Profile::DATA_PILOT) == DecodeResult::OK);
    TEST_ASSERT_EQUAL_UINT8(type, decoded.type);
    TEST_ASSERT_EQUAL_UINT32(packet.sequence, decoded.sequence);
    TEST_ASSERT_TRUE(decode(wire, sizeof(wire), 1, network + 1, decoded, Profile::DATA_PILOT) == DecodeResult::WRONG_NETWORK);

    encode(packet, wire);
    TEST_ASSERT_TRUE(decode(wire, sizeof(wire), 1, network, decoded, Profile::DATA_PILOT) == DecodeResult::INVALID);
  }
}

void test_quality_uses_latency_and_timeout_with_hysteresis() {
  uint8_t samples = 0;
  uint16_t score = quality::onReply(0, samples, 40, 800);
  TEST_ASSERT_EQUAL_UINT16(1000, score);
  score = quality::onReply(score, samples, 700, 800);
  TEST_ASSERT_TRUE(score < 1000);
  const uint16_t beforeTimeout = score;
  score = quality::onTimeout(score, samples);
  TEST_ASSERT_TRUE(score < beforeTimeout);
  TEST_ASSERT_TRUE(quality::materiallyBetter(900, 700));
  TEST_ASSERT_FALSE(quality::materiallyBetter(760, 700));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_wire_format_and_sequence);
  RUN_TEST(test_rejects_malformed_and_other_network);
  RUN_TEST(test_data_pilot_wire_types_cannot_cross_discovery_profiles);
  RUN_TEST(test_quality_uses_latency_and_timeout_with_hysteresis);
  return UNITY_END();
}
