// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/oval_track.hpp"

#include <algorithm>
#include <iterator>

namespace dh::port {
namespace {

constexpr double kBankLeadIn = 30.0;
constexpr double kBankInTurn = 20.0;
constexpr double kEmbankmentRun = 1.4;
constexpr double kPavingBank[] = {1.0, 1.0, 0.6};
constexpr double kPavingGrip[] = {1.0, 1.18, 0.63};
// The groove, as fractions of the track's width (game/scripts/track/track_ground.gd).
constexpr double kGrooveCenter = 0.38;
constexpr double kGrooveWidth = 0.32;
constexpr double kGroovePacked = 0.55;
constexpr double kGrooveLoose = 1.05;

constexpr unsigned char kDamp[] = {
#include "damp_map.inc"
};
constexpr int kDampColumns = 36;

double wrap(double value, double length) {
    const double r = std::fmod(value, length);
    return r < 0.0 ? r + length : r;
}

}  // namespace

double OvalTrack::banking() const {
    return bank_angle * kPavingBank[static_cast<int>(paving)];
}

double OvalTrack::bank_slope(double along) const {
    if (banking() <= 0.0) {
        return 0.0;
    }
    const double turn = kPi * turn_radius;
    const double d = wrap(along, straight_length + turn);
    const double into_turn = d < straight_length ? -std::min(d, straight_length - d)
                                                 : std::min(d - straight_length, straight_length + turn - d);
    const double lead_in = std::min(kBankLeadIn, straight_length * 0.4);
    const double in_turn = std::min(kBankInTurn, turn * 0.25);
    const double t = std::clamp((into_turn + lead_in) / (lead_in + in_turn), 0.0, 1.0);
    return std::tan(banking() * kPi / 180.0) * (0.5 - 0.5 * std::cos(kPi * t));
}

double OvalTrack::height_at(double along, double lateral) const {
    const double inner = -track_width * 0.5;
    const double slope = lateral > inner ? bank_slope(along) : 0.0;
    if (slope <= 0.0) {
        return 0.0;
    }
    if (lateral <= crest()) {
        return slope * (lateral - inner);
    }
    return std::max(slope * (crest() - inner) - (lateral - crest()) / kEmbankmentRun, 0.0);
}

Vec3 OvalTrack::flat_point_at(double along, double lateral) const {
    double d = wrap(along, lap_length());
    const double half = straight_length * 0.5;
    const double r = turn_radius + lateral;
    const double turn = kPi * turn_radius;
    if (d < straight_length) {
        return {r, 0.0, half - d};
    }
    d -= straight_length;
    if (d < turn) {
        const double a = d / turn_radius;
        return {std::cos(a) * r, 0.0, -half - std::sin(a) * r};
    }
    d -= turn;
    if (d < straight_length) {
        return {-r, 0.0, -half + d};
    }
    const double b = (d - straight_length) / turn_radius;
    return {-std::cos(b) * r, 0.0, half + std::sin(b) * r};
}

Vec3 OvalTrack::point_at(double along, double lateral) const {
    Vec3 at = flat_point_at(along, lateral);
    at.y = height_at(along, lateral);
    return at;
}

Pose OvalTrack::pose_at(double along, double lateral) const {
    const Vec3 here = point_at(along, lateral);
    const Vec3 back = (here - point_at(along + 0.5, lateral)).normalized();
    const Vec3 flat_back = (flat_point_at(along, lateral) - flat_point_at(along + 0.5, lateral)).normalized();
    Vec3 outward = Vec3{0.0, 1.0, 0.0}.cross(flat_back);
    if (std::abs(lateral) <= crest()) {
        outward.y += bank_slope(along);
    }
    const Vec3 up = back.cross(outward).normalized();
    return {here, up.cross(back), up, back};
}

TrackCoords OvalTrack::coords(const Vec3& point) const {
    TrackCoords c;
    vehicle::OvalGround shape;
    shape.straight_length = straight_length;
    shape.turn_radius = turn_radius;
    shape.track_coords(point.x, point.z, c.along, c.lateral);
    return c;
}

double OvalTrack::distance_to_turn(double along) const {
    const double d = wrap(along, straight_length + kPi * turn_radius);
    return d < straight_length ? straight_length - d : 0.0;
}

double OvalTrack::corner_speed_limit(double along, double lateral, double grip, double braking) const {
    grip *= kPavingGrip[static_cast<int>(paving)];
    braking *= kPavingGrip[static_cast<int>(paving)];
    const double to_turn = distance_to_turn(along);
    const double slope = bank_slope(along + to_turn);
    const double carried = (grip + slope) / std::max(1.0 - grip * slope, 0.2);
    const double turn_speed = std::sqrt(carried * 9.81 * std::max(turn_radius + lateral, 5.0));
    return std::sqrt(turn_speed * turn_speed + 2.0 * braking * to_turn);
}

vehicle::OvalGround OvalTrack::ground() const {
    vehicle::OvalGround g;
    g.straight_length = straight_length;
    g.turn_radius = turn_radius;
    g.half_width = track_width * 0.5;
    g.paving = paving;
    if (paving == vehicle::Paving::Asphalt) {
        return g;
    }
    g.groove_center = (kGrooveCenter - 0.5) * track_width;
    g.groove_half_width = kGroovePacked * kGrooveWidth * track_width;
    g.groove_fade = (kGrooveLoose - kGroovePacked) * kGrooveWidth * track_width;
    g.damp.reserve(std::size(kDamp));
    for (const unsigned char v : kDamp) {
        g.damp.push_back(static_cast<float>(v) / 255.0f);
    }
    g.damp_columns = kDampColumns;
    g.damp_rows = static_cast<int>(std::size(kDamp)) / kDampColumns;
    return g;
}

}  // namespace dh::port
