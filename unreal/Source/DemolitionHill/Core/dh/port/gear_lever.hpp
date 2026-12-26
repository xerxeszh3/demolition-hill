// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dh/port/chassis.hpp"

namespace dh::port {

// Which gear a car's manual is asked for: -1 reverse, 0 neutral, 1..4. A gear
// that would over-rev the engine, or go backwards at speed, is refused, as in
// Jim Smith's Demolition Hill (player_driver.gd).
class GearLever {
public:
    int gear() const { return gear_; }
    // One up (+1) or down (-1). False if it's refused.
    bool move(int step, const Chassis& car);
    // From an automatic that's on its way: the gear that suits its speed.
    void take_over(const Chassis& car);
    void reset() { gear_ = 1; }

private:
    int gear_ = 1;
};

// Revs the road would give the engine in one of the manual's gears.
double manual_revs(const Chassis& car, int gear);
int manual_gears(const Chassis& car);

// More of these and the next gear up pulls as hard.
constexpr double kShiftUpRevs = 4500.0;
// Time to shift up.
bool shift_light(const Chassis& car);

// Drives a manual for somebody who only knows an automatic: the bots, when one
// drives the player's car in tests.
class RevShifter {
public:
    vehicle::DriverInput update(const vehicle::DriverInput& pedals, const Chassis& car, double dt);
    void reset() { *this = {}; }
    int shifts() const { return shifts_; }

private:
    GearLever lever_;
    double rest_ = 0.0;     // s since the last shift
    double braking_ = 0.0;  // s with the brake on at a standstill
    int shifts_ = 0;
};

}  // namespace dh::port
