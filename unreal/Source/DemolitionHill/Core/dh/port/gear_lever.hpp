// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dh/port/chassis.hpp"

namespace dh::port {

// Which gear a car's manual is asked for: -1 reverse, 0 neutral, 1..4. A gear
// that would over-rev the engine is refused. Forward gears always go in while
// it rolls backwards. Reverse at speed is remembered, and Chassis puts it in
// once the car is slow enough, unless the lever has moved on by then.
class GearLever {
public:
    // Where the lever is. The gearbox is in the same gear as soon as it has
    // shifted, or it's the one waiting().
    int gear() const { return gear_; }
    // The gear it's in that can't go in yet, or kNotWaiting (0 is neutral).
    int waiting(const Chassis& car) const { return car.waiting() == gear_ ? gear_ : kNotWaiting; }
    // One up (+1) or down (-1). False if it's refused. Up from neutral at speed
    // it's the lowest gear that will do.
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

// More of these and the next gear up pulls as hard: a little short of the redline.
double shift_up_revs(const Chassis& car);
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
