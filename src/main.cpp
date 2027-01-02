#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "config.h"
#include "ml_engine.h"
#include "msp_driver.h"
#include "sbus_receiver.h"
#include "stick_arbitrator.h"
#include "telemetry_log.h"
#include "web_ui.h"

MspDriver msp;
volatile bool g_armed = false;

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
    bool armed;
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
    uint32_t inferenceLoops;
    uint32_t inferenceUs;
    uint32_t blackboxLoops;
    uint32_t mspRttAvgUs;
    uint32_t mspRttMaxUs;
    uint32_t tickAvgUs;
    uint32_t tickMaxUs;

    MlSample mlQueue[SHINOBI_ML_QUEUE_SIZE];
    uint32_t mlWriteSeq;

    bool sbusValid;
    bool sbusFailsafe;
    uint32_t sbusFrames;
    uint32_t sbusBytes;
    bool sbusInverted;
    uint16_t sbusSticks[4];
};

portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
SharedState shared = {};

void taskMspBridge(void *) {
    TickType_t lastWake = xTaskGetTickCount();
    uint32_t lastProbeMs = 0;
    uint32_t lastOsdMs = 0;
    char lastOsd[SHINOBI_OSD_TEXT_MAX_LEN + 1] = {0};

    esp_task_wdt_add(nullptr);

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

    int16_t lastAcc[3] = {0, 0, 0};
    int16_t lastGyro[3] = {0, 0, 0};
    bool haveImu = false;
    bool haveRc = false;

    uint32_t lastRawImuSentUs = 0;
    uint32_t lastRcSentUs = 0;
    uint32_t lastTickUs = 0;
    uint32_t rttSumUs = 0;
    uint32_t rttCount = 0;
    uint32_t rttMaxUs = 0;
    uint32_t tickSumUs = 0;
    uint32_t tickCount = 0;
    uint32_t tickMaxUs = 0;
    uint32_t winStartMs = millis();

    for (;;) {
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(4));  // 250 Hz

        const uint32_t nowUs = micros();
        if (lastTickUs != 0) {
            const uint32_t dt = nowUs - lastTickUs;
            tickSumUs += dt;
            tickCount++;
            if (dt > tickMaxUs) tickMaxUs = dt;
        }
        lastTickUs = nowUs;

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
                haveRc = true;
                if (lastRcSentUs != 0) {
                    const uint32_t rtt = nowUs - lastRcSentUs;
                    rttSumUs += rtt;
                    rttCount++;
                    if (rtt > rttMaxUs) rttMaxUs = rtt;
                    lastRcSentUs = 0;
                }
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
                memcpy(lastAcc, acc, sizeof(lastAcc));
                memcpy(lastGyro, gyro, sizeof(lastGyro));
                haveImu = true;
                rawImuFrames++;
                if (lastRawImuSentUs != 0) {
                    const uint32_t rtt = nowUs - lastRawImuSentUs;
                    rttSumUs += rtt;
                    rttCount++;
                    if (rtt > rttMaxUs) rttMaxUs = rtt;
                    lastRawImuSentUs = 0;
                }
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
        StickArbitrator::Input pilotSnap;
        bool overrideOn = false;
        bool armedOn = false;
        portENTER_CRITICAL(&stateMux);
        out = shared.output;
        pilotSnap = shared.pilot;
        overrideOn = shared.overrideSwitch;
        armedOn = shared.armed;
        shared.framesRx = framesRx;
        shared.rawImuFrames = rawImuFrames;
        shared.rcFrames = rcFrames;
        shared.droppedFrames = msp.droppedFrames();
        portEXIT_CRITICAL(&stateMux);

        lastRawImuSentUs = micros();
        msp.sendRequest(MSP_RAW_IMU);
        lastRcSentUs = micros();
        msp.sendRequest(MSP_RC);
        if (overrideOn) {
            // FC map is TAER1234: MSP_SET_RAW_RC payload uses raw transmitter
            // order T,A,E,R (whereas MSP_RC replies in internal R,P,Y,T order).
            const uint16_t channels[4] = {out.channels.throttle, out.channels.roll,
                                          out.channels.pitch, out.channels.yaw};
            msp.sendRawRc(channels, 4);
        }

        // Feed the inference queue and (when enabled) the telemetry logger.
        if (haveImu && haveRc) {
            const uint16_t sticks[4] = {pilotSnap.roll, pilotSnap.pitch, pilotSnap.yaw,
                                        pilotSnap.throttle};
            MlSample sample = {};
            memcpy(sample.gyro, lastGyro, sizeof(sample.gyro));
            memcpy(sample.acc, lastAcc, sizeof(sample.acc));
            memcpy(sample.rc, sticks, sizeof(sample.rc));
            portENTER_CRITICAL(&stateMux);
            const uint32_t idx = shared.mlWriteSeq % SHINOBI_ML_QUEUE_SIZE;
            shared.mlQueue[idx] = sample;
            shared.mlWriteSeq++;
            portEXIT_CRITICAL(&stateMux);

            if (armedOn || (SHINOBI_LOG_WHILE_OVERRIDE && overrideOn)) {
                telemetryLog.add(millis(), lastGyro, lastAcc, sticks);
            }
        }

        // Update OSD custom message 0 with link/override status.
        if (gotVariant && gotApiVersion) {
            const char *desired = overrideOn ? "SHINOBI OVR" : "SHINOBI OK";
            const uint32_t nowMs = millis();
            if (strcmp(lastOsd, desired) != 0 || (nowMs - lastOsdMs) >= SHINOBI_OSD_REFRESH_MS) {
                if (msp.sendSetText(static_cast<uint8_t>(MSP2TEXT_CUSTOM_MSG_0 +
                                                         SHINOBI_OSD_CUSTOM_MSG_INDEX),
                                    desired)) {
                    strncpy(lastOsd, desired, sizeof(lastOsd) - 1);
                    lastOsd[sizeof(lastOsd) - 1] = 0;
                    lastOsdMs = nowMs;
                }
            }
        }

        if (millis() - winStartMs >= 1000) {
            winStartMs = millis();
            const uint32_t rttAvg = rttCount > 0 ? rttSumUs / rttCount : 0;
            const uint32_t tickAvg = tickCount > 0 ? tickSumUs / tickCount : 0;
            portENTER_CRITICAL(&stateMux);
            shared.mspRttAvgUs = rttAvg;
            shared.mspRttMaxUs = rttMaxUs;
            shared.tickAvgUs = tickAvg;
            shared.tickMaxUs = tickMaxUs;
            portEXIT_CRITICAL(&stateMux);
            rttSumUs = 0;
            rttCount = 0;
            rttMaxUs = 0;
            tickSumUs = 0;
            tickCount = 0;
            tickMaxUs = 0;
        }

        esp_task_wdt_reset();
    }
}

