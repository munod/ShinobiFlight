#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "config.h"
#include "msp_driver.h"
#include "stick_arbitrator.h"

MspDriver msp;

namespace {

struct SharedState {
    uint16_t rcChannels[SHINOBI_RC_CHANNELS];
    uint32_t rcSeq;

    int16_t gyro[3];
    int16_t acc[3];

    StickArbitrator::Input pilot;
    StickArbitrator::Correction ai;
    StickArbitrator::Output output;

    bool overrideSwitch;
    uint16_t pilotRollBase;
    uint16_t sentRoll;
    uint16_t fbRoll;

    char fcVariant[5];
    uint8_t apiMajor;
    uint8_t apiMinor;
    bool gotVariant;
    bool gotApiVersion;

    uint32_t framesRx;
    uint32_t rawImuFrames;
    uint32_t rcFrames;
    uint32_t droppedFrames;
};

portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
SharedState shared = {};

void taskMspBridge(void *) {
    TickType_t lastWake = xTaskGetTickCount();
    uint32_t lastProbeMs = 0;

    // Keep the driver global: its 16-slot frame queue is too large for a
    // 4 KB task stack.
    msp.begin();

    uint32_t framesRx = 0;
    uint32_t rawImuFrames = 0;
    uint32_t rcFrames = 0;
    char fcVariant[5] = {0};
    uint8_t apiMajor = 0;
    uint8_t apiMinor = 0;
    bool gotVariant = false;
    bool gotApiVersion = false;

    for (;;) {
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(4));  // 250 Hz

        msp.poll();
        MspFrame frame;
        while (msp.takeFrame(frame)) {
            framesRx++;
            if (frame.cmd == MSP_RC && frame.payloadLen >= 8) {
                const uint8_t channelCount = frame.payloadLen / 2;
                const uint8_t n = channelCount < SHINOBI_RC_CHANNELS ? channelCount
                                                                     : SHINOBI_RC_CHANNELS;
                uint16_t channels[SHINOBI_RC_CHANNELS] = {0};
                for (uint8_t i = 0; i < n; i++) {
                    channels[i] = mspReadU16Le(&frame.payload[i * 2]);
                }
                portENTER_CRITICAL(&stateMux);
                memcpy(shared.rcChannels, channels, sizeof(channels));
                shared.rcSeq++;
                portEXIT_CRITICAL(&stateMux);
                rcFrames++;
            } else if (frame.cmd == MSP_RAW_IMU && frame.payloadLen >= 12) {
                int16_t acc[3];
                int16_t gyro[3];
                for (int i = 0; i < 3; i++) {
                    acc[i] = static_cast<int16_t>(mspReadU16Le(&frame.payload[i * 2]));
                    gyro[i] = static_cast<int16_t>(mspReadU16Le(&frame.payload[(i + 3) * 2]));
                }
                portENTER_CRITICAL(&stateMux);
                memcpy(shared.acc, acc, sizeof(acc));
                memcpy(shared.gyro, gyro, sizeof(gyro));
                portEXIT_CRITICAL(&stateMux);
                rawImuFrames++;
            } else if (frame.cmd == MSP_FC_VARIANT && frame.payloadLen > 0) {
                const uint8_t n = frame.payloadLen < 4 ? frame.payloadLen : 4;
                memcpy(fcVariant, frame.payload, n);
                fcVariant[n] = 0;
                if (!gotVariant) {
                    gotVariant = true;
                    portENTER_CRITICAL(&stateMux);
                    memcpy(shared.fcVariant, fcVariant, sizeof(fcVariant));
                    shared.gotVariant = true;
                    portEXIT_CRITICAL(&stateMux);
                    Serial.printf("[MSP] FC variant: %s\n", fcVariant);
                }
            } else if (frame.cmd == MSP_API_VERSION && frame.payloadLen >= 3) {
                apiMajor = frame.payload[1];
                apiMinor = frame.payload[2];
                if (!gotApiVersion) {
                    gotApiVersion = true;
                    portENTER_CRITICAL(&stateMux);
                    shared.apiMajor = apiMajor;
                    shared.apiMinor = apiMinor;
                    shared.gotApiVersion = true;
                    portEXIT_CRITICAL(&stateMux);
                    Serial.printf("[MSP] API version: %u.%u (protocol %u)\n", apiMajor, apiMinor,
                                  frame.payload[0]);
                }
            }
        }

        if (!gotVariant || !gotApiVersion) {
            if (millis() - lastProbeMs >= 1000) {
                lastProbeMs = millis();
                if (!gotVariant) msp.sendRequest(MSP_FC_VARIANT);
                if (!gotApiVersion) msp.sendRequest(MSP_API_VERSION);
            }
        }

        StickArbitrator::Output out;
        bool overrideOn = false;
        portENTER_CRITICAL(&stateMux);
        out = shared.output;
        overrideOn = shared.overrideSwitch;
        shared.framesRx = framesRx;
        shared.rawImuFrames = rawImuFrames;
        shared.rcFrames = rcFrames;
        shared.droppedFrames = msp.droppedFrames();
        portEXIT_CRITICAL(&stateMux);

        msp.sendRequest(MSP_RAW_IMU);
        msp.sendRequest(MSP_RC);
        if (overrideOn) {
            // FC map is TAER1234: MSP_SET_RAW_RC payload uses raw transmitter
            // order T,A,E,R (whereas MSP_RC replies in internal R,P,Y,T order).
            const uint16_t channels[4] = {out.channels.throttle, out.channels.roll,
                                          out.channels.pitch, out.channels.yaw};
            msp.sendRawRc(channels, 4);
        }
    }
}

