---
title: "Experiment 01 — A 250 Hz MSP bridge between ESP32-S3 and Betaflight"
date: 2027-01-02 10:00:00 -0300
lang: en
ref: experiment-01-msp-bridge
permalink: /en/experiment-01-msp-bridge-250hz/
tags: [msp, betaflight, esp32, freertos, experiment]
summary: "How we wired an ESP32-S3 N16R8 to an OMNIBUSF4SD running Betaflight 2026.12, reached 500 MSP replies/s and found three gotchas the docs never mention."
---

The first ShinobiFlight experiment had a simple goal: get an ESP32-S3 N16R8
talking to an `OMNIBUSF4SD` (STM32F405) flight controller over MSP at **250 Hz**
without touching Betaflight's PID loop. What sounded like "just open a UART"
turned into a small protocol treatise.

## Bench setup

- FC: `OMNIBUSF4SD`, Betaflight **2026.12.2** (MSP API **1.49**), MPU6000 gyro.
- Companion: ESP32-S3 N16R8 (8 MB octal PSRAM, 16 MB flash), UART1 on GPIO17/18.
- Wiring: GPIO17 (TX) → UART6 RX (`C07`); GPIO18 (RX) → UART6 TX (`C06`), at **230400 baud**.
- SBUS receiver on FC UART1 (bound, ~111 Hz) and a 3S bench battery.

## Betaflight 2026.12 configuration

Modern Betaflight replaced the old `serial <id> ...` CLI with per-function
ports:

```text
set msp_1_uart = VCP
set msp_2_uart = UART6
set msp_2_baud = 230400
set serial_update_rate_hz = 500
set msp_override_channels_mask = 15
aux 6 50 4 1300 1600 0 0
save
```

Three details were gold here:

1. **The default SERIAL task runs at 100 Hz.** `serial_update_rate_hz` caps how
   often MSP is serviced; at the default 100 the heartbeat capped at ~97
   replies/s. At 500 the link delivered **~250 `MSP_RAW_IMU` replies + ~250
   `MSP_RC` replies per second**, with `drop=0`.
2. **MSP OVERRIDE is mode ID 50**, not 46. The bench switch on AUX5/CH9 has two
   measured positions: ~987 µs (off) and ~1500 µs (on); the mode range became
   `1300–1600` and the firmware threshold 1400 µs.
3. **The FC uses `map TAER1234`.** `MSP_RC` replies in internal R,P,Y,T order,
   but `MSP_SET_RAW_RC` expects the raw receiver order: **T,A,E,R**. Sending
   R,P,Y,T silently scrambles channels while the roll echo still looks
   "almost right".

## A test that proved the control path

With props off, we injected +20 µs on roll only while override was active and
compared three heartbeat values: pilot base, sent value, and what the FC echoed
back through `MSP_RC`:

```text
roll=1500/1520/1520
```

The FC was indeed applying `MSP_SET_RAW_RC`. We then reverted to pure echo
(`1500/1500/1500`).

## The gotcha that will become another article

While MSP OVERRIDE is active, `MSP_RC` returns the overridden channels rather
than the raw receiver sticks. So today the firmware holds the last pilot values
during override — fine for bench work, but **not** enough for absolute pilot
priority in flight. The planned fix is tapping the receiver's SBUS signal into
a spare ESP32 UART (one extra wire) once soldering is possible.

## Real-time platform

The firmware is split into FreeRTOS tasks:

- Core 1: `Task_MSP_Bridge` (250 Hz, priority 20) and `Task_Stick_Arbitrator` (1 kHz, priority 24).
- Core 0: debug, Web UI, and the TinyML inference skeleton.

Two lessons learned the hard way:

- ESP32 Arduino's highest usable task priority is **24** (`configMAX_PRIORITIES = 25`); 25+ aborts at task creation.
- `MspDriver` holds a 16-frame queue (~4 KB) and must stay global; as a local task variable it overflows a 4 KB stack on boot.
- The TWDT was reconfigured to **30 ms**, `trigger_panic=true`; only bridge and arbitrator reset it. Debug/Web UI tasks are not subscribed.

## Result

```text
[hb] bridge=250Hz ai=0 rx=~500/s imu=... rc=... drop=0 total=...
     fc=BTFL api=1.49 aux=... ovr=0/1 arm=0/1 roll=1500/1500/1500 ...
```

Next log entry: the PSRAM telemetry logger and the Web UI that shuts Wi‑Fi off
when armed — plus validation of a 173k-sample CSV at 250 Hz.
