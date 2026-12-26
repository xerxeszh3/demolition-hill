// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/driving_aids.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

constexpr double kCatchGain = 3.0;
constexpr double kLookAhead = 0.2;
constexpr double kSpinGain = 1.5;
constexpr double kSteerRateCrawl = 6.0;
constexpr double kSteerRateFast = 1.5;
constexpr double kSteerRateSpeed = 15.0;
constexpr double kSlideRateBlend = 0.15;
constexpr double kDriveSlip = 1.1;
constexpr double kCorneringShare = 0.25;
constexpr double kLeastThrottle = 0.15;
constexpr double kBrakeSlip = 1.3;
constexpr double kLeastBrake = 0.08;
constexpr double kBrakeShut = 12.0;
constexpr double kBrakeOpen = 3.0;
constexpr double kEaseGain = 4.0;
constexpr double kEaseShut = 5.0;
constexpr double kEaseOpen = 1.5;
constexpr double kPedalLinearTarmac = 0.75;
constexpr double kPedalLinearNoGrip = 0.1;
constexpr double kTarmacGrip = 0.85;
constexpr double kCatchFrom = 3.0;
constexpr double kCatchFull = 6.0;
constexpr double kHandbrakeFade = 0.6;
constexpr double kFreeSpinStraight = 1.5;
constexpr double kFreeSpinCornering = 0.5;
constexpr double kThrottleRiseRate = 3.0;
constexpr double kRiseRateGrip = 0.72;

// How close to their peak the tyres are let. The Godot game keeps well short
// of it, which on asphalt leaves a fifth of the grip unused: with the wheel
// hard over the cars ran wide. Here both ends go all the way.
struct Limits {
    double front, rear;
};
constexpr Limits kGodot{0.75, 0.8}, kOurs{1.0, 1.0};
const Limits& limits(const Chassis& car) { return car.on_edges ? kGodot : kOurs; }

// A slide on purpose. The handbrake starts it, and a foot on the throttle
// keeps it going: the back tyres spin, which is what keeps the speed up. The
// front wheels point where the car is going by themselves, as their caster
// has them do, and the wheel says how far the tail hangs out.
constexpr double kDriftFrom = 6.0, kDriftBelow = 4.0;  // m/s
constexpr double kDriftGone = 7.0;                     // degrees of slide
constexpr double kSpun = 80.0;                         // the same
constexpr double kDriftFades = 0.5, kDriftTakes = 0.1; // s
constexpr double kDriftFoot = 0.35;                    // of the throttle
constexpr double kAngle = 26.0, kMoreAngle = 9.0, kLessAngle = 5.0;  // degrees: hands off, turned in, countersteering
constexpr double kAngleRate = 15.0;  // degrees/s that changes
constexpr double kPatience = 2.0, kStraightens = 1.5;  // s of countersteering hard before it means straighten up, and that that takes
constexpr double kDriftBite = 0.8;    // of the front tyres' peak: what holds against the back ones' push
constexpr double kAnglePull = 0.15, kAngleDamping = 0.035;             // of the front tyres' peak per degree and per degree/s
constexpr double kHandbrakeAngle = 28.0, kHandbrakeAhead = 0.3;        // degrees at which it lets go, s it looks ahead
constexpr double kDriftSpin = 1.2, kDriftSpinWide = 0.25, kWide = 20.0;  // slip ratio, and as many degrees past the angle asked for
constexpr double kDegrees = 180.0 / kPi;

double mix(double a, double b, double t) { return a + (b - a) * t; }
double sign(double v) { return v > 0.0 ? 1.0 : (v < 0.0 ? -1.0 : 0.0); }

// Peak friction, and the slip ratio and angle where the tyre reaches it.
struct Grip {
    double mu, ratio, angle;
};

Grip wheel_grip(const Chassis& car, int wheel) {
    const auto i = static_cast<std::size_t>(wheel);
    const vehicle::SurfaceGrip& g = car.hits()[i].ground.grip;
    const vehicle::VehicleParams& p = car.params();
    return {g.mu * p.grip_scale * std::clamp(car.sim().modifiers().grip[i], 0.0, 1.0),
            p.tire.peak_slip_ratio * g.slip_scale, p.tire.peak_slip_angle * g.slip_scale};
}

Grip rear_grip(const Chassis& car) {
    const Grip left = wheel_grip(car, vehicle::kRearLeft);
    const Grip right = wheel_grip(car, vehicle::kRearRight);
    return left.mu > right.mu ? left : right;
}

const vehicle::WheelOutput& wheel(const Chassis& car, int index) {
    return car.sim().wheels()[static_cast<std::size_t>(index)];
}

double rear_slide(const Chassis& car) {
    return (wheel(car, vehicle::kRearLeft).slip_angle + wheel(car, vehicle::kRearRight).slip_angle) * 0.5;
}