void taskStickArbitrator(void *) {
    StickArbitrator arbitrator;
    StickArbitrator::Input pilot = {1500, 1500, 1500, 1000};
    bool overrideSwitch = false;
    uint16_t lastSeq = 0;
    uint16_t lastFcRoll = 1500;

    for (;;) {
        uint16_t rcCopy[SHINOBI_RC_CHANNELS] = {0};
        uint32_t seq = 0;
        StickArbitrator::Correction ai;
        bool newData = false;
        portENTER_CRITICAL(&stateMux);
        seq = shared.rcSeq;
        ai = shared.ai;
        if (seq != lastSeq) {
            memcpy(rcCopy, shared.rcChannels, sizeof(rcCopy));
            lastSeq = seq;
            newData = true;
        }
        portEXIT_CRITICAL(&stateMux);

        if (newData) {
            lastFcRoll = rcCopy[0];
            const bool newOverride =
                rcCopy[SHINOBI_OVERRIDE_AUX_CHANNEL_INDEX] >= SHINOBI_OVERRIDE_ON_THRESHOLD_US;
            // While MSP OVERRIDE is active the FC replaces channels 0..3 with
            // our own injected values, so MSP_RC no longer exposes the raw
            // sticks. Hold the last known pilot values until a raw receiver
            // tap (SBUS) is available.
            if (!newOverride) {
                pilot.roll = rcCopy[0];
                pilot.pitch = rcCopy[1];
                pilot.yaw = rcCopy[2];
                pilot.throttle = rcCopy[3];
            }
            overrideSwitch = newOverride;
        }

        const auto out = arbitrator.update(pilot, ai, overrideSwitch);

        portENTER_CRITICAL(&stateMux);
        shared.pilot = pilot;
        shared.output = out;
        shared.overrideSwitch = overrideSwitch;
        shared.pilotRollBase = pilot.roll;
        shared.sentRoll = out.channels.roll;
        shared.fbRoll = lastFcRoll;
        portEXIT_CRITICAL(&stateMux);

        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

void taskDebug(void *) {
    uint32_t prevFrames = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        SharedState snap;
        portENTER_CRITICAL(&stateMux);
        memcpy(&snap, &shared, sizeof(snap));
        portEXIT_CRITICAL(&stateMux);

        const uint32_t rxRate = snap.framesRx - prevFrames;
        prevFrames = snap.framesRx;
        const bool linked = snap.gotVariant && snap.gotApiVersion;
        Serial.printf(
            "[hb] bridge=%dHz ai=%d rx=%lu/s imu=%lu rc=%lu drop=%lu total=%lu fc=%s api=%u.%u "
            "aux=%u,%u,%u,%u,%u ovr=%d roll=%u/%u/%u\n",
            SHINOBI_BRIDGE_HZ, 0, static_cast<unsigned long>(rxRate),
            static_cast<unsigned long>(snap.rawImuFrames),
            static_cast<unsigned long>(snap.rcFrames),
            static_cast<unsigned long>(snap.droppedFrames),
            static_cast<unsigned long>(snap.framesRx),
            linked && snap.fcVariant[0] ? snap.fcVariant : "?",
            static_cast<unsigned>(snap.apiMajor), static_cast<unsigned>(snap.apiMinor),
            static_cast<unsigned>(snap.rcChannels[4]),
            static_cast<unsigned>(snap.rcChannels[5]),
            static_cast<unsigned>(snap.rcChannels[6]),
            static_cast<unsigned>(snap.rcChannels[7]),
            static_cast<unsigned>(snap.rcChannels[8]), snap.overrideSwitch ? 1 : 0,
            static_cast<unsigned>(snap.pilotRollBase), static_cast<unsigned>(snap.sentRoll),
            static_cast<unsigned>(snap.fbRoll));
    }
}

}  // namespace

void setup() {
    Serial.begin(SHINOBI_DEBUG_BAUD);
    delay(300);

    // RF isolation: never leave Wi-Fi/BT running while the craft is armed.
    WiFi.mode(WIFI_OFF);
    esp_wifi_stop();

    Serial.println();
    Serial.println("[ShinobiFlight] boot");
    Serial.printf("chip=%s cores=%d psram=%u bytes\n", ESP.getChipModel(), ESP.getChipCores(),
                  static_cast<unsigned>(ESP.getPsramSize()));
    Serial.printf("fc-uart tx=%d rx=%d baud=%d\n", SHINOBI_FC_UART_TX_PIN, SHINOBI_FC_UART_RX_PIN,
                  SHINOBI_FC_BAUD);

    memset(&shared, 0, sizeof(shared));
    shared.rcChannels[0] = 1500;
    shared.rcChannels[1] = 1500;
    shared.rcChannels[2] = 1500;
    shared.rcChannels[3] = 1000;
    shared.pilot = {1500, 1500, 1500, 1000};
    shared.output.channels = shared.pilot;
    shared.pilotRollBase = 1500;
    shared.sentRoll = 1500;
    shared.fbRoll = 1500;

    // ESP32 Arduino has configMAX_PRIORITIES = 25, so the highest usable
    // priority is 24.
    xTaskCreatePinnedToCore(taskStickArbitrator, "Task_Stick_Arbitrator", 8192, nullptr, 24,
                            nullptr, 1);
    xTaskCreatePinnedToCore(taskMspBridge, "Task_MSP_Bridge", 8192, nullptr, 20, nullptr, 1);
    xTaskCreatePinnedToCore(taskDebug, "Task_Debug", 8192, nullptr, 1, nullptr, 0);
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
