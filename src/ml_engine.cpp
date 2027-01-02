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

int8_t clampInt8(int32_t value) {
    if (value > 127) return 127;
    if (value < -128) return -128;
    return static_cast<int8_t>(value);
}

int8_t quantize(float value, float scale, int32_t zeroPoint) {
    if (scale <= 0.0f) return static_cast<int8_t>(zeroPoint);
    const float q = value / scale + static_cast<float>(zeroPoint);
    return clampInt8(static_cast<int32_t>(lroundf(q)));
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

    float stdGyro[3] = {0, 0, 0};
    float stdAcc[3] = {0, 0, 0};
    float gyroEnergy = 0.0f;
    for (size_t i = 0; i < n; i++) {
        for (int a = 0; a < 3; a++) {
            const float dg = static_cast<float>(window_[i].gyro[a]) - meanGyro[a];
            const float da = static_cast<float>(window_[i].acc[a]) - meanAcc[a];
            stdGyro[a] += dg * dg;
            stdAcc[a] += da * da;
            gyroEnergy += static_cast<float>(window_[i].gyro[a]) *
                          static_cast<float>(window_[i].gyro[a]);
        }
    }
    for (int a = 0; a < 3; a++) {
        stdGyro[a] = sqrtf(stdGyro[a] / static_cast<float>(n));
        stdAcc[a] = sqrtf(stdAcc[a] / static_cast<float>(n));
    }

    out[0] = meanGyro[0] / 256.0f;
    out[1] = meanGyro[1] / 256.0f;
    out[2] = meanGyro[2] / 256.0f;
    out[3] = stdGyro[0] / 256.0f;
    out[4] = stdGyro[1] / 256.0f;
    out[5] = stdGyro[2] / 256.0f;
    out[6] = meanAcc[0] / 2048.0f;
    out[7] = meanAcc[1] / 2048.0f;
    out[8] = meanAcc[2] / 2048.0f;
    out[9] = stdAcc[0] / 512.0f;
    out[10] = stdAcc[1] / 512.0f;
    out[11] = stdAcc[2] / 512.0f;
    out[12] = sqrtf(gyroEnergy / static_cast<float>(n)) / 256.0f;

    const MlSample &latest = window_[(head_ + WindowSize - 1) % WindowSize];
    out[13] = clampStick(latest.rc[0]);
    out[14] = clampStick(latest.rc[1]);
    out[15] = clampStick(latest.rc[2]);
    out[16] = clampStick(latest.rc[3]);
}

MlResult MlEngine::infer() const {
    MlResult result = {};
    if (!ready() || model_ == nullptr) return result;

    float features[FeatureCount];
    extractFeatures(features);

    int8_t inputQ[FeatureCount];
    for (size_t i = 0; i < FeatureCount; i++) {
        inputQ[i] = quantize(features[i], model_->inputScale, model_->inputZeroPoint);
    }

    int8_t hiddenQ[SHINOBI_ML_HIDDEN_SIZE];
    if (model_->weightScale <= 0.0f) return result;
    for (int h = 0; h < SHINOBI_ML_HIDDEN_SIZE; h++) {
        int32_t acc = model_->b1[h];
        for (size_t i = 0; i < FeatureCount; i++) {
            acc += static_cast<int32_t>(model_->w1[h][i]) *
                   static_cast<int32_t>(inputQ[i]);
        }
        float hidden = static_cast<float>(acc) * model_->inputScale * model_->weightScale;
        if (hidden < 0.0f) hidden = 0.0f;  // ReLU
        hiddenQ[h] = quantize(hidden, model_->hiddenScale, model_->hiddenZeroPoint);
    }

    for (int o = 0; o < SHINOBI_ML_OUTPUT_SIZE; o++) {
        int32_t acc = model_->b2[o];
        for (int h = 0; h < SHINOBI_ML_HIDDEN_SIZE; h++) {
            acc += static_cast<int32_t>(model_->w2[o][h]) *
                   static_cast<int32_t>(hiddenQ[h]);
        }
        const float out =
            static_cast<float>(acc) * model_->hiddenScale * model_->weightScale;
        int32_t us = static_cast<int32_t>(lroundf(out * model_->outputScale));
        if (us > 32767) us = 32767;
        if (us < -32768) us = -32768;
        result.correction[o] = static_cast<int16_t>(us);
    }
    return result;
}
