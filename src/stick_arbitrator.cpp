#include "stick_arbitrator.h"

#include <stdlib.h>

namespace {
int16_t clampOffset(int16_t value, int16_t limit) {
    if (value > limit) return limit;
    if (value < -limit) return -limit;
    return value;
}

int16_t slewToward(int16_t current, int16_t target, int16_t maxStep) {
    const int32_t diff = static_cast<int32_t>(target) - static_cast<int32_t>(current);
    if (diff > maxStep) return static_cast<int16_t>(current + maxStep);
    if (diff < -maxStep) return static_cast<int16_t>(current - maxStep);
    return target;
}
}  // namespace

uint16_t StickArbitrator::clampChannel(int32_t value) {
    if (value < SHINOBI_RC_MIN_US) return SHINOBI_RC_MIN_US;
    if (value > SHINOBI_RC_MAX_US) return SHINOBI_RC_MAX_US;
    return static_cast<uint16_t>(value);
}

bool StickArbitrator::pilotActive(const Input &pilot, uint16_t deadbandUs) {
    const int32_t rollDev = static_cast<int32_t>(pilot.roll) - SHINOBI_RC_MID_US;
    const int32_t pitchDev = static_cast<int32_t>(pilot.pitch) - SHINOBI_RC_MID_US;
    const int32_t yawDev = static_cast<int32_t>(pilot.yaw) - SHINOBI_RC_MID_US;
    return labs(rollDev) > deadbandUs || labs(pitchDev) > deadbandUs ||
           labs(yawDev) > deadbandUs;
}

StickArbitrator::Correction StickArbitrator::applyLimits(const Correction &requested) {
    Correction limited;
    limited.roll = clampOffset(requested.roll, SHINOBI_AI_MAX_OFFSET_US);
    limited.pitch = clampOffset(requested.pitch, SHINOBI_AI_MAX_OFFSET_US);
    limited.yaw = clampOffset(requested.yaw, SHINOBI_AI_MAX_OFFSET_US);
    limited.throttle = clampOffset(requested.throttle, SHINOBI_AI_MAX_OFFSET_US);

    if (!hasLast_) {
        lastApplied_ = Correction{};
        hasLast_ = true;
    }
    Correction stepped;
    stepped.roll = slewToward(lastApplied_.roll, limited.roll, SHINOBI_AI_MAX_SLEW_US_PER_TICK);
    stepped.pitch = slewToward(lastApplied_.pitch, limited.pitch, SHINOBI_AI_MAX_SLEW_US_PER_TICK);
    stepped.yaw = slewToward(lastApplied_.yaw, limited.yaw, SHINOBI_AI_MAX_SLEW_US_PER_TICK);
    stepped.throttle =
        slewToward(lastApplied_.throttle, limited.throttle, SHINOBI_AI_MAX_SLEW_US_PER_TICK);
    lastApplied_ = stepped;
    return stepped;
}

StickArbitrator::Output StickArbitrator::update(const Input &pilot, const Correction &aiRequested,
                                               bool overrideEnabled) {
    Output out;
    out.channels = pilot;
    out.aiActive = false;

    if (!overrideEnabled || pilotActive(pilot)) {
        // Pilot has absolute priority: decay the stored AI offset so no stale
        // correction leaks into a later re-enable.
        lastApplied_ = Correction{};
        hasLast_ = true;
        return out;
    }

    const Correction applied = applyLimits(aiRequested);
    out.channels.roll = clampChannel(static_cast<int32_t>(pilot.roll) + applied.roll);
    out.channels.pitch = clampChannel(static_cast<int32_t>(pilot.pitch) + applied.pitch);
    out.channels.yaw = clampChannel(static_cast<int32_t>(pilot.yaw) + applied.yaw);
    out.channels.throttle = clampChannel(static_cast<int32_t>(pilot.throttle) + applied.throttle);
    out.aiActive = true;
    return out;
}
