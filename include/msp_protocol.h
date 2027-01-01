#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// MSPv1 framing constants.
#define MSP_V1_FRAME_START '$'
#define MSP_V1_FRAME_IDENT 'M'
#define MSP_V1_DIRECTION_TO_FC '<'
#define MSP_V1_DIRECTION_FROM_FC '>'

// MSP command IDs used by the bridge.
#define MSP_API_VERSION 1
#define MSP_FC_VARIANT 2
#define MSP_FC_VERSION 3
#define MSP_STATUS 101
#define MSP_RAW_IMU 102
#define MSP_RC 105
#define MSP_SET_RAW_RC 200
#define MSP_ATTITUDE 108
#define MSP_ANALOG 110

#define MSP_V1_MAX_PAYLOAD 255

// MSPv2 framing / commands.
#define MSP_V2_MAGIC 'X'
#define MSP2_SET_TEXT 0x3007
#define MSP2TEXT_CUSTOM_MSG_0 7
#define MSP2TEXT_CUSTOM_MSG_COUNT 4

inline uint8_t mspCrc8DvbS2(uint8_t crc, uint8_t byte) {
    crc ^= byte;
    for (int i = 0; i < 8; i++) {
        if (crc & 0x80) {
            crc = static_cast<uint8_t>((crc << 1) ^ 0xD5);
        } else {
            crc = static_cast<uint8_t>(crc << 1);
        }
    }
    return crc;
}

// Serialize an MSPv2 native frame:
// '$X<', flags(1), cmd(2 LE), size(2 LE), payload, crc8_dvb_s2.
inline size_t mspV2Encode(uint16_t cmd, const uint8_t *payload, uint16_t payloadLen,
                         uint8_t *out, size_t outCapacity, bool toFc = true) {
    const size_t frameLen = 9u + payloadLen;
    if (out == nullptr || outCapacity < frameLen) {
        return 0;
    }
    out[0] = MSP_V1_FRAME_START;
    out[1] = MSP_V2_MAGIC;
    out[2] = toFc ? MSP_V1_DIRECTION_TO_FC : MSP_V1_DIRECTION_FROM_FC;
    out[3] = 0;  // flags
    out[4] = static_cast<uint8_t>(cmd & 0xFF);
    out[5] = static_cast<uint8_t>((cmd >> 8) & 0xFF);
    out[6] = static_cast<uint8_t>(payloadLen & 0xFF);
    out[7] = static_cast<uint8_t>((payloadLen >> 8) & 0xFF);
    if (payloadLen > 0 && payload != nullptr) {
        memcpy(&out[8], payload, payloadLen);
    }
    uint8_t crc = 0;
    for (size_t i = 3; i < 8u + payloadLen; i++) {
        crc = mspCrc8DvbS2(crc, out[i]);
    }
    out[8 + payloadLen] = crc;
    return frameLen;
}

struct MspFrame {
    uint8_t cmd;
    uint8_t payload[MSP_V1_MAX_PAYLOAD];
    uint8_t payloadLen;
};

// XOR checksum over size, cmd and payload.
inline uint8_t mspV1Checksum(uint8_t cmd, const uint8_t *payload, uint8_t payloadLen) {
    uint8_t crc = cmd ^ payloadLen;
    for (uint8_t i = 0; i < payloadLen; i++) {
        crc ^= payload[i];
    }
    return crc;
}

// Serialize an MSPv1 frame. `toFc` chooses the direction marker ('<' or '>').
// Returns the number of bytes written, or 0 if the buffer is too small.
inline size_t mspV1Encode(uint8_t cmd, const uint8_t *payload, uint8_t payloadLen,
                          uint8_t *out, size_t outCapacity, bool toFc = true) {
    const size_t frameLen = 6u + payloadLen;
    if (out == nullptr || outCapacity < frameLen) {
        return 0;
    }
    out[0] = MSP_V1_FRAME_START;
    out[1] = MSP_V1_FRAME_IDENT;
    out[2] = toFc ? MSP_V1_DIRECTION_TO_FC : MSP_V1_DIRECTION_FROM_FC;
    out[3] = payloadLen;
    out[4] = cmd;
    if (payloadLen > 0 && payload != nullptr) {
        memcpy(&out[5], payload, payloadLen);
    }
    out[5 + payloadLen] = mspV1Checksum(cmd, payload, payloadLen);
    return frameLen;
}

// Write little-endian 16-bit value (RC channel and similar fields).
inline void mspWriteU16Le(uint8_t *dst, uint16_t value) {
    dst[0] = static_cast<uint8_t>(value & 0xFF);
    dst[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

inline uint16_t mspReadU16Le(const uint8_t *src) {
    return static_cast<uint16_t>(src[0]) | (static_cast<uint16_t>(src[1]) << 8);
}

// Incremental MSPv1 parser. Feed bytes with feed(); on a valid frame copy()
// returns true and fills `frame`.
class MspV1Parser {
public:
    void reset() { state_ = State::Idle; }

    bool feed(uint8_t byte, MspFrame &frame) {
        switch (state_) {
            case State::Idle:
                if (byte == MSP_V1_FRAME_START) state_ = State::Ident;
                break;
            case State::Ident:
                state_ = (byte == MSP_V1_FRAME_IDENT) ? State::Direction : State::Idle;
                break;
            case State::Direction:
                if (byte == MSP_V1_DIRECTION_TO_FC || byte == MSP_V1_DIRECTION_FROM_FC) {
                    state_ = State::Length;
                } else {
                    state_ = State::Idle;
                }
                break;
            case State::Length:
                len_ = byte;
                state_ = State::Command;
                break;
            case State::Command:
                cmd_ = byte;
                index_ = 0;
                crc_ = cmd_ ^ len_;
                state_ = (len_ > 0) ? State::Payload : State::Checksum;
                break;
            case State::Payload:
                payload_[index_++] = byte;
                crc_ ^= byte;
                if (index_ >= len_) state_ = State::Checksum;
                break;
            case State::Checksum:
                state_ = State::Idle;
                if (byte != crc_) return false;
                frame.cmd = cmd_;
                frame.payloadLen = len_;
                if (len_ > 0) memcpy(frame.payload, payload_, len_);
                return true;
            default:
                state_ = State::Idle;
                break;
        }
        return false;
    }

private:
    enum class State : uint8_t { Idle, Ident, Direction, Length, Command, Payload, Checksum };
    State state_ = State::Idle;
    uint8_t len_ = 0;
    uint8_t cmd_ = 0;
    uint8_t index_ = 0;
    uint8_t crc_ = 0;
    uint8_t payload_[MSP_V1_MAX_PAYLOAD] = {};
};
