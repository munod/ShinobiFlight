#include <unity.h>

#include "ml_engine.h"
#include "msp_protocol.h"
#include "stick_arbitrator.h"

namespace {
StickArbitrator::Input centeredPilot() {
    StickArbitrator::Input in;
    in.roll = 1500;
    in.pitch = 1500;
    in.yaw = 1500;
    in.throttle = 1300;
    return in;
}
}  // namespace

void test_override_disabled_passes_pilot_untouched() {
    StickArbitrator arb;
    const auto pilot = centeredPilot();
    StickArbitrator::Correction ai;
    ai.roll = 100;
    ai.pitch = -100;
    ai.yaw = 50;
    ai.throttle = 100;
    const auto out = arb.update(pilot, ai, false);
    TEST_ASSERT_FALSE(out.aiActive);
    TEST_ASSERT_EQUAL_UINT16(pilot.roll, out.channels.roll);
    TEST_ASSERT_EQUAL_UINT16(pilot.pitch, out.channels.pitch);
    TEST_ASSERT_EQUAL_UINT16(pilot.yaw, out.channels.yaw);
    TEST_ASSERT_EQUAL_UINT16(pilot.throttle, out.channels.throttle);
}

void test_pilot_deflection_suppresses_ai_immediately() {
    StickArbitrator arb;
    auto pilot = centeredPilot();
    pilot.roll = 1500 + SHINOBI_STICK_DEADBAND_US + 1;
    StickArbitrator::Correction ai;
    ai.roll = 100;
    ai.pitch = 100;
    ai.yaw = 100;
    ai.throttle = 100;
    const auto out = arb.update(pilot, ai, true);
    TEST_ASSERT_FALSE(out.aiActive);
    TEST_ASSERT_EQUAL_UINT16(pilot.roll, out.channels.roll);
    TEST_ASSERT_EQUAL_UINT16(pilot.pitch, out.channels.pitch);
    TEST_ASSERT_EQUAL_UINT16(pilot.yaw, out.channels.yaw);
    TEST_ASSERT_EQUAL_UINT16(pilot.throttle, out.channels.throttle);
}

void test_ai_active_when_centered_and_override_on() {
    StickArbitrator arb;
    const auto pilot = centeredPilot();
    StickArbitrator::Correction ai;
    ai.roll = 10;  // within slew-step
    const auto out = arb.update(pilot, ai, true);
    TEST_ASSERT_TRUE(out.aiActive);
    TEST_ASSERT_EQUAL_UINT16(pilot.roll + 10, out.channels.roll);
    TEST_ASSERT_EQUAL_UINT16(pilot.pitch, out.channels.pitch);
}

void test_correction_is_clamped_and_slew_limited() {
    StickArbitrator arb;
    const auto pilot = centeredPilot();
    StickArbitrator::Correction ai;
    ai.roll = 5000;
    ai.pitch = -5000;
    ai.yaw = 5000;
    ai.throttle = 5000;
    const auto out = arb.update(pilot, ai, true);
    TEST_ASSERT_TRUE(out.aiActive);
    TEST_ASSERT_EQUAL_INT16(SHINOBI_AI_MAX_SLEW_US_PER_TICK, out.channels.roll - pilot.roll);

    // Keep requesting max correction: after enough ticks it must be clamped.
    for (int i = 0; i < 100; i++) {
        const auto step = arb.update(pilot, ai, true);
        TEST_ASSERT_TRUE(step.channels.roll <= pilot.roll + SHINOBI_AI_MAX_OFFSET_US);
        TEST_ASSERT_TRUE(step.channels.roll >= SHINOBI_RC_MIN_US);
        TEST_ASSERT_TRUE(step.channels.roll <= SHINOBI_RC_MAX_US);
        TEST_ASSERT_TRUE(step.channels.throttle <= SHINOBI_RC_MAX_US);
        TEST_ASSERT_TRUE(step.channels.pitch >= SHINOBI_RC_MIN_US);
    }
    const auto settled = arb.update(pilot, ai, true);
    TEST_ASSERT_EQUAL_UINT16(pilot.roll + SHINOBI_AI_MAX_OFFSET_US, settled.channels.roll);
    TEST_ASSERT_EQUAL_UINT16(pilot.pitch - SHINOBI_AI_MAX_OFFSET_US, settled.channels.pitch);
}

