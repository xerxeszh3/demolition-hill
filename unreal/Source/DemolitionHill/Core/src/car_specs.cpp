// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/car_specs.hpp"

#include <algorithm>

#include "dh/port/mods.hpp"

namespace dh::port {
namespace {

constexpr double kStandardMass = 1900.0;

// Against the Godot game's, whose cars are held up by the edges of their
// tyres. Without that prop they lean some 4 degrees per g, like the big soft
// sedans they are, and nearly all of the anti-roll sits at the front, where cars
// like these had their only bar. With as much of it at the back, and nobody to
// catch slides, turning the wheel at speed was enough to spin them.
constexpr double kSpring = 0.8, kDamper = 0.9, kFrontRoll = 1.6, kRearRoll = 0.7;

// Every maker had them push wide at the limit, by soft bushings and by how the
// front wheels lean out in a bend. We have neither, so this stands for both. How
// much is our own estimate: the least that keeps a steady turn from spinning.
constexpr double kFrontGrip = 0.97;

// The front wheels can turn as far as this at any speed, and quickly: that's
// what it takes to catch a slide. How much of it the wheel uses is up to
// DrivingAids.
constexpr double kFullLock = 0.75, kLockRate = 3.0;  // rad, fractions of it per second

constexpr double kBrakeGrip = 0.6;

struct Spec {
    const char* name;
    double mass, power, grip, nose, height;
};
constexpr Spec kSpecs[] = {
    {"Sedan", 1900.0, 1.00, 1.00, 0.52, -0.15}, {"Coupe", 1700.0, 0.98, 1.01, 0.53, -0.17},
    {"Wagon", 2150.0, 0.95, 0.98, 0.48, -0.13}, {"Hatch", 1350.0, 0.80, 1.03, 0.54, -0.15},
    {"Van", 2400.0, 1.02, 0.95, 0.51, -0.04},   {"Muscle", 1780.0, 1.35, 1.04, 0.55, -0.19},
};

}  // namespace

Vec3 BodyFit::at(const Vec3& ours) const {
    if (!stretched) {
        return ours;
    }
    int i = 1;
    while (i < kKnots - 1 && ours.z > from[i]) {
        ++i;
    }
    const double along = to[i - 1] + (ours.z - from[i - 1]) * (to[i] - to[i - 1]) / (from[i] - from[i - 1]);
    return {ours.x * wide, ours.y > kBeltLine ? kBeltLine + (ours.y - kBeltLine) * high : ours.y, along};
}

bool climbs(const CarSetup& car) { return !car.indestructible && car.params.wheel_radius >= kBigWheel; }

// Our cars' is 1.6 m wide and 4.2 long. A wide car's is as wide as its wheels
// stand, or they'd end up inside a wall. One on big wheels gets to others with
// those first, or it would never climb them.
ColliderBox core_of(const CarSetup& car) {
    const double wide = car.lower.size.x;
    ColliderBox core = car.lower;
    core.size.x = std::max(std::max(wide - 0.4, std::min(car.params.track_width, wide - 0.1)), 0.6);
    core.size.z = std::max(car.lower.size.z - 1.2, 1.0);
    if (climbs(car)) {
        core.size.z = std::min(core.size.z, car.params.wheelbase + car.params.wheel_radius * 0.8);
        const double top = core.center.y + core.size.y * 0.5;
        core.size.y *= 0.6;
        core.center.y = top - core.size.y * 0.5;
    }
    return core;
}

double ride_height(const CarSetup& car) {
    if (!car.fit.stretched) {
        return kRideHeight;
    }
    const vehicle::SuspensionParams& legs = car.params.suspension;
    const double sinks = std::min(car.mass * kGravity / 4.0 / legs.spring_rate, legs.travel);
    return car.params.wheel_radius + legs.rest_length - sinks - car.mount_height + 0.03;
}

ColliderBox core_cabin_of(const CarSetup& car) {
    ColliderBox core = car.cabin;
    core.size.x = std::min(core_of(car).size.x, car.cabin.size.x);
    return core;
}

void CarSetup::set_inertia(std::initializer_list<ColliderBox> boxes) {
    const auto volume = [](const ColliderBox& b) { return b.size.x * b.size.y * b.size.z; };
    double total = 0.0;
    for (const ColliderBox& box : boxes) {
        total += volume(box);
    }
    inertia_xx = inertia_yy = inertia_zz = inertia_yz = 0.0;
    for (const ColliderBox& box : boxes) {
        const double m = mass * volume(box) / total;
        const Vec3 s = box.size;
        const Vec3 d = box.center - center_of_mass;
        inertia_xx += m * ((s.y * s.y + s.z * s.z) / 12.0 + d.y * d.y + d.z * d.z);
        inertia_yy += m * ((s.x * s.x + s.z * s.z) / 12.0 + d.x * d.x + d.z * d.z);
        inertia_zz += m * ((s.x * s.x + s.y * s.y) / 12.0 + d.x * d.x + d.y * d.y);
        inertia_yz -= m * d.y * d.z;
    }
}

Vec3 CarSetup::turned_by(const Pose& pose, const Vec3& torque) const {
    const Vec3 t = pose.to_local_direction(torque);
    const double det = inertia_yy * inertia_zz - inertia_yz * inertia_yz;
    return pose.turn({t.x / inertia_xx, (inertia_zz * t.y - inertia_yz * t.z) / det, (inertia_yy * t.z - inertia_yz * t.y) / det});
}

// The engines. What's published of each is two points: the most torque and the
// most power, and at what revs. The curve between and around them is our own
// fit: a parabola with its top at the first that goes through the second,
// held up at the bottom end. Nobody measured it.
//
// The big sedans, the coupe, the wagon and the van: a 5.8 l (355 cu in) V8
// with a stock cam, a two-barrel carburettor and headers, on a dyno: 364 lb-ft
// at 3000/min and 246 hp at 4500 (speedmaster79.com).
// The muscle car: a 6.5 l (396 cu in) V8, 410 lb-ft at 3200/min and 325 hp at
// 4800, as its maker rated it (chevellestuff.net).
// The hatch: the shape of a 2.3 l four's, 120 lb-ft at 3000/min and 89 hp at
// 4800 (ultimatespecs.com). With no more than that it would only be in the
// way, so its top is as high as the V8's; kSpecs has it at 0.8 of that.
constexpr double kPoundFeet = 1.3558179, kHorsepowerRevs = 5252.0;
constexpr double kLeastTorque = 0.55;    // of the most, however slow it turns
constexpr double kPastMostPower = 500.0;  // 1/min from there to the redline
constexpr double kShiftsBefore = 400.0;   // 1/min short of it the automatic shifts, flat out

struct Rated {
    double torque, at;       // lb-ft, 1/min
    double power, power_at;  // hp, 1/min
    double scale;
};
constexpr Rated kV8{364.0, 3000.0, 246.0, 4500.0, 1.0};
constexpr Rated kBigV8{410.0, 3200.0, 325.0, 4800.0, 1.0};
constexpr Rated kFour{120.0, 3000.0, 89.0, 4800.0, 364.0 / 120.0};

void fit_engine(vehicle::VehicleParams& p, const Rated& rated) {
    const double top = rated.torque, then = rated.power * kHorsepowerRevs / rated.power_at;
    p.engine.redline_rpm = rated.power_at + kPastMostPower;
    p.engine.torque_curve.clear();
    for (double revs = p.engine.idle_rpm; revs < p.engine.redline_rpm + 50.0; revs += 100.0) {
        const double off = (revs - rated.at) / (rated.power_at - rated.at);
        const double fitted = top - (top - then) * off * off;
        p.engine.torque_curve.push_back({revs, std::max(fitted, top * kLeastTorque) * rated.scale * kPoundFeet});
    }
    p.gearbox.upshift_rpm = p.engine.redline_rpm - kShiftsBefore;
}

// The gears of two boxes that went behind engines like these, from published
// lists of ratios: a TH350 automatic (gearstar.com, curbsideclassic.com) and
// the widest of the Saginaw four-speeds, the one with 3.50 for first. Both turn
// the same axle. A Muncie M20's 2.52, 1.88 and 1.46 have first do for a whole
// lap of the short tracks, and then nobody needs to shift.
constexpr double kAxle = 3.73;

CarSetup godot_setup(BodyStyle style) {
    const int index = static_cast<int>(style);
    const Spec& spec = kSpecs[index >= 0 && index < static_cast<int>(BodyStyle::Count) ? index : 0];
    const double share = spec.mass / kStandardMass;
    CarSetup car;
    car.name = car.body = spec.name;
    car.built_on = static_cast<int>(&spec - kSpecs);
    car.mass = spec.mass;
    car.center_of_mass = {0.0, spec.height, (0.5 - spec.nose) * car.params.wheelbase};
    car.set_inertia({car.lower, car.cabin});
    car.fragility = std::clamp(1.0 / share, 0.7, 1.4);
    vehicle::VehicleParams& p = car.params;
    p.suspension.spring_rate *= share;
    p.suspension.bump_damping *= share;
    p.suspension.rebound_damping *= share;
    p.front_anti_roll *= share;
    p.rear_anti_roll *= share;
    p.max_brake_torque_front *= share;
    p.max_brake_torque_rear *= share;
    p.handbrake_torque *= share;
    p.engine.torque_scale *= spec.power;
    p.grip_scale *= spec.grip;
    return car;
}

CarSetup car_setup(BodyStyle style) {
    if (const ModCar* mod = mod_car(static_cast<int>(style))) {
        CarSetup its = mod->setup;
        its.name = mod->name.c_str();
        return its;
    }
    CarSetup car = godot_setup(style);
    vehicle::VehicleParams& p = car.params;
    p.suspension.spring_rate *= kSpring;
    p.suspension.bump_damping *= kDamper;
    p.suspension.rebound_damping *= kDamper;
    p.front_anti_roll *= kFrontRoll;
    p.rear_anti_roll *= kRearRoll;
    p.front_grip = kFrontGrip;
    // How the brakes are shared out goes by where a car's weight is, or the back
    // wheels of one with a heavy nose lock long before the front ones do. In all
    // of them both ends give in together where there's this much grip.
    const double brakes = p.max_brake_torque_front + p.max_brake_torque_rear;
    const double height = kRideHeight + car.center_of_mass.y;
    const double front = 0.5 - car.center_of_mass.z / p.wheelbase + kBrakeGrip * height / p.wheelbase;
    p.max_brake_torque_front = brakes * front;
    p.max_brake_torque_rear = brakes * (1.0 - front);
    p.steering = {kFullLock, kLockRate, kLockRate, 1e6, p.steering.ackermann};
    const bool muscle = car.built_on == static_cast<int>(BodyStyle::Muscle);
    if (muscle) {
        p.engine.torque_scale = 1.0;  // it has an engine of its own for that
    }
    fit_engine(p, muscle ? kBigV8 : car.built_on == static_cast<int>(BodyStyle::Hatch) ? kFour : kV8);
    p.engine.converter_multiplier = 2.1;
    p.engine.clutch_rpm = p.engine.stall_rpm;  // nobody lets a clutch in any lower who is in a hurry
    p.gearbox.forward_ratios = {2.52, 1.52, 1.0};
    p.gearbox.reverse_ratio = 2.07;
    // At 2400 a light foot had it change up and straight down again.
    p.gearbox.light_throttle_upshift_rpm = 3000.0;
    p.gearbox.manual_ratios = {3.50, 2.46, 1.65, 1.0};
    // Off the throttle the engine holds the back wheels as hard as it did on
    // the Godot game's axle: any harder and the tail comes round.
    p.engine.engine_brake_torque *= p.gearbox.final_drive / kAxle;
    p.gearbox.final_drive = p.gearbox.manual_final_drive = kAxle;
    // The clutch takes it whichever way the car rolls. When reverse may go in
    // is up to Chassis.
    p.gearbox.manual_direction_speed = 1e9;
    return car;
}

}  // namespace dh::port
