#pragma once

#include <stdint.h>

#define SBUS_FRAME_SIZE 25
#define SBUS_HEADER 0x0F
#define SBUS_FOOTER 0x00
#define SBUS_CHANNELS 16
#define SBUS_FLAG_FRAME_LOST (1u << 2)
#define SBUS_FLAG_FAILSAFE (1u << 3)

// Decode 16 channels (11-bit raw values) from a 25-byte SBUS frame.
// Returns false if header/footer are invalid.
inline bool sbusDecodeFrame(const uint8_t frame[SBUS_FRAME_SIZE], uint16_t raw[SBUS_CHANNELS]) {
    if (frame[0] != SBUS_HEADER || frame[24] != SBUS_FOOTER) return false;
    for (uint8_t i = 0; i < SBUS_CHANNELS; i++) {
        const uint16_t bit = static_cast<uint16_t>(i) * 11u;
        const uint8_t byteIdx = static_cast<uint8_t>(1u + (bit / 8u));
        const uint8_t bitOff = static_cast<uint8_t>(bit % 8u);
        uint32_t v = static_cast<uint32_t>(frame[byteIdx]) |
                     (static_cast<uint32_t>(frame[byteIdx + 1]) << 8) |
                     (static_cast<uint32_t>(frame[byteIdx + 2]) << 16);
        raw[i] = static_cast<uint16_t>((v >> bitOff) & 0x7FFu);
    }
    return true;
}

// Betaflight/FrSky SBUS raw range (172..1811) -> normalized microseconds (1000..2000).
inline uint16_t sbusRawToUs(uint16_t raw) {
    constexpr int32_t kMinRaw = 172;
    constexpr int32_t kMaxRaw = 1811;
    int32_t r = raw;
    if (r < kMinRaw) r = kMinRaw;
    if (r > kMaxRaw) r = kMaxRaw;
    const int32_t us = 1000 + ((r - kMinRaw) * 1000) / (kMaxRaw - kMinRaw);
    return static_cast<uint16_t>(us);
}
