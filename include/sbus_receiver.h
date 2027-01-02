#pragma once

#include <stdint.h>

#include "config.h"
#include "sbus_protocol.h"

// Reads raw SBUS from a spare ESP32 UART (currently GPIO4, UART2).
class SbusReceiver {
public:
    bool begin();
    void poll();

    // Consume the "new frame" flag; returns true once per decoded frame.
    bool takeFrame();
    bool valid() const;
    bool failsafe() const;
    uint32_t frameCount() const { return frames_; }
    uint32_t byteCount() const { return bytes_; }
    bool inverted() const { return inverted_; }
    uint16_t channelUs(uint8_t index) const;

private:
    void init(bool invert);
    void decode(const uint8_t frame[SBUS_FRAME_SIZE]);

    uint8_t frame_[SBUS_FRAME_SIZE] = {};
    uint8_t pos_ = 0;
    uint16_t channelsUs_[SBUS_CHANNELS] = {};
    uint32_t frames_ = 0;
    uint32_t bytes_ = 0;
    uint32_t lastFrameMs_ = 0;
    uint32_t lastToggleMs_ = 0;
    bool fresh_ = false;
    bool failsafe_ = false;
    bool begun_ = false;
    bool inverted_ = (SHINOBI_SBUS_INVERTED != 0);
};