void taskStickArbitrator(void *) {
    StickArbitrator arbitrator;
    SbusReceiver sbus;
    sbus.begin();
    StickArbitrator::Input pilot = {1500, 1500, 1500, 1000};
    bool overrideSwitch = false;
    bool armed = false;
    uint16_t lastSeq = 0;
    uint16_t lastFcRoll = 1500;

    esp_task_wdt_add(nullptr);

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
            armed = rcCopy[SHINOBI_ARM_AUX_CHANNEL_INDEX] >= SHINOBI_ARM_ON_THRESHOLD_US;
        }

        // While overriding, MSP_RC echoes our own injected channels for masked
        // sticks. Read the raw SBUS tap instead so pilot priority and base
        // values stay real.
        sbus.poll();
        const bool sbusNew = sbus.takeFrame();
        const bool sbusOk = sbus.valid();
        // Safety: never apply AI corrections without a valid raw SBUS input.
        if (!sbusOk) {
            ai = StickArbitrator::Correction{};
        }
        if (overrideSwitch && sbusOk) {
            // FC map is TAER1234: SBUS raw order is T,A,E,R (throttle, roll,
            // pitch, yaw); internal StickArbitrator order is R,P,Y,T.
            pilot.roll = sbus.channelUs(1);
            pilot.pitch = sbus.channelUs(2);
            pilot.yaw = sbus.channelUs(3);
            pilot.throttle = sbus.channelUs(0);
        }

        const auto out = arbitrator.update(pilot, ai, overrideSwitch);

        portENTER_CRITICAL(&stateMux);
        shared.pilot = pilot;
        shared.output = out;
        shared.overrideSwitch = overrideSwitch;
        shared.armed = armed;
        shared.sbusValid = sbusOk;
        shared.sbusFailsafe = sbus.failsafe();
        shared.sbusFrames = sbus.frameCount();
        shared.sbusBytes = sbus.byteCount();
        shared.sbusInverted = sbus.inverted();
        shared.sbusSticks[0] = sbus.channelUs(1);  // roll
        shared.sbusSticks[1] = sbus.channelUs(2);  // pitch
        shared.sbusSticks[2] = sbus.channelUs(3);  // yaw
        shared.sbusSticks[3] = sbus.channelUs(0);  // throttle
        (void)sbusNew;
        shared.pilotRollBase = pilot.roll;
        shared.sentRoll = out.channels.roll;
        shared.fbRoll = lastFcRoll;
        portEXIT_CRITICAL(&stateMux);
        g_armed = armed;

        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

