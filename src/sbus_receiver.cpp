#include "sbus_receiver.h"

#include <Arduino.h>

namespace {
HardwareSerial &sbusSerial = Serial2;
}

void SbusReceiver::init(bool invert) {
    sbusSerial.end();
    sbusSerial.begin(SHINOBI_SBUS_BAUD, SERIAL_8E2, SHINOBI_SBUS_RX_PIN, -1, invert);
    inverted_ = invert;
    pos_ = 0;
    lastToggleMs_ = millis();
}

bool SbusReceiver::begin() {
    init(inverted_);
    begun_ = true;
    return true;
}

void SbusReceiver::poll() {
    if (!begun_) return;
    // Diagnostic fallback: if no valid SBUS frame arrives for 2 s, try the
    // opposite polarity (inverted/non-inverted SBUS).
    if (frames_ == 0 && (millis() - lastToggleMs_) >= 2000) {
        init(!inverted_);
    }
    while (sbusSerial.available() > 0) {
        const uint8_t byte = static_cast<uint8_t>(sbusSerial.read());
        bytes_++;
        if (pos_ == 0) {
            if (byte != SBUS_HEADER) continue;
            frame_[0] = byte;
            pos_ = 1;
            continue;
        }
        frame_[pos_++] = byte;
        if (pos_ >= SBUS_FRAME_SIZE) {
            const uint8_t flags = frame_[23];
            if (frame_[0] == SBUS_HEADER && frame_[24] == SBUS_FOOTER) {
                decode(frame_);
                failsafe_ = (flags & SBUS_FLAG_FAILSAFE) != 0;
                lastFrameMs_ = millis();
                frames_++;
                fresh_ = true;
            }
            pos_ = 0;
        }
    }
}

void SbusReceiver::decode(const uint8_t frame[SBUS_FRAME_SIZE]) {
    uint16_t raw[SBUS_CHANNELS];
    if (!sbusDecodeFrame(frame, raw)) return;
    for (uint8_t i = 0; i < SBUS_CHANNELS; i++) {
        channelsUs_[i] = sbusRawToUs(raw[i]);
    }
}

bool SbusReceiver::takeFrame() {
    const bool wasFresh = fresh_;
    fresh_ = false;
    return wasFresh;
}

bool SbusReceiver::valid() const {
    if (!begun_ || frames_ == 0) return false;
    if (failsafe_) return false;
    return (millis() - lastFrameMs_) <= SHINOBI_SBUS_TIMEOUT_MS;
}

bool SbusReceiver::failsafe() const { return failsafe_; }

uint16_t SbusReceiver::channelUs(uint8_t index) const {
    if (index >= SBUS_CHANNELS) return 1500;
    return channelsUs_[index];
}
