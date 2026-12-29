// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/debris.hpp"

#include <algorithm>
#include <cmath>

#include "dh/port/crumple.hpp"

namespace dh::port {
namespace {

constexpr double kReach = 0.15;     // m a piece sticks out from its middle, about
constexpr double kTall = 0.9;       // m above or below the car's middle that it still meets it
constexpr double kNudge = 1.0;      // m/s; it's only pushed along below that
constexpr double kBounces = 0.3;    // of the speed they met at
constexpr double kAside = 0.35;     // of it, for one that's met by a corner: out of the way
constexpr double kHops = 0.18, kHighest = 3.0;  // of it, and m/s
constexpr double kTumbles = 0.8, kWildest = 14.0;  // rad/s for each m/s, and at most

}  // namespace

Kick kicked(const CarSetup& car, const Pose& pose, const Vec3& velocity, const Vec3& piece, const Vec3& piece_velocity, double dt) {
    Kick kick;
    const Vec3 now = pose.to_local(piece), nears = velocity - piece_velocity;
    const Vec3 before = now + pose.to_local_direction(nears) * dt;
    if (!(dt > 0.0) || !(std::abs(now.y) < kTall)) {
        return kick;
    }
    const Crumple outline(car.lower.size.x * 0.5 + kReach, car.lower.size.z * 0.5 + kReach);
    const OutlineHit met = enter_outline(outline, before.x, before.z, now.x, now.z);
    if (!met.hit) {
        return kick;
    }
    const bool end = Crumple::is_end(met.face);
    const double way = met.face == Crumple::kFront || met.face == Crumple::kLeft ? -1.0 : 1.0;
    const Vec3 out = (end ? pose.back : pose.right) * way, along = end ? pose.right : pose.back;
    const double closing = nears.dot(out);
    if (closing < kNudge) {
        return kick;
    }
    const double off = std::clamp(met.along / (end ? outline.half_width() : outline.half_length()), -1.0, 1.0);
    kick.hit = true;
    kick.velocity = piece_velocity + out * (closing * (1.0 + kBounces)) + along * (closing * kAside * off);
    kick.velocity.y = std::max(kick.velocity.y, std::min(closing * kHops, kHighest));
    // Over its leading edge.
    kick.spin = Vec3{0.0, 1.0, 0.0}.cross(out) * std::min(closing * kTumbles, kWildest);
    return kick;
}

}  // namespace dh::port
