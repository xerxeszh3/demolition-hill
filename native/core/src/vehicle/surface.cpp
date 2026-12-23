// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/vehicle/surface.hpp"

#include <algorithm>
#include <cmath>

namespace dh::vehicle {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDampToMud = 0.6;
constexpr double kIcyToIce = 0.6;

double mix(double a, double b, double t) {
    return a + (b - a) * t;
}

}  // namespace

// Peak and sliding friction follow published road-tire values: dry pavement
// 0.80-0.90 / 0.75, dry earth 0.68 / 0.65, gravel 0.60 / 0.55, wet earth
// 0.55 / 0.40-0.50. The groove sits a little above dry earth because it's
// watered, packed clay. Pavement peaks early and lets go; loose ground has
// no real peak, keeps pulling at large slip, and piles up beside the tire.
// Winter tires on packed snow measure 0.28-0.44, best at 20-30% slip and
// nearly as good well past it, because it's the snow that shears. Ice peaks
// at very little slip and lets go.
SurfaceGrip surface_grip(int surface) {
    switch (static_cast<Surface>(surface)) {
        //                                mu   slide scale plow  rolling
        case Surface::LooseDirt: return {0.60, 0.95, 2.0, 0.12, 0.045};
        case Surface::PackedDirt: return {0.72, 0.92, 1.5, 0.04, 0.022};
        case Surface::Mud: return {0.45, 0.88, 2.4, 0.15, 0.090};
        case Surface::Grass: return {0.50, 0.82, 1.6, 0.06, 0.050};
        case Surface::Concrete: return {0.85, 0.86, 1.0, 0.0, 0.013};
        case Surface::Steel: return {0.50, 0.80, 1.0, 0.0, 0.012};
        case Surface::Wood: return {0.65, 0.85, 1.1, 0.0, 0.015};
        case Surface::Asphalt: return {0.85, 0.88, 1.0, 0.0, 0.012};
        case Surface::Snow: return {0.46, 0.94, 2.1, 0.05, 0.030};
        case Surface::DeepSnow: return {0.40, 0.96, 2.6, 0.18, 0.055};
        case Surface::Ice: return {0.16, 0.75, 0.8, 0.0, 0.010};
        case Surface::Count: break;
    }
    return surface_grip(static_cast<int>(Surface::LooseDirt));
}

SurfaceGrip blend_grip(const SurfaceGrip& a, const SurfaceGrip& b, double blend) {
    const double t = std::clamp(blend, 0.0, 1.0);
    return {mix(a.mu, b.mu, t), mix(a.sliding, b.sliding, t), mix(a.slip_scale, b.slip_scale, t),
            mix(a.plow, b.plow, t), mix(a.rolling_resistance, b.rolling_resistance, t)};
}

void OvalGround::track_coords(double x, double z, double& along, double& lateral) const {
    const double half = 0.5 * straight_length;
    const double turn = kPi * turn_radius;
    if (std::fabs(z) <= half) {
        lateral = std::fabs(x) - turn_radius;
        along = x >= 0.0 ? half - z : straight_length + turn + z + half;
    } else if (z < -half) {
        lateral = std::hypot(x, z + half) - turn_radius;
        along = straight_length + std::atan2(-(z + half), x) * turn_radius;
    } else {
        lateral = std::hypot(x, z - half) - turn_radius;
        along = 2.0 * straight_length + turn + std::atan2(z - half, -x) * turn_radius;
    }
}

double OvalGround::dampness(double along, double lateral) const {
    if (damp_columns < 1 || damp_rows < 1 ||
        damp.size() != static_cast<std::size_t>(damp_columns) * static_cast<std::size_t>(damp_rows)) {
        return 0.0;
    }
    const double lap = 2.0 * (straight_length + kPi * turn_radius);
    // Cell centres, blended between neighbours; the lap wraps round.
    const double u = std::clamp((lateral + half_width) / (2.0 * half_width) * damp_columns - 0.5, 0.0,
                                damp_columns - 1.0);
    const double v = (along / lap - std::floor(along / lap)) * damp_rows - 0.5;
    const int c0 = static_cast<int>(u);
    const int c1 = std::min(c0 + 1, damp_columns - 1);
    const double row = std::floor(v);
    const int r0 = (static_cast<int>(row) + damp_rows) % damp_rows;
    const int r1 = (r0 + 1) % damp_rows;
    const auto at = [this](int r, int c) {
        return static_cast<double>(damp[static_cast<std::size_t>(r * damp_columns + c)]);
    };
    const double fu = u - c0;
    return mix(mix(at(r0, c0), at(r0, c1), fu), mix(at(r1, c0), at(r1, c1), fu), v - row);
}

GroundSample OvalGround::sample(double x, double z) const {
    const auto pure = [](Surface s) { return GroundSample{static_cast<int>(s), surface_grip(static_cast<int>(s))}; };
    double along = 0.0;
    double lateral = 0.0;
    track_coords(x, z, along, lateral);
    const bool snowy = paving == Paving::Snow;
    if (lateral < -half_width) {
        return pure(snowy ? Surface::DeepSnow : Surface::Grass);
    }
    if (lateral > half_width) {
        return pure(snowy ? Surface::DeepSnow : Surface::LooseDirt);
    }
    if (paving == Paving::Asphalt) {
        return pure(Surface::Asphalt);
    }
    const double off = (std::fabs(lateral - groove_center) - groove_half_width) / std::max(groove_fade, 1e-6);
    const double t = std::clamp(off, 0.0, 1.0);
    const double loose = t * t * (3.0 - 2.0 * t);
    const double wet = dampness(along, lateral);

    const Surface packed = snowy ? Surface::Snow : Surface::PackedDirt;
    const Surface piled = snowy ? Surface::DeepSnow : Surface::LooseDirt;
    const Surface slick = snowy ? Surface::Ice : Surface::Mud;
    GroundSample out = pure(loose < 0.5 ? packed : piled);
    out.grip = blend_grip(out.grip, surface_grip(static_cast<int>(loose < 0.5 ? piled : packed)),
                          loose < 0.5 ? loose : 1.0 - loose);
    // Damp clay is greasy on top but firm below, so it only goes part of the
    // way to mud: about the published wet-earth figure at its wettest. Polished
    // snow is still rough enough to stay well short of a rink.
    out.grip = blend_grip(out.grip, surface_grip(static_cast<int>(slick)), (snowy ? kIcyToIce : kDampToMud) * wet);
    if (wet > 0.5) {
        out.surface = static_cast<int>(slick);
    }
    return out;
}

}  // namespace dh::vehicle
