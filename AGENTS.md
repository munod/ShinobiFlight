# AGENTS.md

## Current state
- Specification in `docs/ShinobiFlight-PRD-v2.md` (Portuguese; source of truth, write docs/comments in Portuguese). Fase 1 implemented and validated on real hardware: PlatformIO project, MSPv1/MSPv2 codec + driver, `StickArbitrator`, host tests, FreeRTOS tasks (`Task_MSP_Bridge` 250 Hz prio 20 + `Task_Stick_Arbitrator` 1 kHz prio 24 pinned Core 1; `Task_Debug` prio 1, `Task_WebUi` prio 1, `Task_TinyML_Inference` prio 2 and placeholder `Task_Blackbox_Logger` prio 1 Core 0). Bench injection via MSP OVERRIDE validated (+20 µs roll echoed back by FC), then reverted to echo. MSP2_SET_TEXT OSD custom message 0 ("SHINOBI OK"/"SHINOBI OVR") and 30 ms TWDT implemented. Fase 2 validated end-to-end: 4 MB PSRAM telemetry log (250 Hz, 24 B/sample, CSV download tested: 173,088 rows / ~12 min) + Web UI softAP only while disarmed. Fase 3 skeleton: 100 ms sliding window, 14 features and zero-output stub inference on Core 0 (~15 µs placeholder; no TFLite/ESP-DL runtime or trained model yet).
- Docs map: `README.md` (overview/quickstart), `docs/hardware.md`, `docs/architecture.md`, `docs/development.md`, `docs/troubleshooting.md`, `CHANGELOG.md`, PRD.
- Hardware on bench (two USB devices):
  - FC: Betaflight **2026.12.2** / MSP API **1.49** on `OMNIBUSF4SD` (STM32F405, MPU6000, MAX7456 OSD, no SD). Receiver SBUS on UART1 bound (~111 Hz); battery 3S present (~11.9 V). Stable path `/dev/shinobi-fc` (udev rule `/etc/udev/rules.d/99-shinobiflight.rules`; ttyACM number changes on FC reboot).
  - ESP32-S3 N16R8 (rev v0.2, 8 MB PSRAM, 16 MB flash, CH343): `/dev/shinobi-esp32`. Flashing works over that port.
- FC UART6 is wired to ESP32 GPIO17 (ESP TX → FC RX C07) / GPIO18 (ESP RX ← FC TX C06), configured as `msp_2_uart = UART6`, `msp_2_baud = 230400`. Link verified: `fc=BTFL api=1.49`, ~500 frames/s (250 `MSP_RAW_IMU` + 250 `MSP_RC`), `drop=0`.

## Commands
- PlatformIO is installed at `~/.local/bin/pio` (not on PATH).
- Build: `~/.local/bin/pio run -e esp32-s3-devkitc-1`
- Host tests (no hardware): `~/.local/bin/pio test -e native` (8 tests: arbitration invariants + MSPv1/MSPv2 codec + ML window/features).
- Flash: `~/.local/bin/pio run -e esp32-s3-devkitc-1 -t upload --upload-port /dev/shinobi-esp32`
- Serial debug: 115200 baud on `/dev/shinobi-esp32`; heartbeat every second: `[hb] bridge=250Hz ... fc=BTFL api=1.49 aux=... ovr=0/1 arm=0/1 roll=base/sent/fb log=<samples> c0=inference/blackbox ml=<us>`. Keep `ARDUINO_USB_CDC_ON_BOOT` off so `Serial` stays on the CH343 UART.
- FC CLI access: serial 115200 on `/dev/shinobi-fc` (backup `diff` before changes; never send `save` unless intended). Python with pyserial: `~/.local/share/uv/tools/platformio/bin/python`.

