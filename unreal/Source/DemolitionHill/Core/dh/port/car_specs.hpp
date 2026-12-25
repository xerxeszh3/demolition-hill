// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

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

// What a body style weighs and what goes with that (game/scripts/vehicle/car_specs.gd).
struct CarSetup {
    const char* name = "";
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

// Unknown styles get the sedan.
CarSetup car_setup(BodyStyle style);

// The same car on the Godot game's springs. Goes with Chassis::on_edges.
CarSetup godot_setup(BodyStyle style);

}  // namespace dh::port
