// SPDX-License-Identifier: GPL-3.0-or-later
// After native/core/src/damage/crumple.cpp by Jim Smith; see crumple.hpp.
#include "dh/port/crumple.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dh::port {
namespace {

constexpr Crumple::Law kEnd[] = {{130e3, 900e3, 0.6}, {120e3, 800e3, 0.6}};
constexpr Crumple::Law kSide{170e3, 1300e3, 0.2};
constexpr double kSpringBack = 0.04;    // m the metal recovers when the load goes
constexpr double kReboundShare = 0.1;   // of the force, left while it does
constexpr double kReboundSpeed = 0.3;   // m/s of parting at which it's down to that
// The last of the metal is packed solid: over it the force climbs to this many
// times the law's, so that the core is seldom reached.
constexpr double kPackedFrom = 0.75;    // share of the depth
constexpr double kPackedForce = 2.0;
constexpr double kOutermost = 0.95;     // of the half width or length

}  // namespace

const Crumple::Law& Crumple::law(int face) { return is_end(face) ? kEnd[face] : kSide; }

Crumple::Crumple(double half_width, double half_length) : half_width_(half_width), half_length_(half_length) {}

void Crumple::reset() { dent_.fill(0.0); }

double Crumple::place(int node) const {
    return ((node % kPerFace) * 2.0 / (kPerFace - 1) - 1.0) * kOutermost * half(face_of(node));
}

double Crumple::across(int node, double share) const {
    const int step = node % kPerFace;
    const double edge = half(face_of(node));
    const double low = step == 0 ? -edge : 0.5 * (place(node - 1) + place(node));
    const double high = step == kPerFace - 1 ? edge : 0.5 * (place(node) + place(node + 1));
    return low + (high - low) * share;
}

double Crumple::step_of(int face, double along) const {
    return std::clamp((along / (half(face) * kOutermost) + 1.0) * 0.5 * (kPerFace - 1), 0.0, kPerFace - 1.0);
}

int Crumple::nearest(int face, double along) const {
    return face * kPerFace + static_cast<int>(std::lround(step_of(face, along)));
}

double Crumple::dent(int node) const { return dent_[static_cast<std::size_t>(node)]; }

double Crumple::dent_at(int face, double along) const {
    const double at = step_of(face, along);
    const int low = std::min(static_cast<int>(at), kPerFace - 2);
    const int first = face * kPerFace + low;
    return dent(first) + (dent(first + 1) - dent(first)) * (at - low);
}

double Crumple::crushed(int face) const {
    const auto from = dent_.begin() + face * kPerFace;
    return std::clamp(*std::max_element(from, from + kPerFace) / (law(face).depth - kSpringBack), 0.0, 1.0);
}

bool Crumple::folded_up(int node) const { return dent(node) >= law(face_of(node)).depth - kSpringBack - 1e-9; }

double Crumple::press(int node, double crush, double closing, bool yields) {
    if (!std::isfinite(crush) || !std::isfinite(closing)) {
        return 0.0;
    }
    const Law& metal = law(face_of(node));
    double& dent = dent_[static_cast<std::size_t>(node)];
    const double pushed = std::clamp(crush, 0.0, metal.depth);
    if (yields) {
        dent = std::max(dent, pushed - kSpringBack);
    }
    // Flexing: from nothing at the dented outline up to what folds it.
    const double flex = std::clamp((pushed - dent) / kSpringBack, 0.0, 1.0);
    if (flex <= 0.0) {
        return 0.0;
    }
    const double packed = std::clamp(((dent + kSpringBack) / metal.depth - kPackedFrom) / (1.0 - kPackedFrom), 0.0, 1.0);
    const double folds = (metal.yield + metal.stiffness * dent) * (1.0 + (kPackedForce - 1.0) * packed * packed) / kPerFace;
    const double parting = std::clamp(-closing / kReboundSpeed, 0.0, 1.0);
    return folds * flex * (1.0 - (1.0 - kReboundShare) * parting);
}

void Crumple::ensure_crushed(int face, double share) {
    if (face < 0 || face >= kFaces || !std::isfinite(share)) {
        return;
    }
    const double least = (law(face).depth - kSpringBack) * std::clamp(share, 0.0, 1.0);
    for (int i = 0; i < kPerFace; ++i) {
        double& dent = dent_[static_cast<std::size_t>(face * kPerFace + i)];
        dent = std::max(dent, least);
    }
}

OutlineHit enter_outline(const Crumple& car, double x0, double z0, double x1, double z1) {
    const double dx = x1 - x0, dz = z1 - z0;
    double enter = 0.0, leave = 1.0;
    int face = -1;
    // The undamaged box first, one pair of sides at a time.
    const auto between = [&](double start, double delta, double half, int low, int high) {
        if (std::abs(delta) < 1e-9) {
            return std::abs(start) <= half;
        }
        double in = (-half - start) / delta, out = (half - start) / delta;
        int side = low;
        if (in > out) {
            std::swap(in, out);
            side = high;
        }
        if (in > enter) {
            enter = in;
            face = side;
        }
        leave = std::min(leave, out);
        return true;
    };
    if (!between(x0, dx, car.half_width(), Crumple::kLeft, Crumple::kRight) ||
        !between(z0, dz, car.half_length(), Crumple::kFront, Crumple::kRear) || enter >= leave || face < 0) {
        return {};
    }
    // The dented one lies deeper along the same line.
    const bool end = Crumple::is_end(face);
    const double along = end ? x0 + dx * enter : z0 + dz * enter;
    const double fraction = enter + car.dent_at(face, along) / std::abs(end ? dz : dx);
    if (fraction >= std::min(1.0, leave)) {
        return {};
    }
    return {true, face, along, fraction};
}

}  // namespace dh::port
