// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dh/damage/damage_model.hpp"
#include "dh/vehicle/surface.hpp"
#include "dh/vehicle/vehicle_sim.hpp"

namespace dh::port {

// When and in what weather a round is held, and what that means for whoever
// drives in it. The same choices as game/scripts/track/conditions.gd in the
// Godot game's later versions.
enum class Daytime : int { Night, Afternoon, Sunset, Morning, Count };
enum class Weather : int { Clear, Rain, Fog, Count };

// Where it's wet. On the snow track it falls as more snow.
bool rains(Weather weather, vehicle::Paving paving);
// 0..1 of the fair's own lamps that are on.
double lamplight(Daytime time, Weather weather);
// Everybody has their headlights on.
bool headlights_on(Daytime time, Weather weather);

// A car's two headlamps, 0..1 each. The left one goes first as the nose is
// smashed in, then the other, and both with the engine.
struct Headlamps {
    double left = 1.0, right = 1.0;
    bool operator==(const Headlamps&) const = default;
};
Headlamps headlamps_left(double nose_health, bool alive);
// The same behind: a pair goes with the tail.
inline Headlamps tail_lamps_left(double tail_health, bool alive) { return headlamps_left(tail_health, alive); }
// Whether the brake lights are on. `pedals`: as the car gets them, `gear`: what
// it's in. An automatic backs up with the brake and stops with the throttle.
bool braking(const vehicle::DriverInput& pedals, int gear);

}  // namespace dh::port
