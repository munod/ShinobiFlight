#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"

// Raw sample fed into the inference pipeline (gyro/acc in MSP units, RC in us).
struct MlSample {
    int16_t gyro[3];
    int16_t acc[3];
    uint16_t rc[4];
};

struct MlResult {
    // Corrections in microseconds for roll, pitch, yaw, throttle.
    int16_t correction[4];
    float confidence;
};

// Host-testable sliding-window feature extractor + placeholder inference.
// Real TFLite Micro / ESP-DL model execution will be wired here in Fase 3.
class MlEngine {
public:
    static constexpr size_t WindowSize = SHINOBI_ML_WINDOW_SAMPLES;
    static constexpr size_t FeatureCount = SHINOBI_ML_FEATURE_COUNT;

    void reset();
    void push(const MlSample &sample);
    bool ready() const { return count_ >= WindowSize; }
    size_t count() const { return count_; }

    // Features: mean/std gyro xyz, mean/std acc xyz, gyro RMS, 4 normalized sticks.
    void extractFeatures(float out[FeatureCount]) const;

    // Placeholder model: returns zero correction (safe echo mode) until a
    // trained/quantized model is integrated.
    MlResult infer() const;

private:
    MlSample window_[WindowSize] = {};
    size_t head_ = 0;
    size_t count_ = 0;
};