double from_catch_speed(double speed) {
    return std::clamp((speed - kCatchFrom) / (kCatchFull - kCatchFrom), 0.0, 1.0);
}

double ease_throttle(const Chassis& car, double limit, double wanted, double angle, double drift, double dt) {
    const double speed = std::max(std::abs(car.ground_speed()), 1.0);
    const Grip grip = rear_grip(car);
    const double ratio = std::max(wheel(car, vehicle::kRearLeft).slip_ratio, wheel(car, vehicle::kRearRight).slip_ratio);
    const double cornering = speed > kCatchFrom ? std::clamp(std::abs(rear_slide(car)) / grip.angle, 0.0, 1.0) : 0.0;
    double allowed = std::max(grip.ratio * kDriveSlip * mix(1.0, kCorneringShare, cornering),
                                    mix(kFreeSpinStraight, kFreeSpinCornering, cornering) / speed);
    allowed = mix(allowed, mix(kDriftSpin, kDriftSpinWide, std::clamp((angle - wanted) / kWide, 0.0, 1.0)), drift);
    const double spare = 1.0 - std::max(ratio, 0.0) / allowed;
    return std::clamp(limit + std::clamp(spare * kEaseGain, -kEaseShut, kEaseOpen) * dt, kLeastThrottle, 1.0);
}

double ease_brake(const Chassis& car, double limit, double dt) {
    if (std::abs(car.ground_speed()) < kCatchFrom) {
        return std::min(limit + kEaseShut * dt, 1.0);
    }
    const double cornering = std::clamp(std::abs(rear_slide(car)) / rear_grip(car).angle, 0.0, 1.0);
    double spare = 1.0;
    for (int i = 0; i < vehicle::kWheelCount; ++i) {
        if (!car.hits()[static_cast<std::size_t>(i)].hit) {
            continue;
        }
        double allowed = wheel_grip(car, i).ratio * kBrakeSlip;
        if (i >= vehicle::kRearLeft) {
            allowed *= mix(1.0, kCorneringShare, cornering);
        }
        spare = std::min(spare, 1.0 + wheel(car, i).slip_ratio / allowed);
    }
    return std::clamp(limit + std::clamp(spare * kEaseGain, -kBrakeShut, kBrakeOpen) * dt, kLeastBrake, 1.0);
}

double slide_correction(const Chassis& car, const BodyState& body, double slide) {
    const double speed = car.ground_speed();
    if (speed < kCatchFrom || !(car.hits()[vehicle::kRearLeft].hit || car.hits()[vehicle::kRearRight].hit)) {
        return 0.0;
    }
    const Grip grip = rear_grip(car);
    double correction = -sign(slide) * std::max(std::abs(slide) - limits(car).rear * grip.angle, 0.0) * kCatchGain;
    const double turning = body.angular_velocity.y;  // + = left
    if (turning * slide < 0.0) {
        const double lean = body.pose.right.y * sign(turning);
        const double fastest = std::max(grip.mu + lean, 0.1) * 9.81 / speed;
        correction += sign(turning) * std::max(std::abs(turning) - fastest, 0.0) * kSpinGain;
    }
    return correction * from_catch_speed(speed);
}

double turn_wheel(const Chassis& car, double wheel_now, double raw, double correction, double dt) {
    if (raw * correction > 0.0) {
        return raw;
    }
    const double from = wheel_now * raw > 0.0 ? wheel_now : 0.0;
    if (std::abs(raw) <= std::abs(from)) {
        return raw;
    }
    const double rate = mix(kSteerRateCrawl, kSteerRateFast, std::clamp(car.ground_speed() / kSteerRateSpeed, 0.0, 1.0));
    return from + std::clamp(raw - from, -rate * dt, rate * dt);
}

// rad at the front wheels with the wheel hard over. The cars can turn them
// further, at any speed, but that's for catching slides.
double everyday_lock(const Chassis& car) {
    static const vehicle::Steering kEveryday;
    return kEveryday.max_angle_at(car.ground_speed());
}

double limit_lock(const Chassis& car, double steer, double correction, double help) {
    const double speed = car.ground_speed();
    if (steer * correction > 0.0 || speed < kCatchFrom) {
        return steer;
    }
    const double side = sign(steer);
    const double best = std::max(wheel_grip(car, vehicle::kFrontLeft).angle, wheel_grip(car, vehicle::kFrontRight).angle) * limits(car).front;
    const double slip = (wheel(car, vehicle::kFrontLeft).slip_angle + wheel(car, vehicle::kFrontRight).slip_angle) * 0.5 * side;
    double most = (car.sim().steering().angle() * side + best - slip) / everyday_lock(car);
    most = mix(1.0, std::clamp(most, 0.0, 1.0), from_catch_speed(speed) * help);
    return side * std::min(std::abs(steer), most);
}

