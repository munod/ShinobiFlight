#include "ml_engine.h"

#include <math.h>
#include <string.h>

namespace {
float clampStick(uint16_t us) {
    float normalized = (static_cast<float>(us) - 1500.0f) / 500.0f;
    if (normalized > 1.0f) normalized = 1.0f;
    if (normalized < -1.0f) normalized = -1.0f;
    return normalized;
}
}  // namespace

void MlEngine::reset() {
    head_ = 0;
    count_ = 0;
    memset(window_, 0, sizeof(window_));
}

void MlEngine::push(const MlSample &sample) {
    window_[head_] = sample;
    head_ = (head_ + 1) % WindowSize;
    if (count_ < WindowSize) count_++;
}

void MlEngine::extractFeatures(float out[FeatureCount]) const {
    if (out == nullptr) return;
    const size_t n = count_;
    if (n == 0) {
        memset(out, 0, sizeof(float) * FeatureCount);
        return;
    }

    float meanGyro[3] = {0, 0, 0};
    float meanAcc[3] = {0, 0, 0};
    for (size_t i = 0; i < n; i++) {
        for (int a = 0; a < 3; a++) {
            meanGyro[a] += static_cast<float>(window_[i].gyro[a]);
            meanAcc[a] += static_cast<float>(window_[i].acc[a]);
        }
    }
    for (int a = 0; a < 3; a++) {
        meanGyro[a] /= static_cast<float>(n);
        meanAcc[a] /= static_cast<float>(n);
    }

    float varGyro[3] = {0, 0, 0};
    float varAcc[3] = {0, 0, 0};
    float gyroEnergy = 0.0f;
    for (size_t i = 0; i < n; i++) {
        for (int a = 0; a < 3; a++) {
            const float dg = static_cast<float>(window_[i].gyro[a]) - meanGyro[a];
            const float da = static_cast<float>(window_[i].acc[a]) - meanAcc[a];
            varGyro[a] += dg * dg;
            varAcc[a] += da * da;
            gyroEnergy += static_cast<float>(window_[i].gyro[a]) *
                          static_cast<float>(window_[i].gyro[a]);
        }
    }
    for (int a = 0; a < 3; a++) {
        varGyro[a] = sqrtf(varGyro[a] / static_cast<float>(n));
        varAcc[a] = sqrtf(varAcc[a] / static_cast<float>(n));
    }

    out[0] = meanGyro[0];
    out[1] = meanGyro[1];
    out[2] = meanGyro[2];
    out[3] = varGyro[0];
    out[4] = varGyro[1];
    out[5] = varGyro[2];
    out[6] = meanAcc[0];
    out[7] = meanAcc[1];
    out[8] = meanAcc[2];
    out[9] = varAcc[0];
    out[10] = varAcc[1];
    out[11] = varAcc[2];
    out[12] = sqrtf(gyroEnergy / static_cast<float>(n));

    const MlSample &latest = window_[(head_ + WindowSize - 1) % WindowSize];
    out[13] = clampStick(latest.rc[0]);  // roll (placeholder; extend as needed)
}

MlResult MlEngine::infer() const {
    float features[FeatureCount];
    extractFeatures(features);
    MlResult result = {};
    // Placeholder zero model; keep features referenced for future runtime.
    (void)features;
    return result;
}
