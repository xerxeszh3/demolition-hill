// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dh/port/car_specs.hpp"
#include "dh/port/vec.hpp"

namespace dh::port {

// What a car does to a piece that lies about when it drives into it. The car
// feels nothing of it: a bumper has 8 kg, which is half a percent of a car.
struct Kick {
    bool hit = false;
    Vec3 velocity, spin;  // of the piece from now on, m/s and rad/s
};
// Both as they are now, `dt` after they were last looked at, so that nothing's
// missed however fast it goes. A piece that was inside the car's outline
// already, like one that has just come off it, is left alone.
Kick kicked(const CarSetup& car, const Pose& pose, const Vec3& velocity, const Vec3& piece, const Vec3& piece_velocity, double dt);

}  // namespace dh::port