// Where the front wheels have to point to roll along with the car, + = right.
double way_ahead(const Chassis& car) {
    return car.sim().steering().angle() - (wheel(car, vehicle::kFrontLeft).slip_angle + wheel(car, vehicle::kFrontRight).slip_angle) * 0.5;
}

}  // namespace

double DrivingAids::pedal_curve(double pedal, double grip) {
    const double linear = mix(kPedalLinearNoGrip, kPedalLinearTarmac, std::clamp(grip / kTarmacGrip, 0.0, 1.0));
    return pedal * (linear + (1.0 - linear) * pedal);
}

vehicle::DriverInput DrivingAids::update(const Chassis& car, const BodyState& body, const vehicle::DriverInput& raw,
                                         double dt) {
    vehicle::DriverInput out = raw;
    const double full = car.sim().steering().max_angle_at(car.ground_speed());
    const double lock = everyday_lock(car) / full;  // of the whole rack
    // In reverse the pedals swap over and slip runs the other way.
    if (car.sim().telemetry().gear < 0) {
        throttle_limit_ = 1.0;
        brake_limit_ = 1.0;
        wheel_ = raw.steer;
        help_ = raw.handbrake ? 0.0 : std::min(help_ + dt / kHandbrakeFade, 1.0);
        drift_ = 0.0;
        out.steer = raw.steer * lock;
        return out;
    }
    const double slide = rear_slide(car);
    slide_rate_ = mix(slide_rate_, (slide - last_slide_) / dt, kSlideRateBlend);
    last_slide_ = slide;
    const double side = sign(slide);
    const double angle = std::abs(slide) * kDegrees, widening = slide_rate_ * side * kDegrees;
    if (car.on_edges) {
        help_ = raw.handbrake ? 0.0 : std::min(help_ + dt / kHandbrakeFade, 1.0);
    } else {
        const double speed = car.ground_speed();
        const bool on = speed > kDriftBelow && angle < kSpun && (raw.handbrake ? drift_ > 0.0 || speed > kDriftFrom : raw.throttle > kDriftFoot && angle > kDriftGone);
        drift_ = raw.handbrake && on ? 1.0 : std::clamp(drift_ + (on && drift_ > 0.0 ? dt / kDriftTakes : -dt / kDriftFades), 0.0, 1.0);
        help_ = raw.handbrake && drift_ <= 0.0 ? 0.0 : 1.0;
        out.handbrake = raw.handbrake && (drift_ <= 0.0 || angle + widening * kHandbrakeAhead < kHandbrakeAngle);
    }
    const double steered = raw.steer * side;  // + = further round the turn
    countered_ = drift_ > 0.0 && steered < -0.9 ? countered_ + dt : 0.0;
    const double asked = (kAngle + steered * (steered > 0.0 ? kMoreAngle : kLessAngle)) * (1.0 - std::clamp((countered_ - kPatience) / kStraightens, 0.0, 1.0));
    wanted_ = drift_ > 0.0 && !raw.handbrake ? wanted_ + std::clamp(asked - wanted_, -kAngleRate * dt, kAngleRate * dt) : kAngle;

    throttle_limit_ = ease_throttle(car, throttle_limit_, wanted_, angle, drift_, dt);
    brake_limit_ = ease_brake(car, brake_limit_, dt);
    out.throttle = std::min(pedal_curve(raw.throttle, rear_grip(car).mu), mix(1.0, throttle_limit_, help_));
    out.brake = std::min(raw.brake, brake_limit_);
    const double correction = slide_correction(car, body, slide + slide_rate_ * kLookAhead);
    wheel_ = turn_wheel(car, wheel_, raw.steer, correction, dt);
    double steer = std::clamp((limit_lock(car, wheel_, correction, help_) + correction * help_) * lock, -1.0, 1.0);
    if (drift_ > 0.0 && angle > kDriftGone) {
        const double push = std::clamp(kDriftBite + (wanted_ - angle) * kAnglePull - widening * kAngleDamping, -1.0, 1.0);
        const double peak = std::max(wheel_grip(car, vehicle::kFrontLeft).angle, wheel_grip(car, vehicle::kFrontRight).angle);
        steer = mix(steer, std::clamp((way_ahead(car) + push * side * peak) / full, -1.0, 1.0), drift_);
    }
    out.steer = steer;
    return out;
}

double KeyboardThrottle::update(double target, const Chassis& car, double dt) {
    const double pace = std::clamp(rear_grip(car).mu / kRiseRateGrip, 0.4, 1.0);
    throttle_ = std::min(target, throttle_ + kThrottleRiseRate * pace * dt);
    return throttle_;
}

}  // namespace dh::port