## Project facts / gotchas
- `platformio.ini`: env `esp32-s3-devkitc-1` for ESP32-S3 N16R8 (`qio_opi` PSRAM, 16 MB flash); env `native` runs Unity tests. `native` only compiles `src/stick_arbitrator.cpp` — keep host-testable logic free of Arduino headers, or extend `build_src_filter`.
- Betaflight 2026.12 CLI uses per-function serial settings, not legacy `serial <id> ...`: `set msp_1_uart = VCP`, `set msp_2_uart = UART6`, `set msp_2_baud = 230400`, `set rx_uart = UART1`. `serial` command prints current assignments.
- Betaflight default `serial_update_rate_hz = 100` limits MSP responses to ~100 Hz; it is set to `500` here to sustain 250 Hz telemetry. Keep this in mind if FC settings are reset.
- MSP OVERRIDE mode ID is **50** in 2026.12 (PRD's old example `46` was wrong). `msp_override_channels_mask = 15` is set; mode mapped on **AUX5 (CH9)** via `aux 6 50 4 1300 1600 0 0` (RC channel index 8). The 2-state switch on CH9 outputs ~987 µs (off) / ~1500 µs (on), so range/threshold are tuned to those levels. `msp_override_failsafe = OFF` (enable only for props-off bench tests without a receiver).
- Firmware parses all 16 `MSP_RC` channels (MSP_RC replies in internal R,P,Y,T order); override switch is AUX5 ≥1400 µs (`SHINOBI_OVERRIDE_AUX_CHANNEL_INDEX`), heartbeat prints `aux=ch5,ch6,ch7,ch8,ch9 ovr=0/1 roll=base/sent/fb`. It currently only forwards pilot channels via `MSP_SET_RAW_RC` when override is on; AI corrections are not applied yet.
- **RC map gotcha:** FC `map = TAER1234`, so `MSP_SET_RAW_RC` payload must be in raw order **T,A,E,R** (not internal R,P,Y,T). Sending R,P,Y,T scrambles channels. While MSP OVERRIDE is active, `MSP_RC` returns overridden values for masked channels, so firmware holds the last raw pilot values; a real pilot-priority design needs a raw receiver tap (SBUS to a spare ESP32 UART — blocked on soldering for now) or another raw RC source.
- `MspDriver` queues frames FIFO (size 16, ~4 KB); both RAW_IMU and RC requests are sent every 4 ms and parsed without drops (~500 frames/s). Keep the driver global/static: copying it as a local task variable overflows a 4 KB stack.
- ESP32 Arduino `configMAX_PRIORITIES = 25`, so max valid task priority is **24** (higher asserts at task creation). Task stacks are 8192 bytes.
- TWDT: Arduino starts with 5 s/idle-core0; setup reconfigures to 30 ms (`SHINOBI_TWDT_TIMEOUT_MS`, `trigger_panic=true`, `idle_core_mask=0`). Only `Task_MSP_Bridge` and `Task_Stick_Arbitrator` subscribe and call `esp_task_wdt_reset()` each loop; debug/placeholder tasks must NOT subscribe (they sleep > timeout). Note: after an ESP32 reset, FC override frames stop and Betaflight's RX MSP freshness guard (300 ms) controls fallback timing.
- OSD: bridge sends `MSP2_SET_TEXT` custom message 0 (`MSP2TEXT_CUSTOM_MSG_0`, type byte + length byte + chars) every 5 s or on state change. Displaying it requires enabling the Custom Message 0 OSD element in the Betaflight/Configurator OSD layout; `osd_custom_text_uart` is a separate raw-text UART feature and is not used.
- Fase 2 logger: `telemetryLog` allocates 4 MB in PSRAM (~174k samples / ~11.6 min at 250 Hz) of packed 24-byte `TelemetrySample` (`timestampMs, gyro[3], acc[3], rc[4]` sticks). Bridge captures at 250 Hz when `armed` (AUX1/rc index 4 >= 1700 µs) or, for props-off bench validation, while override is active (`SHINOBI_LOG_WHILE_OVERRIDE`). `Task_WebUi` starts softAP `ShinobiFlight` / `shinobiflight` (192.168.4.1) only when disarmed and calls `WiFi.mode(WIFI_OFF)` + `esp_wifi_stop()` when armed; endpoints `/`, `/api/status`, `/download.csv` (CSV), `/api/clear` (POST). FC SD card still reports `Startup failed`, so SD blackbox is unused.
- Fase 3 ML pipeline: bridge pushes every 250 Hz sample into a 64-slot `mlQueue` (`MlSample`: gyro[3], acc[3], rc[4]); `Task_TinyML_Inference` drains it into `MlEngine` (25-sample/100 ms window, 14 features: gyro/acc mean & std, gyro RMS, normalized roll) at ~250 Hz, runs `MlEngine::infer()` (currently zero-output placeholder, ~15 µs) and writes `shared.ai` (kept zero). `ml_engine.cpp` is host-testable and included in native tests. Real TFLite Micro/ESP-DL runtime and model files are not integrated yet.
- PRD names: `Task_MSP_Bridge`, `Task_Stick_Arbitrator`, `Task_TinyML_Inference`, `Task_Blackbox_Logger`, `Task_Event_Detector`; FC UART TX GPIO17 / RX GPIO18 @ 230400, 250 Hz bridge.
- Product: edge-AI copilot for 5" FPV freestyle; Betaflight PID loop untouched; ESP32 reads `MSP_RAW_IMU`/`MSP_RC` and injects `MSP_SET_RAW_RC`.

## Non-negotiable constraints (PRD §2, §5, §6)
- Pilot always wins: roll/pitch/yaw deflection beyond deadband (75 µs) or override switch off must suppress AI immediately (<5 ms); pilot inputs are never delayed/reshaped.
- Turn Wi-Fi/BT off (`esp_wifi_stop()`) whenever armed; logging/AP/camera RF only while disarmed or explicit opt-in.
- AI outputs must be clamped (1000–2000 µs) and slew-rate limited; hardware watchdog (TWDT) must return control to receiver in <30 ms.
- Do not cancel intentional tricks (e.g. rewind/bounce-back) and do not duplicate Betaflight-native features (Collision Detection, auto-disarm, Turtle/Crash Flip, GPS Rescue, Position/Altitude Hold).
- `msp_override_channels_mask` must never include the AUX switch channel itself.
