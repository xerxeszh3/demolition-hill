// SPDX-License-Identifier: GPL-3.0-or-later
// PlayStation's gamepads: that every stick and button arrives where it should,
// by cable and by Bluetooth, and what the car does to the motors.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "dh/port/gamepads.hpp"

using namespace dh::port;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 25) {
        std::printf("FAIL %s\n", what.c_str());
    }
}

struct Way {
    const char* name;
    PadKind kind;
    bool bluetooth;
    std::uint8_t number;
    std::size_t size;
    std::size_t sticks, first, left;  // where the sticks, the buttons and the left trigger are
};
const Way kWays[] = {{"DualShock 4 by cable", PadKind::DualShock4, false, 0x01, 64, 1, 5, 8},
                     {"DualShock 4 by Bluetooth", PadKind::DualShock4, true, 0x11, 78, 3, 7, 10},
                     {"DualShock 4 by Bluetooth, short", PadKind::DualShock4, true, 0x01, 10, 1, 5, 8},
                     {"DualSense by cable", PadKind::DualSense, false, 0x01, 64, 1, 8, 5},
                     {"DualSense by Bluetooth", PadKind::DualSense, true, 0x31, 78, 2, 9, 6},
                     {"DualSense by Bluetooth, short", PadKind::DualSense, true, 0x01, 10, 1, 5, 8}};

std::vector<std::uint8_t> at_rest(const Way& way) {
    std::vector<std::uint8_t> out(way.size, 0);
    out[0] = way.number;
    for (std::size_t i = 0; i < 4; ++i) {
        out[way.sticks + i] = 128;
    }
    out[way.first] = 8;
    return out;
}

void test_reports() {
    struct Press {
        std::size_t byte;
        std::uint8_t value;
        PadButton button;
    };
    const Press presses[] = {{0, 0x18, PadButton::Left}, {0, 0x28, PadButton::Bottom}, {0, 0x48, PadButton::Right}, {0, 0x88, PadButton::Top},
                             {1, 0x01, PadButton::LeftShoulder}, {1, 0x02, PadButton::RightShoulder}, {1, 0x10, PadButton::SpecialLeft},
                             {1, 0x20, PadButton::SpecialRight}, {1, 0x40, PadButton::LeftThumb}, {1, 0x80, PadButton::RightThumb},
                             {0, 0, PadButton::Up}, {0, 2, PadButton::East}, {0, 4, PadButton::Down}, {0, 6, PadButton::West}};
    for (const Way& way : kWays) {
        const std::string name = way.name;
        PadNow now;
        check(read_pad(way.kind, way.bluetooth, at_rest(way).data(), way.size, now) && now.buttons == 0, name + " at rest");
        check(std::abs(now.left_x) + std::abs(now.left_y) + std::abs(now.right_x) + std::abs(now.right_y) < 0.02f, name + ": sticks in the middle");
        for (const Press& press : presses) {
            auto report = at_rest(way);
            report[way.first + press.byte] = press.value;
            check(read_pad(way.kind, way.bluetooth, report.data(), report.size(), now) && now.buttons == 1u << static_cast<int>(press.button),
                  name + ": button " + std::to_string(static_cast<int>(press.button)));
        }
        auto report = at_rest(way);
        report[way.first] = 5;
        read_pad(way.kind, way.bluetooth, report.data(), report.size(), now);
        check(now.down(PadButton::Down) && now.down(PadButton::West) && !now.down(PadButton::Up) && !now.down(PadButton::East), name + ": the D-pad in between");
        report = at_rest(way);
        report[way.sticks] = 0, report[way.sticks + 1] = 0, report[way.sticks + 2] = 255, report[way.sticks + 3] = 255;
        report[way.left] = 255, report[way.left + 1] = 51;
        check(read_pad(way.kind, way.bluetooth, report.data(), report.size(), now), name + ": all the way over");
        check(now.left_x == -1.0f && now.left_y == 1.0f && now.right_x == 1.0f && now.right_y == -1.0f, name + ": which way the sticks go");
        check(now.left_trigger == 1.0f && std::abs(now.right_trigger - 0.2f) < 0.001f, name + ": how far the triggers are pulled");
        check(now.down(PadButton::LeftStickLeft) && now.down(PadButton::LeftStickUp) && now.down(PadButton::RightStickRight) && now.down(PadButton::RightStickDown), name + ": sticks as buttons");
        check(now.down(PadButton::LeftTrigger) && now.down(PadButton::RightTrigger), name + ": triggers as buttons");
        report[0] = 0x77;
        check(!read_pad(way.kind, way.bluetooth, report.data(), report.size(), now), name + ": something else");
        for (std::size_t size = 0; size < way.left + 2; ++size) {
            check(!read_pad(way.kind, way.bluetooth, at_rest(way).data(), size, now), name + ": cut off at " + std::to_string(size));
        }
    }
    // A real one, lying on the table.
    const std::uint8_t real[64] = {0x01, 0x8c, 0x81, 0x81, 0x7f, 0x08, 0x00, 0xe0, 0x00, 0x00, 0xf7, 0xf8, 0x03};
    PadNow now;
    check(read_pad(PadKind::DualShock4, false, real, sizeof(real), now) && now.buttons == 0 && now.left_x < 0.12f && now.left_trigger == 0.0f, "a real one at rest");
    check(pad_kind(0x054c, 0x05c4) == PadKind::DualShock4 && pad_kind(0x054c, 0x0ce6) == PadKind::DualSense && pad_kind(0x045e, 0x05c4) == PadKind::None && pad_kind(0x054c, 0x0268) == PadKind::None, "which is which");
}