void test_msp_v1_round_trip() {
    const uint16_t channels[4] = {1500, 1000, 2000, 1234};
    uint8_t payload[8];
    for (int i = 0; i < 4; i++) mspWriteU16Le(&payload[i * 2], channels[i]);

    uint8_t buf[6 + 8];
    const size_t len = mspV1Encode(MSP_SET_RAW_RC, payload, sizeof(payload), buf, sizeof(buf), true);
    TEST_ASSERT_EQUAL_UINT32(14, len);
    TEST_ASSERT_EQUAL_UINT8('$', buf[0]);
    TEST_ASSERT_EQUAL_UINT8('M', buf[1]);
    TEST_ASSERT_EQUAL_UINT8('<', buf[2]);
    TEST_ASSERT_EQUAL_UINT8(8, buf[3]);
    TEST_ASSERT_EQUAL_UINT8(MSP_SET_RAW_RC, buf[4]);

    MspV1Parser parser;
    MspFrame frame;
    bool got = false;
    for (size_t i = 0; i < len; i++) {
        got = parser.feed(buf[i], frame) || got;
    }
    TEST_ASSERT_TRUE(got);
    TEST_ASSERT_EQUAL_UINT8(MSP_SET_RAW_RC, frame.cmd);
    TEST_ASSERT_EQUAL_UINT8(8, frame.payloadLen);
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_UINT16(channels[i], mspReadU16Le(&frame.payload[i * 2]));
    }
}

void test_msp_v1_rejects_bad_checksum() {
    uint8_t buf[16];
    const size_t len = mspV1Encode(MSP_RC, nullptr, 0, buf, sizeof(buf), false);
    TEST_ASSERT_EQUAL_UINT32(6, len);
    buf[len - 1] ^= 0xFF;
    MspV1Parser parser;
    MspFrame frame;
    bool got = false;
    for (size_t i = 0; i < len; i++) got = parser.feed(buf[i], frame) || got;
    TEST_ASSERT_FALSE(got);
}

void test_msp_v2_set_text_encode() {
    const char *text = "SHINOBI OK";
    const uint8_t textLen = 10;
    uint8_t payload[2 + 10];
    payload[0] = MSP2TEXT_CUSTOM_MSG_0;
    payload[1] = textLen;
    memcpy(&payload[2], text, textLen);

    uint8_t buf[32];
    const size_t len = mspV2Encode(MSP2_SET_TEXT, payload, sizeof(payload), buf, sizeof(buf), true);
    TEST_ASSERT_EQUAL_UINT32(9 + sizeof(payload), len);
    TEST_ASSERT_EQUAL_UINT8('$', buf[0]);
    TEST_ASSERT_EQUAL_UINT8('X', buf[1]);
    TEST_ASSERT_EQUAL_UINT8('<', buf[2]);
    TEST_ASSERT_EQUAL_UINT8(0x07, buf[4]);  // 0x3007 little endian
    TEST_ASSERT_EQUAL_UINT8(0x30, buf[5]);
    TEST_ASSERT_EQUAL_UINT8(0x0C, buf[6]);  // payload length 12
    TEST_ASSERT_EQUAL_UINT8(0x00, buf[7]);
    TEST_ASSERT_EQUAL_UINT8(MSP2TEXT_CUSTOM_MSG_0, buf[8]);

    uint8_t expectedCrc = 0;
    for (size_t i = 3; i < 8 + sizeof(payload); i++) {
        expectedCrc = mspCrc8DvbS2(expectedCrc, buf[i]);
    }
    TEST_ASSERT_EQUAL_UINT8(expectedCrc, buf[len - 1]);
}

void test_ml_engine_window_and_features() {
    MlEngine engine;
    MlSample sample = {};
    sample.gyro[0] = 100;
    sample.acc[2] = 2000;
    sample.rc[0] = 1500;
    for (size_t i = 0; i < MlEngine::WindowSize - 1; i++) {
        engine.push(sample);
        TEST_ASSERT_FALSE(engine.ready());
    }
    engine.push(sample);
    TEST_ASSERT_TRUE(engine.ready());
    TEST_ASSERT_EQUAL_UINT32(MlEngine::WindowSize, engine.count());

    float features[MlEngine::FeatureCount];
    engine.extractFeatures(features);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, features[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, features[3]);  // zero gyro variance
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 2000.0f, features[8]);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, features[13]);  // centered roll

    const MlResult result = engine.infer();
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT16(0, result.correction[i]);
    }
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_override_disabled_passes_pilot_untouched);
    RUN_TEST(test_pilot_deflection_suppresses_ai_immediately);
    RUN_TEST(test_ai_active_when_centered_and_override_on);
    RUN_TEST(test_correction_is_clamped_and_slew_limited);
    RUN_TEST(test_msp_v1_round_trip);
    RUN_TEST(test_msp_v1_rejects_bad_checksum);
    RUN_TEST(test_msp_v2_set_text_encode);
    RUN_TEST(test_ml_engine_window_and_features);
    return UNITY_END();
}
