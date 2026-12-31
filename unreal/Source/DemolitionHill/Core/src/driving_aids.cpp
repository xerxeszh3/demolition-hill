// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/driving_aids.hpp"

#include <algorithm>
#include <array>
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
constexpr double kHeldOver = 1.1, kLeastHeld = 0.5;  // of what there's grip for
constexpr double kAirborneLoad = 0.6;                // of one wheel's usual load
constexpr double kBothDrive = 0.5;
constexpr double kBrakeSlip = 1.3, kBrakeSlipOurs = 1.1;
constexpr double kLeastBrake = 0.08;
// Of the front tyres' best slip angle that a floored brake leaves them, and of
// the back ones' slip that braking may take in a turn.
constexpr double kBrakeTurned = 0.5, kBrakeTurning = 0.6;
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
// Of the wheel's way, of the way to where the car is going, and of the back
// tyres' best slip angle.
constexpr double kLetGo = 0.1, kCaster = 0.5, kLineFrom = 0.4;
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
constexpr double kStickSlip = 0.15;  // of the front tyres' best slip angle that a turn takes on top of what its radius does
constexpr double kStickFrom = 1.2, kStickFull = 1.8;  // of the back tyres' best slip angle
constexpr double kStickEnd = 4.0;
constexpr double kDegrees = 180.0 / kPi;

