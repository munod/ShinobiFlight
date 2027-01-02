#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "ml_model.h"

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

// Host-testable sliding-window feature extractor + quantized INT8 MLP runtime.
class MlEngine {
public:
    static constexpr size_t WindowSize = SHINOBI_ML_WINDOW_SAMPLES;
    static constexpr size_t FeatureCount = SHINOBI_ML_FEATURE_COUNT;

    void reset();
    void push(const MlSample &sample);
    bool ready() const { return count_ >= WindowSize; }
    size_t count() const { return count_; }

    void setModel(const MlModel *model) { model_ = model ? model : &kDefaultMlModel; }
    const MlModel *model() const { return model_; }

    // Features (17, normalized ~[-4, 4]):
    //  0..2 mean gyro X/Y/Z /256, 3..5 std gyro /256,
    //  6..8 mean acc X/Y/Z /2048, 9..11 std acc /512,
    //  12 gyro RMS /256, 13..16 normalized sticks R,P,Y,T.
    void extractFeatures(float out[FeatureCount]) const;

    // Quantized INT8 MLP: Input -> ReLU Hidden -> Output.
    MlResult infer() const;

private:
    MlSample window_[WindowSize] = {};
    size_t head_ = 0;
    size_t count_ = 0;
    const MlModel *model_ = &kDefaultMlModel;
};
