#include "telemetry_log.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>

TelemetryLog telemetryLog;

namespace {
portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;
}

bool TelemetryLog::begin(size_t capacityBytes) {
    if (buffer_ != nullptr) return true;
    const size_t sampleSize = sizeof(TelemetrySample);
    size_t samples = capacityBytes / sampleSize;
    if (samples == 0) return false;

    buffer_ = static_cast<TelemetrySample *>(
        heap_caps_malloc(samples * sampleSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buffer_ == nullptr) {
        // Fallback for boards/configs without PSRAM.
        samples = (256u * 1024u) / sampleSize;
        buffer_ = static_cast<TelemetrySample *>(malloc(samples * sampleSize));
    }
    if (buffer_ == nullptr) {
        capacitySamples_ = 0;
        return false;
    }
    capacitySamples_ = samples;
    count_ = 0;
    return true;
}

void TelemetryLog::clear() {
    portENTER_CRITICAL(&logMux);
    count_ = 0;
    portEXIT_CRITICAL(&logMux);
}

bool TelemetryLog::add(uint32_t timestampMs, const int16_t gyro[3], const int16_t acc[3],
                       const uint16_t rc[4]) {
    if (buffer_ == nullptr) return false;
    portENTER_CRITICAL(&logMux);
    const size_t idx = count_;
    if (idx < capacitySamples_) {
        TelemetrySample &s = buffer_[idx];
        s.timestampMs = timestampMs;
        memcpy(s.gyro, gyro, sizeof(s.gyro));
        memcpy(s.acc, acc, sizeof(s.acc));
        memcpy(s.rc, rc, sizeof(s.rc));
        count_ = idx + 1;
    }
    portEXIT_CRITICAL(&logMux);
    return idx < capacitySamples_;
}

size_t TelemetryLog::sampleCount() const {
    portENTER_CRITICAL(&logMux);
    const size_t n = count_;
    portEXIT_CRITICAL(&logMux);
    return n;
}

size_t TelemetryLog::capacitySamples() const { return capacitySamples_; }

bool TelemetryLog::full() const {
    portENTER_CRITICAL(&logMux);
    const bool isFull = (capacitySamples_ > 0 && count_ >= capacitySamples_);
    portEXIT_CRITICAL(&logMux);
    return isFull;
}

size_t TelemetryLog::copySamples(size_t start, TelemetrySample *out, size_t maxCount) const {
    if (buffer_ == nullptr || out == nullptr || maxCount == 0) return 0;
    portENTER_CRITICAL(&logMux);
    const size_t count = count_;
    if (start >= count) {
        portEXIT_CRITICAL(&logMux);
        return 0;
    }
    size_t available = count - start;
    if (available > maxCount) available = maxCount;
    memcpy(out, &buffer_[start], available * sizeof(TelemetrySample));
    portEXIT_CRITICAL(&logMux);
    return available;
}
