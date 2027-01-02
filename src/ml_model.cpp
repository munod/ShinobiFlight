#include "ml_model.h"

// Default model is intentionally neutral (zero correction). Replace with a
// generated quantized model once training data is available.
const MlModel kDefaultMlModel = {
    {},
    {},
    {},
    {},
    1.0f,
    1.0f / 32.0f,
    0,
    1.0f / 32.0f,
    0,
    1.0f,
};
