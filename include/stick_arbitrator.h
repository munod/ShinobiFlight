#pragma once

#include <stdint.h>

#include "config.h"

// Mixes pilot RC inputs with AI corrections.
// Invariants (PRD §2, §5, §6):
//  - pilot inputs are never delayed or reshaped;
//  - any roll/pitch/yaw deflection beyond the deadband disables AI assistance;
//  - with the override switch off, output is always the untouched pilot input;
//  - AI corrections are clamped and slew-rate limited.
class StickArbitrator {
public:
    struct Input {
        uint16_t roll = 1500;
        uint16_t pitch = 1500;
        uint16_t yaw = 1500;
        uint16_t throttle = 1000;
    };

    struct Correction {
        int16_t roll = 0;
        int16_t pitch = 0;
        int16_t yaw = 0;
        int16_t throttle = 0;
    };

    struct Output {
        Input channels;
        bool aiActive = false;
    };

    // overrideEnabled: state of the AUX "MSP OVERRIDE" switch.
    // aiRequested: correction requested by the AI in microseconds (channels 0..3).
    Output update(const Input &pilot, const Correction &aiRequested, bool overrideEnabled);

    // True if the pilot is actively commanding roll/pitch/yaw beyond deadband.
    static bool pilotActive(const Input &pilot, uint16_t deadbandUs = SHINOBI_STICK_DEADBAND_US);

private:
    Correction applyLimits(const Correction &requested);
    static uint16_t clampChannel(int32_t value);

    Correction lastApplied_;
    bool hasLast_ = false;
};