void test_motors() {
    const auto four = rumble_report(PadKind::DualShock4, false, 1.0, 0.2, 0);
    check(four.size() == 32 && four[0] == 0x05 && four[1] == 0x01 && four[4] == 51 && four[5] == 255, "DualShock 4 by cable");
    const auto five = rumble_report(PadKind::DualSense, false, 1.0, 0.2, 0);
    check(five.size() == 63 && five[0] == 0x02 && five[1] == 0x03 && five[3] == 51 && five[4] == 255, "DualSense by cable");
    const auto four_far = rumble_report(PadKind::DualShock4, true, 0.0, 1.0, 0);
    check(four_far.size() == 78 && four_far[0] == 0x11 && four_far[3] == 0x01 && four_far[6] == 255 && four_far[7] == 0, "DualShock 4 by Bluetooth");
    const auto five_far = rumble_report(PadKind::DualSense, true, 0.0, 1.0, 19);
    check(five_far.size() == 78 && five_far[0] == 0x31 && five_far[1] == 0x30 && five_far[2] == 0x10 && five_far[5] == 255 && five_far[6] == 0, "DualSense by Bluetooth");
    // A sum over all of it, its own four bytes too, always comes out as this.
    for (const auto& report : {four_far, five_far}) {
        std::uint32_t crc = 0xffffffffu;
        const auto add = [&crc](std::uint8_t byte) {
            crc ^= byte;
            for (int bit = 0; bit < 8; ++bit) {
                crc = (crc & 1u) != 0 ? crc >> 1 ^ 0xedb88320u : crc >> 1;
            }
        };
        add(0xa2);
        for (const std::uint8_t byte : report) {
            add(byte);
        }
        check(crc == 0xdebb20e3u, "its checksum");
    }
}

void test_feel() {
    constexpr double dt = 1.0 / 60.0;
    PadRumble pad;
    const auto after = [&pad](double seconds, const PadFeel& now) {
        for (double t = 0.0; t < seconds; t += dt) {
            pad.step(dt, now);
        }
    };
    after(1.0, {});
    check(pad.heavy() == 0.0 && pad.light() == 0.0, "nothing going on");
    PadFeel cruise;
    cruise.rough = 1.0, cruise.speed = 25.0;
    after(1.0, cruise);
    const double road = pad.heavy();
    check(road > 0.05 && road < 0.2 && pad.light() < 0.01, "dirt hums");
    PadFeel slide = cruise;
    slide.slide = 12.0;
    after(1.0, slide);
    check(pad.light() > 0.25 && pad.light() < 0.4 && std::abs(pad.heavy() - road) < 0.01, "a slide buzzes");
    PadFeel tap = cruise, bang = cruise;
    tap.knock = 2000.0, bang.knock = 14000.0;
    pad.step(dt, tap);
    const double soft = pad.heavy();
    pad.step(dt, bang);
    check(soft > road && soft < 0.45 && pad.heavy() > 0.9, "a knock is felt at once, a crash more");
    after(0.25, cruise);
    check(pad.heavy() > 0.2 && pad.heavy() < 0.8, "it lasts a moment");
    after(2.5, cruise);
    check(std::abs(pad.heavy() - road) < 0.03, "and is over");
    after(3.0, {});
    check(pad.heavy() < 0.01 && pad.light() < 0.01, "quiet once it stands");
}

}  // namespace

int main() {
    test_reports();
    test_motors();
    test_feel();
    std::printf(failures == 0 ? "pads: all well\n" : "pads: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
