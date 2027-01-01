#include "msp_driver.h"

#include <Arduino.h>
#include <string.h>

#include "config.h"

namespace {
HardwareSerial &fcSerial = Serial1;
uint8_t encodeBuffer[6 + MSP_V1_MAX_PAYLOAD];
}  // namespace

bool MspDriver::begin() {
    fcSerial.begin(SHINOBI_FC_BAUD, SERIAL_8N1, SHINOBI_FC_UART_RX_PIN, SHINOBI_FC_UART_TX_PIN);
    return true;
}

void MspDriver::poll() {
    while (fcSerial.available() > 0) {
        const uint8_t byte = static_cast<uint8_t>(fcSerial.read());
        MspFrame frame;
        if (parser_.feed(byte, frame)) {
            if (count_ < FrameQueueSize) {
                const uint8_t tail = (head_ + count_) % FrameQueueSize;
                queue_[tail] = frame;
                count_++;
            } else {
                dropped_++;
            }
        }
    }
}

bool MspDriver::sendFrame(uint8_t cmd, const uint8_t *payload, uint8_t payloadLen) {
    const size_t len = mspV1Encode(cmd, payload, payloadLen, encodeBuffer, sizeof(encodeBuffer), true);
    if (len == 0) return false;
    fcSerial.write(encodeBuffer, len);
    return true;
}

bool MspDriver::sendRequest(uint8_t cmd) { return sendFrame(cmd, nullptr, 0); }

bool MspDriver::sendRawRc(const uint16_t *channels, uint8_t channelCount) {
    if (channelCount == 0 || channelCount > SHINOBI_RC_CHANNELS) return false;
    uint8_t payload[SHINOBI_RC_CHANNELS * 2];
    for (uint8_t i = 0; i < channelCount; i++) {
        mspWriteU16Le(&payload[i * 2], channels[i]);
    }
    return sendFrame(MSP_SET_RAW_RC, payload, static_cast<uint8_t>(channelCount * 2));
}

bool MspDriver::sendV2(uint16_t cmd, const uint8_t *payload, uint16_t payloadLen) {
    const size_t len =
        mspV2Encode(cmd, payload, payloadLen, encodeBuffer, sizeof(encodeBuffer), true);
    if (len == 0) return false;
    fcSerial.write(encodeBuffer, len);
    return true;
}

bool MspDriver::sendSetText(uint8_t textType, const char *text) {
    if (text == nullptr) return false;
    uint8_t payload[2 + SHINOBI_OSD_TEXT_MAX_LEN];
    size_t len = strlen(text);
    if (len > SHINOBI_OSD_TEXT_MAX_LEN) len = SHINOBI_OSD_TEXT_MAX_LEN;
    payload[0] = textType;
    payload[1] = static_cast<uint8_t>(len);
    memcpy(&payload[2], text, len);
    return sendV2(MSP2_SET_TEXT, payload, static_cast<uint16_t>(2 + len));
}

bool MspDriver::takeFrame(MspFrame &out) {
    if (count_ == 0) return false;
    out = queue_[head_];
    head_ = (head_ + 1) % FrameQueueSize;
    count_--;
    return true;
}

void MspDriver::sendDebugText(const char *text) {
    if (text == nullptr) return;
    Serial.print(text);
}
