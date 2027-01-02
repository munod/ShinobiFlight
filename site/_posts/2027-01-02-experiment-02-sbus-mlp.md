---
title: "Experiment 02 — Raw SBUS on GPIO4, latency and the first INT8 MLP"
date: 2027-01-02 11:00:00 -0300
lang: en
ref: experiment-02-sbus-mlp
permalink: /en/experiment-02-sbus-mlp/
tags: [sbus, freertos, tinyml, latency, experiment]
summary: "We soldered a wire to SBUS, found out MSP_RC lies during override, measured bench latency and put an INT8 MLP in shadow mode."
---

Experiment 01 ended with an uncomfortable question: while MSP OVERRIDE is
active, `MSP_RC` returns the channels the ESP32 itself injected, not the
pilot's raw sticks. How do we keep absolute pilot priority without seeing the
sticks? The answer came with one wire soldered to GPIO4.

## The SBUS tap

We soldered ESP32 GPIO4 to the receiver/FC SBUS signal. SBUS is **100000 baud,
8E2, inverted** serial, 25-byte frames (header `0x0F`, 22 data bytes for 16
11-bit channels, flags, footer `0x00`).

The first test returned... zero frames. Diagnosis: the FC was USB-powered only,
battery disconnected — `RX rate: 0`, `RXLOSS`, receiver unpowered. With the
battery connected (props off!), frames showed up immediately:

```text
sbus=1/6059 inv=1 bytes=151848 sb=1501,1497,1500,1000
```

- ~**112 frames/s** (the receiver runs at ~111–112 Hz).
- Tap polarity: **inverted** (`inv=1`), with polarity auto-probe until a frame
  arrives.
- The FC uses `map TAER1234`; raw SBUS arrives as **T,A,E,R** and the firmware
  maps it to internal **R,P,Y,T**. Values matched the FC `MSP_RC`:
  `roll=1501` ↔ `sb roll=1501`.

## Live validation during override

With CH9 (AUX5) enabling MSP OVERRIDE and sticks moving, the heartbeat showed
the pilot coming from real SBUS instead of the `MSP_RC` echo:

```text
ovr=1 arm=0 roll=1004/1004/1003 ... sb=1004,1488,1909,1968
ovr=1 arm=0 roll=1302/1302/1258 ... sb=1302,1996,1500,1003
```

A safety gate also landed: if SBUS becomes invalid (receiver off, timeout or
failsafe), the AI correction is zeroed before arbitration. Nothing actuates
without trustworthy raw sticks.

**Honest limitation:** SBUS delivers one frame every ~9 ms. That is fine for
today, but the PRD's <5 ms target will only be seriously pursued once we have a
faster CRSF/ELRS link.

## Bench latency (actually measured!)

The bridge now has timing instrumentation (1 s window in the heartbeat):

| Metric | Average | Max |
|---|---|---|
| MSP RTT (request → reply) | ~2.7 ms | ~3.7 ms |
| `Task_MSP_Bridge` tick (4 ms target) | 4.0 ms | ~4.6 ms |

This is not yet end-to-end stick → FC output latency, but it shows the 250 Hz
loop is healthy and the 230400 baud UART copes — with little headroom while
override is active.

## The first INT8 MLP (in shadow mode)

The ML skeleton used a zero-output stub. Now there is a **native INT8 runtime**
(no TensorFlow yet):

- 25-sample sliding window = **100 ms** at 250 Hz;
- **17 normalized features**: gyro XYZ mean/std, acc XYZ mean/std, gyro RMS and
  the 4 sticks;
- quantized MLP **17 → 16 (ReLU) → 4** (`MlModel`), with quantization scales and
  output clamping;
- default **neutral** model (zero weights) until we train on flight data;
- `SHINOBI_AI_ACTUATION_ENABLED = 0`: inference runs and is timed, but
  `shared.ai` stays zero (**shadow mode**);
- bench inference time: **~46–64 µs/cycle** (<3 ms target).

Also, the FC's 16 GB SD card was finally detected (`SD-CARD: Ready`), and the
host test suite reached **10 tests** (arbitration, MSP v1/v2, SBUS decoding,
features and quantized MLP).

## Next steps

1. Collect real flight logs (the PSRAM logger already records 250 Hz).
2. Train/quantize a model on those 17 features and replace the neutral model.
3. Validate automatic suppression when moving sticks with real AI correction
   and measure end-to-end latency before any assisted flight.
