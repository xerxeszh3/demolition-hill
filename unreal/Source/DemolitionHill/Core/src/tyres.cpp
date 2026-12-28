// SPDX-License-Identifier: GPL-3.0-or-later
// After Jim Smith's surface.cpp; see the header.
#include "dh/port/tyres.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace dh::port {
namespace {

using vehicle::Paving;
using vehicle::Surface;
using vehicle::SurfaceGrip;

constexpr TyreSet kSets[kTyreSets] = {
    {"All-terrains", "They came with the car. Never the best, never hopeless.", 0},
    {"Dirt tyres", "Square blocks with sharp edges that bite into packed clay.", 180},
    {"Mud tyres", "Tall lugs that dig in when it's wet. Vague and slow on asphalt.", 220},
    {"Slicks", "Soft, smooth and stiff. Unbeatable on dry asphalt, helpless on anything wet or loose.", 350},
    {"Rain tyres", "Deep grooves that clear the water, so they hold on while the others float.", 280},
    {"Snow tyres", "Studded. They bite into snow, and into ice even more, and skate on asphalt.", 320},
};

struct Change {
    double mu = 1.0;
    double bite = 1.0;  // how soon it answers the wheel
    double sliding = 1.0;
    double plow = 1.0;
    double rolling = 1.0;
};

// The columns of Changes.
enum Ground : int { kPacked, kLoose, kMud, kGrass, kSnow, kDrift, kIce, kConcrete, kAsphalt, kWetAsphalt, kGrounds };

using Changes = std::array<std::array<Change, kGrounds>, kTyreSets>;
constexpr Changes kChanges = {{
    {},
    // Dirt: square grooved blocks, which clog in mud.
    {{{1.10, 1.15, 1.02, 1.2, 1.0}, {1.08, 1.15, 1.02, 1.2, 1.0}, {0.95, 1.00, 1.0, 1.1, 1.05}, {1.05, 1.10, 1.02, 1.2, 1.0}, {0.90, 0.95, 1.0, 1.1, 1.0},
      {0.98, 1.00, 1.0, 1.1, 1.0}, {0.85, 0.95, 1.0, 1.0, 1.0}, {0.95, 0.95, 1.0, 1.0, 1.1}, {0.95, 0.95, 1.0, 1.0, 1.1}, {0.90, 0.95, 1.0, 1.0, 1.1}}},
    // Mud: tall lugs with wide gaps that clean themselves.
    {{{0.97, 0.90, 1.03, 1.4, 1.15}, {1.03, 1.05, 1.03, 1.6, 1.0}, {1.45, 1.35, 1.06, 1.6, 0.85}, {1.20, 1.10, 1.04, 1.6, 1.0}, {0.97, 0.90, 1.0, 1.4, 1.1},
      {1.15, 1.15, 1.02, 1.6, 0.9}, {0.85, 0.85, 1.0, 1.0, 1.1}, {0.92, 0.75, 1.03, 1.0, 1.35}, {0.92, 0.75, 1.03, 1.0, 1.35}, {0.86, 0.75, 1.0, 1.0, 1.35}}},
    // Slicks: soft, stiff and smooth, with nothing to cut in with.
    {{{0.90, 0.95, 0.97, 0.6, 1.0}, {0.82, 0.80, 0.97, 0.5, 1.1}, {0.55, 0.60, 0.92, 0.5, 1.15}, {0.70, 0.75, 0.92, 0.5, 1.0}, {0.52, 0.70, 0.95, 0.5, 1.0},
      {0.50, 0.60, 0.95, 0.5, 1.1}, {0.70, 0.90, 0.95, 1.0, 1.0}, {1.18, 1.25, 0.95, 1.0, 0.95}, {1.18, 1.25, 0.95, 1.0, 0.95}, {0.71, 1.10, 0.90, 1.0, 1.0}}},
    // Rain: soft and deeply grooved.
    {{{0.96, 0.92, 1.0, 0.9, 1.05}, {0.93, 0.90, 1.0, 0.8, 1.05}, {0.90, 0.90, 1.0, 0.8, 1.05}, {0.95, 0.90, 1.0, 0.8, 1.05}, {0.85, 0.90, 1.0, 0.8, 1.0},
      {0.82, 0.90, 1.0, 0.8, 1.0}, {0.95, 0.95, 1.0, 1.0, 1.0}, {0.95, 0.85, 1.0, 1.0, 1.1}, {0.95, 0.85, 1.0, 1.0, 1.1}, {1.15, 1.00, 1.06, 1.0, 1.05}}},
    // Snow: soft, finely cut and studded.
    {{{0.95, 0.90, 1.0, 1.1, 1.1}, {1.00, 1.00, 1.0, 1.2, 1.0}, {1.10, 1.05, 1.02, 1.2, 1.0}, {1.05, 1.00, 1.0, 1.2, 1.0}, {1.18, 1.20, 1.03, 1.2, 1.0},
      {1.22, 1.20, 1.02, 1.3, 0.95}, {1.60, 1.40, 1.08, 1.0, 1.05}, {0.80, 0.80, 0.97, 1.0, 1.15}, {0.90, 0.80, 0.98, 1.0, 1.15}, {0.93, 0.80, 1.0, 1.0, 1.15}}},
}};

// The speed at which half the grip is gone on a millimetre of water: 55, 51,
// 61, 36, 71 and 57 mph, kept in km/h.
constexpr double kFloatsAt[kTyreSets] = {88.0, 82.0, 98.0, 58.0, 115.0, 92.0};

// What the cars run on, by Paving, dry and in the rain: shares of what's
// packed, loose and slick, or for asphalt how wet it is and how much of it.
// test_tyres.cpp holds what comes of it to the real ground.
struct Underfoot {
    double packed, loose, slick;
};
constexpr Underfoot kUnderfoot[3][2] = {{{0.82, 0.10, 0.08}, {0.56, 0.07, 0.37}}, {{1.0, 0.0, 0.0}, {1.0, 0.0, 0.0}}, {{0.82, 0.10, 0.08}, {0.82, 0.10, 0.08}}};
constexpr double kFilm = 0.55, kPuddle = 0.95, kPuddles = 0.2;
constexpr double kPace = 17.0;  // m/s, about what they do in the bends

SurfaceGrip changed(Tyres tyres, Ground on, SurfaceGrip grip) {
    const Change& c = kChanges[static_cast<std::size_t>(tyres)][static_cast<std::size_t>(on)];
    grip.mu *= c.mu;
    grip.sliding = std::min(grip.sliding * c.sliding, 1.0);
    grip.slip_scale *= c.mu / c.bite;  // more grip at the same stiffness comes later
    grip.plow *= c.plow;
    grip.rolling_resistance *= c.rolling;
    return grip;
}

double clears(Tyres tyres, double depth, double speed) {
    const double half = kFloatsAt[static_cast<int>(tyres)] / 3.6 * std::pow(depth, -0.4);
    return 1.0 / (1.0 + std::pow(std::abs(speed) / half, 4.0));
}

double share_of(Tyres tyres, Ground on) { return kChanges[static_cast<std::size_t>(tyres)][static_cast<std::size_t>(on)].mu; }

double gain_on(Tyres tyres, Paving paving, bool raining) {
    if (paving == Paving::Asphalt) {
        if (!raining) {
            return share_of(tyres, kAsphalt);
        }
        const double film = 0.6355 * (1.0 - kPuddles), puddle = 0.48 * kPuddles;  // an all-terrain's
        return share_of(tyres, kWetAsphalt) * (film * floating(tyres, kFilm, kPace) + puddle * floating(tyres, kPuddle, kPace)) / (film + puddle);
    }
    const bool snow = paving == Paving::Snow;
    const Underfoot& it = kUnderfoot[static_cast<int>(paving)][raining ? 1 : 0];
    const auto mu = [](Surface s) { return vehicle::surface_grip(static_cast<int>(s)).mu; };
    const double packed = it.packed * mu(snow ? Surface::Snow : Surface::PackedDirt);
    const double loose = it.loose * mu(snow ? Surface::DeepSnow : Surface::LooseDirt);
    const double slick = it.slick * mu(snow ? Surface::Ice : Surface::Mud);
    return (packed * share_of(tyres, snow ? kSnow : kPacked) + loose * share_of(tyres, snow ? kDrift : kLoose) + slick * share_of(tyres, snow ? kIce : kMud)) / (packed + loose + slick);
}

}  // namespace