// Without anybody catching slides: how Jim Smith's Demolition Hill steers
// (native/core/src/vehicle/steering.cpp there). The wheel goes where the driver
// has it. Turned into a skid the front wheels may go as far as the slide does
// and a little further, and nobody's hands are quicker than kHandSpeed. Let go
// of, they trail the way the front axle goes, as on casters. When, how far and
// how soon to countersteer is the driver's business.
constexpr double kCounterFrom = 0.05, kCounterMargin = 0.14;             // rad of slide
constexpr double kTurnRate = 3.0, kReturnRate = 4.0, kCounterRate = 7.0;  // of the lock per second
constexpr double kHandSpeed = 1.22, kCasterSpeed = 2.1;                   // rad/s at the front wheels
constexpr double kCasterShare = 0.85, kHandsOff = 0.12;
constexpr double kTrailFrom = 0.052, kTrailFull = 0.157;  // rad of slide
constexpr double kTrailSlow = 3.0, kTrailFast = 5.0;      // m/s
// What spinning the driven wheels may do past the road's speed, as a share of
// it, before the pedal is eased: plenty to hang the tail out with.
constexpr double kSpinShare = 0.2, kSpinAtLeast = 6.0, kSpinFades = 3.0;  // -, m/s, m/s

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
    return {g.mu * p.grip_scale * (wheel < vehicle::kRearLeft ? p.front_grip : 1.0) * std::clamp(car.sim().modifiers().grip[i], 0.0, 1.0),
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

// How much gets past a throttle plate, after Hendricks et al., with the numbers
// as in Jiang et al. 2023 (doi 10.1177/16878132231153234): a part that goes by
// how far it's open, and one that goes by the pressure behind it against the
// air's, which makes no difference any more below kChoked.
constexpr double kChoked = 0.4125;
double past_plate(double open) {
    const double angle = open * kPi / 2.0;
    return 1.0 - 1.4073 * std::cos(angle) + 0.4087 * std::pow(std::cos(angle), 2.0);
}
double past_pressure(double behind) {
    return behind < kChoked ? 1.0 : std::sqrt(std::max(std::pow(behind, 0.4404) - std::pow(behind, 2.3143), 0.0)) / 0.7404;
}

// The pressure behind the plate with the engine at `revs`: where as much gets
// past as the engine breathes, which is that pressure times its revs. Our own
// assumption is how big the carburettor is: at the redline and wide open it
// costs 0.05 bar, the 1.5 inches of mercury four-barrels are rated at.
constexpr double kWideOpen = 0.95;
double pressure_behind(double open, double revs) {
    static const double kBreathes = past_plate(1.0) * past_pressure(kWideOpen) / kWideOpen;
    double low = 0.0, high = 1.0;
    for (int i = 0; i < 40; ++i) {
        const double half = (low + high) * 0.5;
        (past_plate(open) * past_pressure(half) > kBreathes * revs * half ? low : high) = half;
    }
    return low;
}

// An engine's torque goes about by that pressure. This is how much of the way
// it is from shut to wide open.
constexpr int kOpenings = 40, kRevSteps = 16;
constexpr double kLeastRevs = 0.1;
struct TorqueShares {
    std::array<std::array<double, kOpenings + 1>, kRevSteps + 1> share{};
    TorqueShares() {
        for (int r = 0; r <= kRevSteps; ++r) {
            const double revs = kLeastRevs + (1.0 - kLeastRevs) * r / kRevSteps;
            const double shut = pressure_behind(0.0, revs), full = pressure_behind(1.0, revs);
            for (int o = 0; o <= kOpenings; ++o) {
                share[static_cast<std::size_t>(r)][static_cast<std::size_t>(o)] =
                    (pressure_behind(static_cast<double>(o) / kOpenings, revs) - shut) / (full - shut);
            }
        }
    }
};
const TorqueShares kTorqueShares;

bool own_gears(const Chassis& car) { return car.manual() && !car.params().gearbox.manual_ratios.empty(); }

// Turns of the engine for one of the wheels, in the gear it's in.
double overall_ratio(const Chassis& car) {
    const vehicle::GearboxParams& box = car.params().gearbox;
    const int gear = car.sim().telemetry().gear;
    if (gear <= 0) {
        return gear < 0 ? box.reverse_ratio * box.final_drive : 0.0;
    }
    const bool own = own_gears(car);
    const std::vector<double>& ratios = own ? box.manual_ratios : box.forward_ratios;
    return ratios[std::min(static_cast<std::size_t>(gear), ratios.size()) - 1] * (own ? box.manual_final_drive : box.final_drive);
}

// The share of its torque that the driven wheels have the grip for now.
double held_share(const Chassis& car) {
    const vehicle::VehicleParams& p = car.params();
    const vehicle::VehicleTelemetry& now = car.sim().telemetry();
    if (now.gear == 0) {
        return 1.0;
    }
    const bool own = own_gears(car);
    const double ratio = overall_ratio(car);
    const vehicle::WheelOutput &left = wheel(car, vehicle::kRearLeft), &right = wheel(car, vehicle::kRearRight);
    const double coupled = (left.omega + right.omega) * 0.5 * ratio * 30.0 / kPi;
    const double most = vehicle::engine_torque(p.engine, now.engine_rpm) * (own ? 1.0 : vehicle::converter_multiplier(p.engine, coupled)) * ratio *
                        p.gearbox.efficiency * std::clamp(car.sim().modifiers().engine_power, 0.0, 1.0);
    // In the air it's about to come down again.
    const double load = std::max(left.suspension_force + right.suspension_force, p.tire.nominal_load * kAirborneLoad);
    return rear_grip(car).mu * load * p.wheel_radius / std::max(most, 1.0);
}

double ease_throttle(const Chassis& car, double limit, double wanted, double angle, double drift, double dt) {
    const double speed = std::max(std::abs(car.ground_speed()), 1.0);
    const Grip grip = rear_grip(car);
    const double way = car.sim().telemetry().gear < 0 ? -1.0 : 1.0;  // in reverse slip runs the other way
    const double left = way * wheel(car, vehicle::kRearLeft).slip_ratio, right = way * wheel(car, vehicle::kRearRight).slip_ratio;
    // Sliding round, the light inside wheel spins away by itself. The one with
    // the weight on it has to be kept going too, or the car stops.
    const double ratio = car.on_edges ? std::max(left, right) : mix(std::max(left, right), (left + right) * 0.5, drift * kBothDrive);
    const double cornering = speed > kCatchFrom ? std::clamp(std::abs(rear_slide(car)) / grip.angle, 0.0, 1.0) : 0.0;
    double allowed = std::max(grip.ratio * kDriveSlip * mix(1.0, kCorneringShare, cornering),
                                    mix(kFreeSpinStraight, kFreeSpinCornering, cornering) / speed);
    allowed = mix(allowed, mix(kDriftSpin, kDriftSpinWide, std::clamp((angle - wanted) / kWide, 0.0, 1.0)), drift);
    const double spare = 1.0 - std::max(ratio, 0.0) / allowed;
    const double eased = limit + std::clamp(spare * kEaseGain, -kEaseShut, kEaseOpen) * dt;
    if (car.on_edges) {
        return std::clamp(eased, kLeastThrottle, 1.0);
    }
    // These engines and gears have far more pull than there is grip. A foot
    // that knows that doesn't wait for the wheels to spin.
    const double held = held_share(car);
    return std::clamp(eased, std::min(kLeastThrottle, held * kLeastHeld), std::min(mix(held * kHeldOver, 1.0, drift), 1.0));
}

// How much of its best slip a pair of wheels brakes with. In a turn the inside
// one has next to no weight on it: what it does matters as little.
double braking_slip(const Chassis& car, int left) {
    double sum = 0.0, loads = 0.0;
    for (int i = left; i < left + 2; ++i) {
        const vehicle::WheelOutput& w = wheel(car, i);
        if (car.hits()[static_cast<std::size_t>(i)].hit) {
            sum += w.suspension_force * std::min(w.slip_ratio / wheel_grip(car, i).ratio, 0.0);
            loads += w.suspension_force;
        }
    }
    return loads > 0.0 ? -sum / loads : 0.0;
}

double ease_brake(const Chassis& car, double limit, double dt) {
    if (std::abs(car.ground_speed()) < kCatchFrom) {
        return std::min(limit + kEaseShut * dt, 1.0);
    }
    const double cornering = std::clamp(std::abs(rear_slide(car)) / rear_grip(car).angle, 0.0, 1.0);
    double spare = 1.0;
    if (!car.on_edges) {
        const double front = braking_slip(car, vehicle::kFrontLeft), rear = braking_slip(car, vehicle::kRearLeft);
        spare = 1.0 - std::max(front, rear / mix(1.0, kBrakeTurning, cornering)) / kBrakeSlipOurs;
        return std::clamp(limit + std::clamp(spare * kEaseGain, -kBrakeShut, kBrakeOpen) * dt, kLeastBrake, 1.0);
    }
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

// `brake`: how hard it brakes. The front tyres can't do both with all they have.
double limit_lock(const Chassis& car, double steer, double correction, double help, double brake) {
    const double speed = car.ground_speed();
    if (steer * correction > 0.0 || speed < kCatchFrom) {
        return steer;
    }
    const double side = sign(steer);
    const double best = std::max(wheel_grip(car, vehicle::kFrontLeft).angle, wheel_grip(car, vehicle::kFrontRight).angle) * limits(car).front *
                        (car.on_edges ? 1.0 : mix(1.0, kBrakeTurned, brake));
    const double slip = (wheel(car, vehicle::kFrontLeft).slip_angle + wheel(car, vehicle::kFrontRight).slip_angle) * 0.5 * side;
    double most = (car.sim().steering().angle() * side + best - slip) / everyday_lock(car);
    most = mix(1.0, std::clamp(most, car.on_edges ? 0.0 : -brake, 1.0), from_catch_speed(speed) * help);
    return side * std::min(std::abs(steer), most);
}

// A bent wheel pulls by a share of the rack, and was tuned on one that turns
// less the faster the car goes. This is what's too much of it.
double bent(const Chassis& car, double lock) { return car.sim().modifiers().steer_offset * (1.0 - lock); }

// Where the front wheels have to point to roll along with the car, + = right.
double way_ahead(const Chassis& car) {
    return car.sim().steering().angle() - (wheel(car, vehicle::kFrontLeft).slip_angle + wheel(car, vehicle::kFrontRight).slip_angle) * 0.5;
}

// rad at the front wheels with the wheel hard over and no slide to catch: what
// the bend that this speed and grip allow needs, with the front tyres at their
// best. It goes by the speed alone, so the tail coming out changes nothing.
double corner_lock(const Chassis& car) {
    const double speed = std::max(std::abs(car.ground_speed()), 1.0);
    const Grip left = wheel_grip(car, vehicle::kFrontLeft), right = wheel_grip(car, vehicle::kFrontRight);
    const Grip& best = left.mu > right.mu ? left : right;
    return std::min(car.params().wheelbase * best.mu * kGravity / (speed * speed) + best.angle, everyday_lock(car));
}

// 1, or less of the pedal once the driven wheels run away.
double spin_share(const Chassis& car, double pedal) {
    const double road = std::abs(car.ground_speed());
    const double driven = std::abs(wheel(car, vehicle::kRearLeft).omega + wheel(car, vehicle::kRearRight).omega) * 0.5 * car.params().wheel_radius;
    return std::clamp(1.0 - (driven - road - kSpinShare * pedal * std::max(road, kSpinAtLeast)) / kSpinFades, 0.0, 1.0);
}

}  // namespace

// rad at the front wheels, + = right.
double DrivingAids::hands_on(const Chassis& car, double wanted, double dt) {
    const double speed = car.ground_speed();
    const bool stands = car.hits()[vehicle::kRearLeft].hit && car.hits()[vehicle::kRearRight].hit;
    const double slide = stands && speed > kTrailSlow ? -rear_slide(car) : 0.0;  // + = the tail goes right
    const double out = std::abs(slide), full = car.sim().steering().max_angle_at(speed);
    const bool into = wanted * slide > 0.0;
    double lock = corner_lock(car);
    if (into) {
        lock = std::max(lock, std::min(out + kCounterMargin * std::min(out / kCounterFrom, 1.0), full));
    }
    const bool steered = car.hits()[vehicle::kFrontLeft].hit && car.hits()[vehicle::kFrontRight].hit;
    const double loose = !steered ? 0.0 : (1.0 - std::clamp(std::abs(wanted) / kHandsOff, 0.0, 1.0)) *
                         std::clamp((out - kTrailFrom) / (kTrailFull - kTrailFrom), 0.0, 1.0) *
                         std::clamp((speed - kTrailSlow) / (kTrailFast - kTrailSlow), 0.0, 1.0);
    const double trailing = std::clamp(way_ahead(car) * kCasterShare, -full, full);
    const double target = mix(wanted * lock, trailing, loose);
    const bool countering = into && out > kCounterFrom;
    const bool centring = std::abs(target) < std::abs(hands_) && target * hands_ >= 0.0;
    double rate = std::min((countering ? kCounterRate : centring ? kReturnRate : kTurnRate) * lock, kHandSpeed);
    if (loose > 0.0) {
        rate = std::max(rate, kCasterSpeed * loose);
    } else if (countering && (trailing - hands_) * wanted > 0.0) {
        rate = kCasterSpeed;
    }
    hands_ += std::clamp(target - hands_, -rate * dt, rate * dt);
    return hands_;
}

double DrivingAids::pedal_curve(double pedal, double grip) {
    const double linear = mix(kPedalLinearNoGrip, kPedalLinearTarmac, std::clamp(grip / kTarmacGrip, 0.0, 1.0));
    return pedal * (linear + (1.0 - linear) * pedal);
}

double DrivingAids::stick(double pushed, const Chassis& car) {
    const double speed = car.ground_speed();
    if (speed < 1.0) {
        return pushed;
    }
    const Grip left = wheel_grip(car, vehicle::kFrontLeft), right = wheel_grip(car, vehicle::kFrontRight);
    const Grip& best = left.mu > right.mu ? left : right;
    const double enough = car.params().wheelbase * best.mu * kGravity / (speed * speed) + best.angle * kStickSlip;
    // Sliding round it says how far, and then all of its way counts.
    const double sliding = std::clamp((std::abs(rear_slide(car)) / rear_grip(car).angle - kStickFrom) / (kStickFull - kStickFrom), 0.0, 1.0);
    const double usable = mix(std::min(enough / everyday_lock(car), 1.0), 1.0, sliding);
    return pushed * mix(std::pow(std::abs(pushed), kStickEnd), 1.0, usable);
}

double DrivingAids::torque_share(double opened, double revs) {
    const double o = std::clamp(opened, 0.0, 1.0) * kOpenings;
    const double r = std::clamp((revs - kLeastRevs) / (1.0 - kLeastRevs), 0.0, 1.0) * kRevSteps;
    const auto o0 = static_cast<std::size_t>(std::min(o, kOpenings - 1.0)), r0 = static_cast<std::size_t>(std::min(r, kRevSteps - 1.0));
    const auto at = [&](std::size_t row) {
        return mix(kTorqueShares.share[row][o0], kTorqueShares.share[row][o0 + 1], o - static_cast<double>(o0));
    };
    return mix(at(r0), at(r0 + 1), r - static_cast<double>(r0));
}

namespace {

// What a foot on the pedal gets out of the engine. On asphalt the pedal is the
// throttle plate. The less grip there is the gentler the foot; what the plate
// does with that comes on top, once.
double pulls(const Chassis& car, double pedal) {
    const double grip = rear_grip(car).mu;
    if (car.on_edges) {
        return DrivingAids::pedal_curve(pedal, grip);
    }
    const double linear = mix(kPedalLinearNoGrip, 1.0, std::clamp(grip / kTarmacGrip, 0.0, 1.0));
    return DrivingAids::torque_share(pedal * (linear + (1.0 - linear) * pedal), car.sim().telemetry().engine_rpm / car.params().engine.redline_rpm);
}

}  // namespace

vehicle::DriverInput DrivingAids::update(const Chassis& car, const BodyState& body, const vehicle::DriverInput& pedals,
                                         double dt, Help help) {
    const vehicle::DriverInput raw = car.on_edges ? pedals : without_resting(pedals);
    vehicle::DriverInput out = raw;
    const double full = car.sim().steering().max_angle_at(car.ground_speed());
    const double lock = everyday_lock(car) / full;  // of the whole rack
    // In reverse the pedals swap over and slip runs the other way.
    if (car.sim().telemetry().gear < 0) {
        throttle_limit_ = car.on_edges || help == Help::Off ? 1.0 : ease_throttle(car, throttle_limit_, kAngle, 0.0, 0.0, dt);
        brake_limit_ = 1.0;
        wheel_ = raw.steer;
        hands_ = raw.steer * lock * full;
        help_ = raw.handbrake ? 0.0 : std::min(help_ + dt / kHandbrakeFade, 1.0);
        drift_ = 0.0;
        out.steer = raw.steer * lock - (car.on_edges ? 0.0 : bent(car, lock));
        const bool automatic = raw.gear == vehicle::kAutomatic;
        if (!car.on_edges && (!automatic || raw.brake > raw.throttle)) {
            double& pedal = automatic ? out.brake : out.throttle;
            pedal = std::min(pulls(car, pedal), throttle_limit_);
        }
        return out;
    }
    if (help != Help::Full) {
        drift_ = 0.0;
        out.steer = std::clamp(hands_on(car, raw.steer, dt) / full, -1.0, 1.0) - bent(car, lock);
        out.throttle = pulls(car, raw.throttle);
        brake_limit_ = help == Help::Off ? 1.0 : ease_brake(car, brake_limit_, dt);
        if (help == Help::Pedals) {
            out.throttle *= spin_share(car, raw.throttle);
            out.brake = std::min(raw.brake, brake_limit_);
        }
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
    out.throttle = std::min(pulls(car, raw.throttle), mix(1.0, throttle_limit_, help_));
    out.brake = std::min(raw.brake, brake_limit_);
    const double correction = slide_correction(car, body, slide + slide_rate_ * kLookAhead);
    wheel_ = turn_wheel(car, wheel_, raw.steer, correction, dt);
    double steer = std::clamp((limit_lock(car, wheel_, correction, help_, raw.brake) + correction * help_) * lock, -1.0, 1.0);
    if (drift_ > 0.0 && angle > kDriftGone) {
        const double push = std::clamp(kDriftBite + (wanted_ - angle) * kAnglePull - widening * kAngleDamping, -1.0, 1.0);
        const double peak = std::max(wheel_grip(car, vehicle::kFrontLeft).angle, wheel_grip(car, vehicle::kFrontRight).angle);
        steer = mix(steer, std::clamp((way_ahead(car) + push * side * peak) / full, -1.0, 1.0), drift_);
    }
    if (!car.on_edges) {
        // Let go of, the wheel turns towards where the car is going, as caster
        // has it do, and the tail falls in line behind. Not with wheels in the air.
        const bool stands = std::all_of(car.hits().begin(), car.hits().end(), [](const WheelHit& each) { return each.hit; });
        const double let_go = !stands ? 0.0 : std::clamp(1.0 - std::abs(raw.steer) / kLetGo, 0.0, 1.0) * std::clamp((std::abs(slide) / rear_grip(car).angle - kLineFrom) / (1.0 - kLineFrom), 0.0, 1.0);
        const double eased = mix(steer, std::clamp(way_ahead(car) * kCaster / full, -1.0, 1.0), let_go * from_catch_speed(car.ground_speed()) * help_ * (1.0 - drift_));
        steer = side > 0.0 ? std::min(steer, eased) : std::max(steer, eased);
        steer -= bent(car, lock);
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
