#pragma once

#include <stdint.h>

#include "msp_protocol.h"

// Non-blocking MSPv1 transport over the FC UART.
class MspDriver {
public:
    bool begin();
    void poll();

    bool sendFrame(uint8_t cmd, const uint8_t *payload, uint8_t payloadLen);
    bool sendRequest(uint8_t cmd);
    bool sendRawRc(const uint16_t *channels, uint8_t channelCount);

    // Pop the oldest received frame (FIFO order preserved).
    bool takeFrame(MspFrame &out);
    uint32_t droppedFrames() const { return dropped_; }
    void sendDebugText(const char *text);

private:
    static constexpr uint8_t FrameQueueSize = 16;
    MspV1Parser parser_;
    MspFrame queue_[FrameQueueSize];
    uint8_t head_ = 0;
    uint8_t count_ = 0;
    uint32_t dropped_ = 0;
};