const TyreSet& tyre_set(Tyres tyres) { return kSets[std::clamp(static_cast<int>(tyres), 0, kTyreSets - 1)]; }

SurfaceGrip on_tyres(Tyres tyres, int surface, SurfaceGrip grip) {
    switch (static_cast<Surface>(surface)) {
        case Surface::Steel:
        case Surface::Wood: return grip;  // the trailer is the same for everyone
        case Surface::PackedDirt: return changed(tyres, kPacked, grip);
        case Surface::Mud: return changed(tyres, kMud, grip);
        case Surface::Grass: return changed(tyres, kGrass, grip);
        case Surface::Snow: return changed(tyres, kSnow, grip);
        case Surface::DeepSnow: return changed(tyres, kDrift, grip);
        case Surface::Ice: return changed(tyres, kIce, grip);
        case Surface::Concrete: return changed(tyres, kConcrete, grip);
        case Surface::Asphalt: return changed(tyres, kAsphalt, grip);
        default: return changed(tyres, kLoose, grip);
    }
}

SurfaceGrip on_wet_asphalt(Tyres tyres, SurfaceGrip grip) { return changed(tyres, kWetAsphalt, grip); }

double water_depth(double wetness) { return 2.0 * std::pow(std::clamp(wetness, 0.0, 1.0), 2.3); }