// Core 0 TinyML skeleton: drains the 250 Hz sample queue into a 100 ms
// sliding window, extracts features and runs the placeholder inference.
// It does not subscribe to the TWDT because it may sleep > timeout.
void taskTinyMlInference(void *) {
    MlEngine engine;
    uint32_t readSeq = 0;
    for (;;) {
        portENTER_CRITICAL(&stateMux);
        const uint32_t writeSeq = shared.mlWriteSeq;
        if (writeSeq - readSeq > SHINOBI_ML_QUEUE_SIZE) {
            readSeq = writeSeq - SHINOBI_ML_QUEUE_SIZE;
        }
        while (readSeq < writeSeq) {
            const MlSample &sample = shared.mlQueue[readSeq % SHINOBI_ML_QUEUE_SIZE];
            engine.push(sample);
            readSeq++;
        }
        portEXIT_CRITICAL(&stateMux);

        uint32_t inferenceUs = 0;
        MlResult result = {};
        if (engine.ready()) {
            const uint32_t t0 = micros();
            result = engine.infer();
            inferenceUs = micros() - t0;
        }

        portENTER_CRITICAL(&stateMux);
#if SHINOBI_AI_ACTUATION_ENABLED
        shared.ai.roll = result.correction[0];
        shared.ai.pitch = result.correction[1];
        shared.ai.yaw = result.correction[2];
        shared.ai.throttle = result.correction[3];
#else
        // Shadow mode: compute inference/timing but do not actuate.
        shared.ai = StickArbitrator::Correction{};
#endif
        shared.inferenceUs = inferenceUs;
        shared.inferenceLoops++;
        portEXIT_CRITICAL(&stateMux);

        vTaskDelay(pdMS_TO_TICKS(4));
    }
}

void taskBlackboxLogger(void *) {
    for (;;) {
        portENTER_CRITICAL(&stateMux);
        shared.blackboxLoops++;
        portEXIT_CRITICAL(&stateMux);
        vTaskDelay(pdMS_TO_TICKS(1000));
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
            "aux=%u,%u,%u,%u,%u ovr=%d arm=%d roll=%u/%u/%u log=%lu c0=%lu/%lu ml=%luus "
            "sbus=%d/%lu inv=%d bytes=%lu sb=%u,%u,%u,%u rtt=%lu/%lu tick=%lu/%lu\n",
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
            snap.armed ? 1 : 0, static_cast<unsigned>(snap.pilotRollBase),
            static_cast<unsigned>(snap.sentRoll), static_cast<unsigned>(snap.fbRoll),
            static_cast<unsigned long>(telemetryLog.sampleCount()),
            static_cast<unsigned long>(snap.inferenceLoops),
            static_cast<unsigned long>(snap.blackboxLoops),
            static_cast<unsigned long>(snap.inferenceUs),
            snap.sbusValid ? 1 : 0, static_cast<unsigned long>(snap.sbusFrames),
            snap.sbusInverted ? 1 : 0, static_cast<unsigned long>(snap.sbusBytes),
            static_cast<unsigned>(snap.sbusSticks[0]),
            static_cast<unsigned>(snap.sbusSticks[1]),
            static_cast<unsigned>(snap.sbusSticks[2]),
            static_cast<unsigned>(snap.sbusSticks[3]),
            static_cast<unsigned long>(snap.mspRttAvgUs),
            static_cast<unsigned long>(snap.mspRttMaxUs),
            static_cast<unsigned long>(snap.tickAvgUs),
            static_cast<unsigned long>(snap.tickMaxUs));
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

    if (telemetryLog.begin()) {
        Serial.printf("[log] buffer=%lu samples (%lu bytes)\n",
                      static_cast<unsigned long>(telemetryLog.capacitySamples()),
                      static_cast<unsigned long>(telemetryLog.capacitySamples() *
                                                 sizeof(TelemetrySample)));
    } else {
        Serial.println("[log] PSRAM allocation failed");
    }

    // Tighten the task watchdog to the PRD's 30 ms budget. The two real-time
    // tasks subscribe and reset it every cycle; the debug/core-0 placeholder
    // tasks are not subscribed.
    esp_task_wdt_config_t twdtConfig = {};
    twdtConfig.timeout_ms = SHINOBI_TWDT_TIMEOUT_MS;
    twdtConfig.idle_core_mask = 0;
    twdtConfig.trigger_panic = true;
    esp_err_t twdtErr = esp_task_wdt_reconfigure(&twdtConfig);
    if (twdtErr == ESP_ERR_INVALID_STATE) {
        esp_task_wdt_init(&twdtConfig);
    }

    // ESP32 Arduino has configMAX_PRIORITIES = 25, so the highest usable
    // priority is 24.
    xTaskCreatePinnedToCore(taskStickArbitrator, "Task_Stick_Arbitrator", 8192, nullptr, 24,
                            nullptr, 1);
    xTaskCreatePinnedToCore(taskMspBridge, "Task_MSP_Bridge", 8192, nullptr, 20, nullptr, 1);
    xTaskCreatePinnedToCore(taskDebug, "Task_Debug", 8192, nullptr, 1, nullptr, 0);
    xTaskCreatePinnedToCore(taskTinyMlInference, "Task_TinyML_Inference", 8192, nullptr, 2,
                            nullptr, 0);
    xTaskCreatePinnedToCore(taskBlackboxLogger, "Task_Blackbox_Logger", 8192, nullptr, 1, nullptr,
                            0);
    xTaskCreatePinnedToCore(taskWebUi, "Task_WebUi", 16384, nullptr, 1, nullptr, 0);
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
