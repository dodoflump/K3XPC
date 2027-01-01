#pragma once
#include "gyro.h"

// SDL and GyroSense use the same axes. The PS3 puzzle controls encode different
// signs and scales, so aim must use the original samples, not the cellPad axes.
inline bool sdl_motion_valid(const float acc[3], const float gyro[3]) {
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(acc[i]) || !std::isfinite(gyro[i])) return false;
    return std::abs(acc[0]) + std::abs(acc[1]) + std::abs(acc[2]) >= 0.001f;
}

inline void sdl_feed_gyro(GyroSense*& sense, const float acc[3], const float gyro[3], double seconds) {
    if (!sdl_motion_valid(acc, gyro)) return;
    float w[3], a[3];
    for (int i = 0; i < 3; ++i) {
        w[i] = gyro[i] * 57.29578f; // radians/s to degrees/s
        a[i] = acc[i] / 9.80665f;   // m/s^2 to g
    }
    if (!sense) sense = gyro_new();
    gyro_add(sense, w, a, seconds);
}
