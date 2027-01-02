#pragma once

#include <stdint.h>

#include "config.h"

#define SHINOBI_ML_INPUT_SIZE SHINOBI_ML_FEATURE_COUNT
#define SHINOBI_ML_HIDDEN_SIZE 16
#define SHINOBI_ML_OUTPUT_SIZE 4

// Quantized INT8 MLP model: Input -> ReLU(Hidden) -> Output (R,P,Y,T corrections).
// Weights are int8 with a model-level `weightScale`; biases are int32
// accumulators in (input_quant * weight_quant) units.
struct MlModel {
    int8_t w1[SHINOBI_ML_HIDDEN_SIZE][SHINOBI_ML_INPUT_SIZE];
    int32_t b1[SHINOBI_ML_HIDDEN_SIZE];
    int8_t w2[SHINOBI_ML_OUTPUT_SIZE][SHINOBI_ML_HIDDEN_SIZE];
    int32_t b2[SHINOBI_ML_OUTPUT_SIZE];

    float weightScale;
    float inputScale;
    int32_t inputZeroPoint;
    float hiddenScale;
    int32_t hiddenZeroPoint;
    float outputScale;  // maps dequantized output to microseconds
};

// Neutral placeholder model: all weights/biases zero until a trained model
// is generated and validated on flight data.
extern const MlModel kDefaultMlModel;
