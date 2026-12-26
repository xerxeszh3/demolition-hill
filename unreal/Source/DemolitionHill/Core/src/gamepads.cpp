// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/gamepads.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

constexpr float kStickCounts = 0.5f;     // over this far it's a button to the menu
constexpr float kTriggerCounts = 0.12f;
constexpr std::size_t kBluetoothSize = 78;

// --- What a car feels like ---
constexpr double kSoftest = 900.0;     // N s; below that it's the road
constexpr double kHardest = 15000.0;
constexpr double kHitFades = 3.2;      // 1/s
constexpr double kSlidesFrom = 1.5, kSlidesFully = 9.0;  // m/s
constexpr double kMostSlide = 0.32, kMostRough = 0.13, kLimiter = 0.22;
constexpr double kRoughSpeed = 22.0;   // m/s
constexpr double kQuick = 14.0;        // 1/s

float stick(std::uint8_t v) { return std::clamp((static_cast<float>(v) - 127.5f) / 127.5f, -1.0f, 1.0f); }

// The same three bytes for both of them.
std::uint32_t buttons_from(std::uint8_t first, std::uint8_t second) {
    std::uint32_t out = 0;
    const auto set = [&out](bool on, PadButton which) { out |= on ? 1u << static_cast<int>(which) : 0u; };
    // The D-pad is a compass: 0 is up, then clockwise; 8 is nothing.
    const int way = first & 15;
    set(way == 7 || way == 0 || way == 1, PadButton::Up);
    set(way >= 1 && way <= 3, PadButton::East);
    set(way >= 3 && way <= 5, PadButton::Down);
    set(way >= 5 && way <= 7, PadButton::West);
    set((first & 0x10) != 0, PadButton::Left);
    set((first & 0x20) != 0, PadButton::Bottom);
    set((first & 0x40) != 0, PadButton::Right);
    set((first & 0x80) != 0, PadButton::Top);
    set((second & 0x01) != 0, PadButton::LeftShoulder);
    set((second & 0x02) != 0, PadButton::RightShoulder);
    set((second & 0x10) != 0, PadButton::SpecialLeft);
    set((second & 0x20) != 0, PadButton::SpecialRight);
    set((second & 0x40) != 0, PadButton::LeftThumb);
    set((second & 0x80) != 0, PadButton::RightThumb);
    return out;
}

std::uint32_t crc32(std::uint32_t crc, const std::uint8_t* data, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = crc >> 1 ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    }
    return crc;
}

}  // namespace

PadKind pad_kind(std::uint16_t vendor, std::uint16_t product) {
    if (vendor != 0x054c) {
        return PadKind::None;
    }
    switch (product) {
        case 0x05c4:
        case 0x09cc:
        case 0x0ba0: return PadKind::DualShock4;  // the last is its USB adapter
        case 0x0ce6:
        case 0x0df2: return PadKind::DualSense;   // the last is the Edge
        default: return PadKind::None;
    }
}

