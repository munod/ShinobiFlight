#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"

// Compact telemetry sample recorded at 250 Hz (24 bytes packed).
struct TelemetrySample {
    uint32_t timestampMs;
    int16_t gyro[3];
    int16_t acc[3];
    uint16_t rc[4];
} __attribute__((packed));

// PSRAM-backed linear telemetry log with a small mutex-free critical section
// around metadata/copy operations.
class TelemetryLog {
public:
    bool begin(size_t capacityBytes = SHINOBI_LOG_BUFFER_BYTES);
    void clear();
    bool add(uint32_t timestampMs, const int16_t gyro[3], const int16_t acc[3],
             const uint16_t rc[4]);
    size_t sampleCount() const;
    size_t capacitySamples() const;
    bool full() const;
    bool ready() const { return buffer_ != nullptr; }
    size_t copySamples(size_t start, TelemetrySample *out, size_t maxCount) const;

private:
    TelemetrySample *buffer_ = nullptr;
    size_t capacitySamples_ = 0;
    volatile size_t count_ = 0;
};

extern TelemetryLog telemetryLog;
