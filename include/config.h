#pragma once

#include <stdint.h>

// Serial link to the Betaflight flight controller (PRD §4.2).
#define SHINOBI_FC_UART_TX_PIN 17
#define SHINOBI_FC_UART_RX_PIN 18
#define SHINOBI_FC_BAUD 230400

// MSP bridge timing (PRD §5.1: 250 Hz = 4 ms).
#define SHINOBI_BRIDGE_HZ 250
#define SHINOBI_BRIDGE_PERIOD_US (1000000 / SHINOBI_BRIDGE_HZ)

// RC channel layout (MSP_SET_RAW_RC / MSP_RC).
#define SHINOBI_RC_CHANNELS 16
#define SHINOBI_RC_MIN_US 1000
#define SHINOBI_RC_MAX_US 2000
#define SHINOBI_RC_MID_US 1500

// Pilot-priority deadband: 15% of 500 us full deflection.
#define SHINOBI_STICK_DEADBAND_US 75

// Safety limits for any AI-generated correction (PRD §6).
#define SHINOBI_AI_MAX_OFFSET_US 150
#define SHINOBI_AI_MAX_SLEW_US_PER_TICK 25

// MSP OVERRIDE switch: AUX5 = RC channel 9 (index 8; channels 0..3 are sticks).
// Current 2-state switch outputs ~987 us (off) / ~1500 us (on).
#define SHINOBI_OVERRIDE_AUX_CHANNEL_INDEX 8
#define SHINOBI_OVERRIDE_ON_THRESHOLD_US 1400

// Serial debug speed (CH343 USB-UART on the devkit).
#define SHINOBI_DEBUG_BAUD 115200

// Task watchdog timeout (ms). Real-time tasks reset it every cycle.
#define SHINOBI_TWDT_TIMEOUT_MS 30

// OSD custom message status string (MSP2_SET_TEXT, max 16 chars).
#define SHINOBI_OSD_CUSTOM_MSG_INDEX 0
#define SHINOBI_OSD_TEXT_MAX_LEN 16
#define SHINOBI_OSD_REFRESH_MS 5000

// Fase 2: telemetry log in PSRAM + Web UI (only while disarmed).
#define SHINOBI_LOG_BUFFER_BYTES (4u * 1024u * 1024u)
// ARM switch is on AUX1 (rc index 4) in the current radio setup.
#define SHINOBI_ARM_AUX_CHANNEL_INDEX 4
#define SHINOBI_ARM_ON_THRESHOLD_US 1700
// Also capture during bench override (props off) to validate the logger.
#define SHINOBI_LOG_WHILE_OVERRIDE 1
#define SHINOBI_AP_SSID "ShinobiFlight"
#define SHINOBI_AP_PASSWORD "shinobiflight"

// Fase 3: TinyML skeleton (sliding window of 25 samples = 100 ms at 250 Hz).
#define SHINOBI_ML_WINDOW_SAMPLES 25
#define SHINOBI_ML_QUEUE_SIZE 64
#define SHINOBI_ML_FEATURE_COUNT 17
// Safety: keep zero until a trained/validated model exists. When 0, inference
// runs in shadow mode only and shared.ai stays zero.
#define SHINOBI_AI_ACTUATION_ENABLED 0

// Raw SBUS tap soldered to ESP32 GPIO4 (UART2 RX), 100000 8E2 inverted.
// Validated on bench: inverted SBUS (FC serialrx_inverted=OFF, board inverter path).
#define SHINOBI_SBUS_RX_PIN 4
#define SHINOBI_SBUS_BAUD 100000
#define SHINOBI_SBUS_INVERTED 1
#define SHINOBI_SBUS_TIMEOUT_MS 150