bool read_pad(PadKind kind, bool bluetooth, const std::uint8_t* report, std::size_t size, PadNow& out) {
    // Sticks, buttons and triggers: the DualSense has the triggers first, except in
    // the short report both send over Bluetooth until they're asked for more.
    std::size_t at = 1;
    bool triggers_first = kind == PadKind::DualSense && !bluetooth;
    if (kind == PadKind::None || size < 10) {
        return false;
    }
    if (bluetooth && kind == PadKind::DualShock4 && report[0] == 0x11) {
        at = 3;
    } else if (bluetooth && kind == PadKind::DualSense && report[0] == 0x31) {
        at = 2;
        triggers_first = true;
    } else if (report[0] != 0x01) {
        return false;
    }
    if (size < at + 10) {
        if (triggers_first || size < at + 9) {
            return false;
        }
    }
    const std::uint8_t* it = report + at;
    const std::uint8_t left = it[triggers_first ? 4 : 7], right = it[triggers_first ? 5 : 8];
    out.left_x = stick(it[0]);
    out.left_y = -stick(it[1]);
    out.right_x = stick(it[2]);
    out.right_y = -stick(it[3]);
    out.left_trigger = static_cast<float>(left) / 255.0f;
    out.right_trigger = static_cast<float>(right) / 255.0f;
    out.buttons = triggers_first ? buttons_from(it[7], it[8]) : buttons_from(it[4], it[5]);
    const auto set = [&out](bool on, PadButton which) { out.buttons |= on ? 1u << static_cast<int>(which) : 0u; };
    set(out.left_trigger > kTriggerCounts, PadButton::LeftTrigger);
    set(out.right_trigger > kTriggerCounts, PadButton::RightTrigger);
    set(out.left_y > kStickCounts, PadButton::LeftStickUp);
    set(out.left_y < -kStickCounts, PadButton::LeftStickDown);
    set(out.left_x < -kStickCounts, PadButton::LeftStickLeft);
    set(out.left_x > kStickCounts, PadButton::LeftStickRight);
    set(out.right_y > kStickCounts, PadButton::RightStickUp);
    set(out.right_y < -kStickCounts, PadButton::RightStickDown);
    set(out.right_x < -kStickCounts, PadButton::RightStickLeft);
    set(out.right_x > kStickCounts, PadButton::RightStickRight);
    return true;
}

PadFeature full_reports(PadKind kind) {
    return kind == PadKind::DualSense ? PadFeature{0x05, 41} : PadFeature{0x02, 37};
}

std::vector<std::uint8_t> rumble_report(PadKind kind, bool bluetooth, double heavy, double light, std::uint8_t count) {
    const auto motor = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); };
    std::vector<std::uint8_t> out;
    std::size_t at = 1;
    if (kind == PadKind::DualShock4) {
        out.assign(bluetooth ? kBluetoothSize : 32, 0);
        out[0] = bluetooth ? 0x11 : 0x05;
        if (bluetooth) {
            out[1] = 0xc0;  // it's a report, and it has a checksum
            at = 3;
        }
        out[at] = 0x01;  // only the motors: the light stays as it is
        out[at + 3] = motor(light);
        out[at + 4] = motor(heavy);
    } else if (kind == PadKind::DualSense) {
        out.assign(bluetooth ? kBluetoothSize : 63, 0);
        out[0] = bluetooth ? 0x31 : 0x02;
        if (bluetooth) {
            out[1] = static_cast<std::uint8_t>((count & 15) << 4);
            out[2] = 0x10;
            at = 3;
        }
        out[at] = 0x03;  // motors as the older ones had them
        out[at + 2] = motor(light);
        out[at + 3] = motor(heavy);
    }
    if (bluetooth && !out.empty()) {
        const std::uint8_t kind_of_report = 0xa2;  // goes over the air before it, and counts
        const std::uint32_t sum = ~crc32(crc32(0xffffffffu, &kind_of_report, 1), out.data(), out.size() - 4);
        for (int i = 0; i < 4; ++i) {
            out[out.size() - 4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(sum >> (8 * i));
        }
    }
    return out;
}

void PadRumble::step(double dt, const PadFeel& now) {
    const double hit = now.knock > kSoftest ? std::sqrt(std::clamp((now.knock - kSoftest) / (kHardest - kSoftest), 0.01, 1.0)) : 0.0;
    hit_ = std::max(hit, hit_ - kHitFades * dt * std::max(hit_, 0.15));
    hit_ = std::max(hit_, 0.0);
    const double slide = kMostSlide * std::clamp((now.slide - kSlidesFrom) / (kSlidesFully - kSlidesFrom), 0.0, 1.0);
    const double rough = kMostRough * std::clamp(now.rough, 0.0, 1.0) * std::clamp(now.speed / kRoughSpeed, 0.0, 1.0);
    const double blend = 1.0 - std::exp(-kQuick * dt);
    // A hit is there at once; the rest comes and goes.
    heavy_ = std::max(hit_, heavy_ + (std::max(hit_, rough) - heavy_) * blend);
    light_ = std::max(hit_ * 0.7, light_ + (std::max({hit_ * 0.7, slide, now.bouncing ? kLimiter : 0.0}) - light_) * blend);
}

}  // namespace dh::port
