// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

#include "dh/vehicle/surface.hpp"

// The sets of tyres a car can run on. What each does on each kind of ground,
// and how water floats it, follows Jim Smith's Demolition Hill (surface.cpp and
// tires.gd, github.com/benzmac16v/demolition-hill, GPL-3.0-or-later); his
// docs/VEHICLE_PHYSICS.md says which figures are measured and which estimated.
namespace dh::port {

// All-terrains are what every car comes on, and what everything else in the
// game was tuned with: they change nothing.
enum class Tyres : int { AllTerrain, Dirt, Mud, Slicks, Rain, Snow, Count };
constexpr int kTyreSets = static_cast<int>(Tyres::Count);

struct TyreSet {
    const char* name;
    const char* about;
    int price;  // $ in career mode, for four
};
const TyreSet& tyre_set(Tyres tyres);

// `grip` as those tyres have it on ground that's all `surface`.
vehicle::SurfaceGrip on_tyres(Tyres tyres, int surface, vehicle::SurfaceGrip grip);

// The same with water on it.
vehicle::SurfaceGrip on_wet_asphalt(Tyres tyres, vehicle::SurfaceGrip grip);

// 0..1 of standing water, as TrackGround has it.
double water_depth(double wetness);  // mm
// Share of an all-terrain's hold on wet asphalt that's left when driving
// through it at `speed` (m/s): the tread has to clear the water in time.
double floating(Tyres tyres, double wetness, double speed);

// Grip where the cars run, against the all-terrains': 1.1 is a tenth more.
double tyre_gain(Tyres tyres, vehicle::Paving paving, bool raining);
Tyres best_tyres(vehicle::Paving paving, bool raining);

// What so many bots turn up on: about `right` (0..1) of them on the best set
// for it, the rest on all-terrains.
constexpr double kRightTyres = 0.5;
std::vector<Tyres> crowd_tyres(int bots, double right, vehicle::Paving paving, bool raining, std::uint32_t seed);

}  // namespace dh::port
