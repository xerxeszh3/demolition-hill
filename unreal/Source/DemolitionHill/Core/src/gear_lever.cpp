// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/gear_lever.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dh::port {
namespace {
constexpr double kShiftDownRevs = 3500.0;  // the most a gear lower may give
constexpr double kBetweenShifts = 0.35;    // s
constexpr double kBeforeReverse = 0.25;    // s on the brake
constexpr double kPulling = 0.05;          // pedal
}  // namespace

int manual_gears(const Chassis& car) {
    const vehicle::GearboxParams& box = car.params().gearbox;
    return static_cast<int>(box.manual_ratios.empty() ? box.forward_ratios.size() : box.manual_ratios.size());
}

double manual_revs(const Chassis& car, int gear) {
    const vehicle::GearboxParams& box = car.params().gearbox;
    const bool own = !box.manual_ratios.empty();
    const double ratio = gear < 0    ? box.reverse_ratio * box.final_drive
                         : gear == 0 ? 0.0
                         : own       ? box.manual_ratios[static_cast<std::size_t>(gear - 1)] * box.manual_final_drive
                                     : box.forward_ratios[static_cast<std::size_t>(gear - 1)] * box.final_drive;
    return std::abs(car.ground_speed()) / car.params().wheel_radius * ratio * 30.0 / kPi;
}

bool shift_light(const Chassis& car) {
    const vehicle::VehicleTelemetry& now = car.sim().telemetry();
    return now.gear > 0 && now.gear < manual_gears(car) && now.engine_rpm > kShiftUpRevs;
}

bool GearLever::move(int step, const Chassis& car) {
    if (!car.sim().can_engage(gear_ + step, car.ground_speed())) {
        return false;
    }
    gear_ += step;
    return true;
}

void GearLever::take_over(const Chassis& car) {
    const bool back = car.sim().telemetry().gear < 0 && car.ground_speed() < car.params().gearbox.reverse_engage_speed;
    gear_ = back ? -1 : 1;
    while (gear_ > 0 && gear_ < manual_gears(car) && manual_revs(car, gear_) > kShiftUpRevs) {
        ++gear_;
    }
}

vehicle::DriverInput RevShifter::update(const vehicle::DriverInput& pedals, const Chassis& car, double dt) {
    vehicle::DriverInput out = pedals;
    const double speed = car.ground_speed();
    const bool stopped = std::abs(speed) < car.params().gearbox.reverse_engage_speed;
    const bool wants_back = pedals.brake > 0.1 && pedals.throttle < kPulling;
    rest_ += dt;
    braking_ = stopped && wants_back ? braking_ + dt : 0.0;
    const auto shift = [&](int step) {
        if (rest_ > kBetweenShifts && lever_.move(step, car)) {
            rest_ = 0.0;
            ++shifts_;
        }
    };
    if (lever_.gear() <= 0) {
        // On the way back, or on the way there.
        const bool forward = lever_.gear() < 0 ? stopped && pedals.throttle > 0.1 : !wants_back;
        if (forward || lever_.gear() == 0) {
            shift(forward ? 1 : -1);
        }
        if (lever_.gear() < 0) {
            std::swap(out.throttle, out.brake);
        }
    } else if (braking_ > kBeforeReverse && lever_.gear() == 1) {
        shift(-1);
    } else if (lever_.gear() < manual_gears(car) && manual_revs(car, lever_.gear()) > kShiftUpRevs) {
        shift(1);
    } else if (lever_.gear() > 1 && manual_revs(car, lever_.gear() - 1) < kShiftDownRevs) {
        shift(-1);
    }
    out.gear = lever_.gear();
    return out;
}

}  // namespace dh::port
