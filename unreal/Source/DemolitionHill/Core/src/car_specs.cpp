// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/car_specs.hpp"

#include <algorithm>

#include "dh/port/mods.hpp"

namespace dh::port {
namespace {

constexpr double kStandardMass = 1900.0;

// Against the Godot game's, whose cars are held up by the edges of their
// tyres. Without that prop they lean some 4 degrees per g, like the big soft
// sedans they are, and most of the anti-roll sits at the back to keep the
// tail as lively as it was.
constexpr double kSpring = 0.8, kDamper = 0.9, kFrontRoll = 0.7, kRearRoll = 1.6;

// The front wheels can turn as far as this at any speed, and quickly: that's
// what it takes to catch a slide. How much of it the wheel uses is up to
// DrivingAids.
constexpr double kFullLock = 0.75, kLockRate = 3.0;  // rad, fractions of it per second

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

// With the automatic's gears first would do for the whole track. On this axle
// it's good for 50 km/h, second for 72 and third for 102, and a lap shifted
// well takes about as long as one with the automatic.
constexpr double kManualAxle = 4.6;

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
    p.steering = {kFullLock, kLockRate, kLockRate, 1e6, p.steering.ackermann};
    p.gearbox.manual_ratios = {2.78, 1.93, 1.36, 1.0};
    p.gearbox.manual_final_drive = kManualAxle;
    return car;
}

}  // namespace dh::port