double floating(Tyres tyres, double wetness, double speed) {
    const double depth = water_depth(wetness);
    return tyres == Tyres::AllTerrain || depth <= 0.0 ? 1.0 : clears(tyres, depth, speed) / clears(Tyres::AllTerrain, depth, speed);
}

double tyre_gain(Tyres tyres, Paving paving, bool raining) {
    static const auto kGains = [] {
        std::array<double, kTyreSets * 3 * 2> all{};
        for (int i = 0; i < static_cast<int>(all.size()); ++i) {
            all[static_cast<std::size_t>(i)] = gain_on(static_cast<Tyres>(i / 6), static_cast<Paving>(i / 2 % 3), i % 2 == 1);
        }
        return all;
    }();
    return kGains[static_cast<std::size_t>(static_cast<int>(tyres) * 6 + static_cast<int>(paving) * 2 + (raining ? 1 : 0))];
}

Tyres best_tyres(Paving paving, bool raining) {
    int best = 0;
    for (int i = 1; i < kTyreSets; ++i) {
        if (tyre_gain(static_cast<Tyres>(i), paving, raining) > tyre_gain(static_cast<Tyres>(best), paving, raining)) {
            best = i;
        }
    }
    return static_cast<Tyres>(best);
}

std::vector<Tyres> crowd_tyres(int bots, double right, Paving paving, bool raining, std::uint32_t seed) {
    const Tyres best = best_tyres(paving, raining);
    std::vector<Tyres> all;
    std::uint32_t dice = seed ^ 0x7e57ab1eu;
    for (int i = 0; i < bots; ++i) {
        dice += 0x9e3779b9u;
        std::uint32_t z = (dice ^ (dice >> 16)) * 0x85ebca6bu;
        z = (z ^ (z >> 13)) * 0xc2b2ae35u;
        z ^= z >> 16;
        all.push_back(z / 4294967296.0 < right ? best : Tyres::AllTerrain);
    }
    return all;
}

}  // namespace dh::port
