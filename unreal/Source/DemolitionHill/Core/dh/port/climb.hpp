// SPDX-License-Identifier: GPL-3.0-or-later
// Big wheels on other cars. Metal against metal is dh::port::Crashes' business;
// a wheel that's taller than a bumper gets hold of it instead, climbs up and
// flattens what's underneath, as a monster truck does.
#pragma once

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/crash.hpp"

namespace dh::port {

// The outside of a car from above, for a wheel to stand on: how high it is at
// `x`, `z` in its own space. False beside it. With its sides and ends sloping,
// as the metal gives way there.
bool height_of(const CrashBody& car, double x, double z, double& height);

// Lets a wheel down its travel onto that car. Like Chassis::land. `deep`: how
// much further up it should be, m, where its travel isn't enough.
WheelHit land_on_car(const Chassis& chassis, const CarSetup& setup, int wheel, const Pose& pose, const CrashBody& other, double& deep);

// What climbing costs besides the spring's push: the way up is steep, so it
// also pushes the wheel back and the car underneath away. N, on wheel `wheel`
// of that chassis, after its step.
Vec3 held_back(const Chassis& chassis, int wheel, const WheelHit& hit, const Vec3& up);

}  // namespace dh::port
