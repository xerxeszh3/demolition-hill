// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

#include "dh/port/chassis.hpp"

namespace dh::port {

// The help players and bots get at the limit of grip: the same rules and
// numbers as game/scripts/vehicle/driving_aids.gd, where the why is written
// down. Shapes inputs only; the tyres still decide what happens.
// How much of the driving is done for whoever drives.
enum class Help : std::uint8_t {
    Off,     // the pedals and the wheel as they are
    Pedals,  // eases spinning wheels and locked brakes, and never steers
    Full,    // catches slides as well and holds them at an angle: what bots drive with
    Count,
};

class DrivingAids {
public:
    // One tick, after Chassis::step. Returns what to hand to set_input.
    vehicle::DriverInput update(const Chassis& car, const BodyState& body, const vehicle::DriverInput& raw, double dt,
                                Help help = Help::Full);

    // What a stick pushed so far (-1..1) asks of the wheel. At speed a few
    // degrees at the front wheels are all the tyres can use, so most of the
    // stick's way is for those. All the way is all the way, as with a key.
    static double stick(double pushed, const Chassis& car);
    static double pedal_curve(double pedal, double grip);
    // The share of its full torque an engine gives at `revs`, of its redline,
    // with the throttle opened so far: 0..1 each.
    static double torque_share(double opened, double revs);

private:
    double hands_on(const Chassis& car, double wanted, double dt);

    double hands_ = 0.0;  // rad at the front wheels, + = right, where the driver has them
    double throttle_limit_ = 1.0;
    double brake_limit_ = 1.0;
    double help_ = 1.0;
    double drift_ = 0.0;  // 1: sliding on purpose
    double wanted_ = 0.0;    // degrees the tail is to hang out
    double countered_ = 0.0;  // s of countersteering hard
    double wheel_ = 0.0;
    double last_slide_ = 0.0;
    double slide_rate_ = 0.0;
};

// A key is all or nothing: this opens the throttle like a foot would, slower
// on slippery ground.
class KeyboardThrottle {
public:
    double update(double target, const Chassis& car, double dt);

private:
    double throttle_ = 0.0;
};

}  // namespace dh::port
