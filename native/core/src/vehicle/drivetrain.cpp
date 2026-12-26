// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/vehicle/drivetrain.hpp"

#include <algorithm>
#include <cmath>

namespace dh::vehicle {
namespace {

double clamp_finite(double value, double lo, double hi) {
    return std::isfinite(value) ? std::clamp(value, lo, hi) : 0.0;
}

}  // namespace

double engine_torque(const EngineParams& engine, double rpm) {
    const auto& curve = engine.torque_curve;
    if (curve.empty()) {
        return 0.0;
    }
    if (rpm <= curve.front().rpm) {
        return curve.front().torque * engine.torque_scale;
    }
    for (std::size_t i = 1; i < curve.size(); ++i) {
        if (rpm <= curve[i].rpm) {
            const TorquePoint& a = curve[i - 1];
            const TorquePoint& b = curve[i];
            const double t = (rpm - a.rpm) / (b.rpm - a.rpm);
            return (a.torque + t * (b.torque - a.torque)) * engine.torque_scale;
        }
    }
    return curve.back().torque * engine.torque_scale;
}

double converter_multiplier(const EngineParams& engine, double coupled_rpm) {
    const double slip = std::clamp(1.0 - std::fabs(coupled_rpm) / engine.stall_rpm, 0.0, 1.0);
    return 1.0 + (engine.converter_multiplier - 1.0) * slip;
}

DriverInput sanitize(const DriverInput& input) {
    DriverInput out;
    out.throttle = clamp_finite(input.throttle, 0.0, 1.0);
    out.brake = clamp_finite(input.brake, 0.0, 1.0);
    out.steer = clamp_finite(input.steer, -1.0, 1.0);
    out.handbrake = input.handbrake;
    out.gear = input.gear;
    return out;
}

Gearbox::Gearbox(const GearboxParams& params) : params_(params) {}

int Gearbox::top(bool manual) const {
    const bool own = manual && !params_.manual_ratios.empty();
    return static_cast<int>(own ? params_.manual_ratios.size() : params_.forward_ratios.size());
}

double Gearbox::ratio_of(int gear, bool manual) const {
    if (gear < 0) {
        return -params_.reverse_ratio * params_.final_drive;
    }
    if (gear == 0) {
        return 0.0;
    }
    const auto index = static_cast<std::size_t>(gear - 1);
    if (manual && !params_.manual_ratios.empty()) {
        return params_.manual_ratios[index] * params_.manual_final_drive;
    }
    return params_.forward_ratios[index] * params_.final_drive;
}

void Gearbox::swap(bool manual) {
    manual_ = manual;
    gear_ = std::min(gear_, top(manual));
}

bool Gearbox::can_engage(int gear, double forward_speed, double wheel_rpm, double redline_rpm) const {
    if (gear < -1 || gear > top(true)) {
        return false;
    }
    if (gear == 0) {
        return true;
    }
    if (forward_speed * gear < 0.0 && std::fabs(forward_speed) > params_.manual_direction_speed) {
        return false;  // still rolling the other way
    }
    return std::fabs(wheel_rpm * ratio_of(gear, true)) < redline_rpm;
}

PedalCommand Gearbox::update_manual(double dt, const DriverInput& raw, double forward_speed, double wheel_rpm,
                                    double redline_rpm) {
    const DriverInput input = sanitize(raw);
    if (!manual_) {
        swap(true);
    }
    shift_timer_ = std::max(0.0, shift_timer_ - dt);
    reverse_timer_ = 0.0;
    if (input.gear != gear_ && !shifting() && can_engage(input.gear, forward_speed, wheel_rpm, redline_rpm)) {
        gear_ = input.gear;
        shift_timer_ = params_.manual_shift_time;
    }
    return {input.throttle, input.brake};
}

PedalCommand Gearbox::update(double dt, const DriverInput& raw, double forward_speed, double road_rpm,
                             bool allow_direction_change) {
    const DriverInput input = sanitize(raw);
    shift_timer_ = std::max(0.0, shift_timer_ - dt);
    if (manual_) {
        swap(false);
    }
    if (gear_ == 0) {
        gear_ = 1;  // a manual driver left it in neutral
    }
    const bool stopped = allow_direction_change && std::fabs(forward_speed) < params_.reverse_engage_speed;

    // Direction changes happen only near a standstill.
    if (gear_ > 0 && stopped && input.brake > 0.1 && input.throttle < 0.05) {
        reverse_timer_ += dt;
        if (reverse_timer_ >= params_.reverse_engage_delay) {
            gear_ = -1;
            reverse_timer_ = 0.0;
        }
    } else if (gear_ < 0 && stopped && input.throttle > 0.1 && input.brake < 0.05) {
        gear_ = 1;
        reverse_timer_ = 0.0;
    } else {
        reverse_timer_ = 0.0;
    }

    if (gear_ < 0) {
        return {input.brake, input.throttle};
    }

    // Automatic shifting in forward gears.
    if (!shifting()) {
        const double upshift_at = params_.light_throttle_upshift_rpm +
                                  (params_.upshift_rpm - params_.light_throttle_upshift_rpm) * input.throttle;
        const double rpm = std::fabs(road_rpm);
        if (gear_ < top(false) && rpm > upshift_at) {
            ++gear_;
            shift_timer_ = params_.shift_time;
        } else if (gear_ > 1 && rpm < params_.downshift_rpm) {
            --gear_;
            shift_timer_ = params_.shift_time;
        }
    }
    return {input.throttle, input.brake};
}

}  // namespace dh::vehicle
