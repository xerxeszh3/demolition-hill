// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <initializer_list>

#include "dh/port/vec.hpp"
#include "dh/vehicle/vehicle_sim.hpp"

namespace dh::port {

enum class BodyStyle : int { Sedan, Coupe, Wagon, Hatch, Van, Muscle, Count };

// A box a car collides as, in the body's space.
struct ColliderBox {
    Vec3 center;
    Vec3 size;
};
// The two that every derby car has.
constexpr ColliderBox kLowerBox{{0.0, 0.0, 0.0}, {2.0, 0.7, 5.4}};
constexpr ColliderBox kCabinBox{{0.0, 0.65, 0.3}, {1.8, 0.6, 2.6}};

// How a mod's car is stretched from the one of ours that it's made from. Along
// the car the wheel arches stay round, wherever the axles are.
struct BodyFit {
    static constexpr int kKnots = 6;

    bool stretched = false;
    double wide = 1.0;
    double high = 1.0;  // of what's above the belt line
    double wheel = 1.0, tread = 1.0;  // how big round its wheels are, and how wide
    double from[kKnots] = {-2.72, -1.92, -1.08, 1.08, 1.92, 2.72};  // m along ours
    double to[kKnots] = {-2.72, -1.92, -1.08, 1.08, 1.92, 2.72};    // ... and along this one

    Vec3 at(const Vec3& ours) const;  // where that point of our car is now
};
constexpr double kBeltLine = 0.33;  // m

// What's bolted on it: for each Mount the number of a Gear, or -1 (dh/port/gear.hpp).
constexpr int kMounts = 6;
using GearSet = std::array<int, kMounts>;
constexpr GearSet kNoGear{-1, -1, -1, -1, -1, -1};

// What a body style weighs and what goes with that (game/scripts/vehicle/car_specs.gd).
struct CarSetup {
    const char* name = "";
    const char* body = "";      // whose parts it's put together from
    BodyFit fit;
    int built_on = 0;           // BodyStyle
    GearSet gear = kNoGear;
    double mass = 1900.0;       // kg
    Vec3 center_of_mass;        // from the body's origin, m
    ColliderBox lower = kLowerBox;
    ColliderBox cabin = kCabinBox;
    // About the centre of mass in the body's axes, kg*m^2. The boxes
    // filled evenly; yz is there because the cabin sits high and to the rear.
    double inertia_xx = 0.0;  // pitch
    double inertia_yy = 0.0;  // yaw
    double inertia_zz = 0.0;  // roll
    double inertia_yz = 0.0;
    double fragility = 1.0;     // multiplies a hit before it becomes damage
    bool indestructible = false;
    vehicle::VehicleParams params;
    double mount_height = -0.1;  // see Chassis
    double axle_offset = 0.0;

    void set_inertia(std::initializer_list<ColliderBox> boxes);
    // How fast a torque speeds up its spin, in world space: rad/s^2.
    Vec3 turned_by(const Pose& pose, const Vec3& torque) const;
};
constexpr double kBodyFriction = 0.45;
constexpr double kBodyBounce = 0.08;

// What's left inside the crushable metal, that the others hit as a solid thing.
ColliderBox core_of(const CarSetup& car);
// Whether its wheels are big enough to go over other cars (climb.hpp).
constexpr double kBigWheel = 0.5;  // m, radius
bool climbs(const CarSetup& car);
ColliderBox core_cabin_of(const CarSetup& car);

// From flat ground to the body's origin, with a little to drop.
double ride_height(const CarSetup& car);
constexpr double kRideHeight = 0.72;  // of ours, m

// Unknown styles get the sedan. Beyond ours are the mods' (dh/port/mods.hpp).
CarSetup car_setup(BodyStyle style);

// The same car on the Godot game's springs. Goes with Chassis::on_edges.
CarSetup godot_setup(BodyStyle style);

}  // namespace dh::port
