#pragma once

#include <span>

namespace lynx::input {
    struct HapticPulse {
        float delaySeconds = 0.0f;
        float durationSeconds = 0.0f;
        float intensity = 1.0f;
        float sharpness = 0.5f;
    };

    struct HapticEvent {
        std::span<const HapticPulse> pulses;
    };

    bool NativeVibration(float intensity, HapticEvent event); 
}