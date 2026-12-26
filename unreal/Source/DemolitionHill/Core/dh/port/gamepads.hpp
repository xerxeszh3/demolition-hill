// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// PlayStation's gamepads, which Unreal doesn't know on a PC: what they send and
// what they want to be told, as Linux's hid-playstation has it. And what a
// gamepad feels like in the hands of whoever drives.
namespace dh::port {

enum class PadKind : int { None, DualShock4, DualSense };
PadKind pad_kind(std::uint16_t vendor, std::uint16_t product);

// Named by where they are. Triggers and sticks count too, once they're far enough over.
enum class PadButton : int {
    Bottom, Right, Left, Top,
    LeftShoulder, RightShoulder, LeftTrigger, RightTrigger,
    SpecialLeft, SpecialRight, LeftThumb, RightThumb,
    Up, Down, West, East,  // the D-pad
    LeftStickUp, LeftStickDown, LeftStickLeft, LeftStickRight,
    RightStickUp, RightStickDown, RightStickLeft, RightStickRight,
    Count
};

struct PadNow {
    // -1..1, right and up; the triggers 0..1.
    float left_x = 0.0f, left_y = 0.0f, right_x = 0.0f, right_y = 0.0f, left_trigger = 0.0f, right_trigger = 0.0f;
    std::uint32_t buttons = 0;

    bool down(PadButton which) const { return (buttons >> static_cast<int>(which) & 1u) != 0; }
};
// One report, its number first. False if it's about something else.
bool read_pad(PadKind kind, bool bluetooth, const std::uint8_t* report, std::size_t size, PadNow& out);

// The report that sets its motors going, 0..1; `count` goes up with every one sent.
std::vector<std::uint8_t> rumble_report(PadKind kind, bool bluetooth, double heavy, double light, std::uint8_t count);
// Asking for this one, and so many bytes, gets everything out of it over Bluetooth.
struct PadFeature {
    std::uint8_t number;
    std::size_t size;
};
PadFeature full_reports(PadKind kind);

// What's to be felt of the car, this frame.
struct PadFeel {
    double knock = 0.0;   // N s, the hardest since the last one
    double slide = 0.0;   // m/s the tyres slide at, on average
    double rough = 0.0;   // 0..1, the ground
    double speed = 0.0;   // m/s
    bool bouncing = false;  // off the rev limiter
};
class PadRumble {
public:
    void step(double dt, const PadFeel& now);
    double heavy() const { return heavy_; }
    double light() const { return light_; }

private:
    double hit_ = 0.0;
    double heavy_ = 0.0;
    double light_ = 0.0;
};

}  // namespace dh::port
