// Windows SDL3 gamepad backend. Xbox and PlayStation keep their native backends.
#pragma once
#include "pad.h"

void sdl_pad_start(); // call on the main thread before the launcher
void sdl_pad_shutdown();
int sdl_pad_count();
bool sdl_pad_switch_layout(int index);
bool sdl_pad_has_motion(int index); // physical sensors, independent of icon style or gyro setting
bool sdl_pad_read(int index, PadState& out);
bool sdl_pad_rumble(int index, uint8_t small_motor, uint8_t large_motor);
void sdl_pad_stop_rumble();

struct SdlPadSession {
    SdlPadSession() { sdl_pad_start(); }
    ~SdlPadSession() { sdl_pad_shutdown(); }
    SdlPadSession(const SdlPadSession&) = delete;
    SdlPadSession& operator=(const SdlPadSession&) = delete;
};
