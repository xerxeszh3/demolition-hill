// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/oval_track.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <mutex>
#include <numeric>

#include "dh/port/own_track.hpp"
#include "dh/port/road.hpp"

namespace dh::port {
namespace {

constexpr double kBankLeadIn = 30.0;
constexpr double kBankInTurn = 20.0;
constexpr double kEmbankmentRun = 1.4;
// The eight.
constexpr double kEightLeadIn = 0.3;   // of a straight: level well before the crossing
constexpr double kPackedMiddle = 10.0;  // m either side of the crossing without a groove
constexpr double kSwingOver = 14.0;     // m it takes to get back to one
constexpr double kOpening = 14.35;  // m before and after the crossing that the walls stop: 5 m of corner cut off
constexpr double kDiagonal = 0.70710678118654752;
constexpr double kPavingBank[] = {1.0, 1.0, 0.6};
constexpr double kPavingGrip[] = {1.0, 1.18, 0.63};
// The groove, as fractions of the track's width (game/scripts/track/track_ground.gd).
constexpr double kGrooveCenter = 0.38;  // OvalTrack::kGrooveLane
constexpr double kGrooveWidth = 0.32;
constexpr double kGroovePacked = 0.55;
constexpr double kGrooveLoose = 1.05;

// The road course.
constexpr double kRoadBank = 5.0;       // degrees, on clay
constexpr double kRoadStand = 50.0;     // m
constexpr double kEyesAhead = 70.0;     // m a driver looks for the next bend
constexpr double kEyesFurther = 230.0;  // where the straights are long enough to get up speed
constexpr double kCountyWidth = 22.0;   // m
constexpr double kEyesStep = 2.0;
constexpr double kTrailBraking = 0.62;  // of the brakes, as it turns in on them
constexpr double kQuickHands = 0.93;    // of the grip, as the bends keep changing
constexpr double kLaneRoom = 2.4;       // m from the middle of a lane to the wall, at least
constexpr double kCarefulHands = 0.84;  // on a road that nobody has tried out
constexpr double kStraightest = 2e-3;   // 1/m; less is as good as straight

constexpr unsigned char kDamp[] = {
#include "damp_map.inc"
};
constexpr int kDampColumns = 36;

// The arena: worn down everywhere but along the wall, and wet in places.
constexpr double kArenaLength = 26.0;  // m, of its straight sides
constexpr double kArenaTurn = 13.0;    // m, and half as wide again as that on either side
constexpr double kArenaIce = 0.4;      // of a puddle that freezes over: the rest is rough enough to drive on
constexpr double kArenaPacked = 21.0;  // m off the middle of its floor that it stays packed
struct Puddle {
    double x, z, wide, deep, turned, wet;  // m, m, m, m, rad, 0..1
};
constexpr Puddle kPuddles[] = {
    {-9.0, 21.0, 6.5, 3.4, 0.5, 1.0},  {11.0, 12.0, 4.4, 2.6, -0.7, 0.85}, {-15.0, 2.0, 3.4, 5.6, 0.2, 0.9},
    {4.0, -3.0, 7.0, 3.0, 0.3, 0.75},  {16.0, -10.0, 3.0, 4.6, -0.3, 1.0}, {-6.0, -17.0, 5.0, 3.2, -0.4, 0.9},
    {8.0, -27.0, 5.4, 2.8, 0.6, 0.95}, {-1.0, 33.0, 5.0, 2.2, -0.1, 0.7},
};

double arena_damp(double x, double z) {
    double wet = 0.0;
    for (const Puddle& it : kPuddles) {
        const double c = std::cos(it.turned), s = std::sin(it.turned);
        const double u = (c * (x - it.x) + s * (z - it.z)) / it.wide, v = (c * (z - it.z) - s * (x - it.x)) / it.deep;
        // Never quite round.
        const double angle = std::atan2(v, u);
        const double edge = 1.0 + 0.16 * std::sin(3.0 * angle + it.x) + 0.1 * std::sin(5.0 * angle + it.z);
        const double t = std::clamp((1.0 - std::hypot(u, v) / edge) * 2.2, 0.0, 1.0);
        wet = std::max(wet, it.wet * t * t * (3.0 - 2.0 * t));
    }
    return wet;
}

// Rain. It wets everything, and stands in puddles where the ground is low: in
// patches a few metres wide and longer along the track, more of them toward
// the bottom of a banked turn.
constexpr double kRainGrip[] = {0.92, 0.76, 1.0};  // by Paving: what the drivers count on, see test_port.cpp
constexpr double kRainSoaks[] = {0.55, 0.55, 0.0};  // by Paving: how wet it is between the puddles
constexpr double kPuddleFrom = 0.56, kPuddleTo = 0.72;
constexpr double kPuddleWide = 3.2, kPuddleLong = 9.0;  // m
constexpr double kRunsDown = 0.09;
constexpr int kRainColumns = 36, kRainRows = 1024;
constexpr vehicle::SurfaceGrip kStandingWater{0.46, 0.80, 1.1, 0.0, 0.03};  // under a tyre on asphalt
constexpr double kWetThrough = 0.4;  // of that water, from where on asphalt is as slippery as it gets
constexpr double kSlickShare = 0.6;  // of mud or ice where it's dampest, as native/core has it

double grain(int x, int y) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<double>((h ^ (h >> 16)) & 0xffffffu) / 0xffffffu;
}

// Smooth noise, 0..1, that starts over after `rows` along y.
double lumps(double x, double y, int rows) {
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const auto at = [&](int i, int j) { return grain(x0 + i, ((y0 + j) % rows + rows) % rows); };
    const auto ease = [](double t) { return t * t * (3.0 - 2.0 * t); };
    const double u = ease(x - x0), v = ease(y - y0);
    return (at(0, 0) * (1.0 - u) + at(1, 0) * u) * (1.0 - v) + (at(0, 1) * (1.0 - u) + at(1, 1) * u) * v;
}

double rain_puddle(double along, double lateral, double lap, double downhill) {
    const int rows = static_cast<int>(std::round(lap / kPuddleLong));
    const double y = along / lap * rows;
    const double n = lumps(lateral / kPuddleWide + 40.0, y, rows) * 0.68 + lumps(lateral / kPuddleWide * 2.7 + 11.3, y * 3.0, rows * 3) * 0.32 + downhill * kRunsDown;
    const double t = std::clamp((n - kPuddleFrom) / (kPuddleTo - kPuddleFrom), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double wrap(double value, double length) {
    const double r = std::fmod(value, length);
    return r < 0.0 ? r + length : r;
}

}  // namespace

OvalTrack OvalTrack::figure_eight(vehicle::Paving paving) {
    OvalTrack it;
    const double lap = it.lap_length();
    it.paving = paving;
    it.eight = true;
    it.turn_radius = lap / (4.0 + 3.0 * kPi);
    it.straight_length = 2.0 * it.turn_radius;
    return it;
}

OvalTrack OvalTrack::derby_arena(vehicle::Paving paving) {
    OvalTrack it;
    it.paving = paving;
    it.arena = true;
    it.straight_length = kArenaLength;
    it.turn_radius = kArenaTurn;
    it.track_width = 2.0 * kArenaTurn;
    it.bank_angle = 0.0;
    return it;
}

OvalTrack OvalTrack::road_course(vehicle::Paving paving) {
    OvalTrack it;
    it.paving = paving;
    it.road = true;
    it.bank_angle = kRoadBank;
    it.lap_ = Road::course().lap();
    return it;
}

OvalTrack OvalTrack::county_loop(vehicle::Paving paving) {
    OvalTrack it = road_course(paving);
    it.circuit = Road::kCounty;
    it.track_width = kCountyWidth;
    it.lap_ = Road::course(it.circuit).lap();
    return it;
}

OvalTrack OvalTrack::own(const OwnTrack& drawn, vehicle::Paving paving) {
    // Every round builds it anew, and it's mostly the one from before.
    static std::mutex busy;
    static OwnTrack last;
    static std::shared_ptr<const Road> kept;
    std::shared_ptr<const Road> made;
    {
        const std::lock_guard<std::mutex> hold(busy);
        if (!kept || !(last == drawn)) {
            kept = build_road(drawn);
            last = drawn;
        }
        made = kept;
    }
    if (!made) {
        return OvalTrack::road_course(paving);
    }
    OvalTrack it = road_course(paving);
    it.circuit = Road::kOwn;
    it.made = std::move(made);
    it.track_width = drawn.width;
    it.bank_angle = drawn.banking;
    it.lap_ = it.made->lap();
    return it;
}

const Road& OvalTrack::course() const { return made ? *made : Road::course(circuit); }

double OvalTrack::lane_at(double along, double lane) const {
    if (!road) {
        return lane * swing(along);
    }
    const double most = track_width * 0.5 - kLaneRoom;
    return std::clamp(course().line(along) + lane - kGrooveLane, -most, most);
}

double OvalTrack::lane_of(const TrackCoords& at) const {
    return road ? at.lateral - course().line(at.along) + kGrooveLane : at.lateral * swing(at.along);
}

double OvalTrack::loose_at(double along, double lateral) const {
    return road ? std::abs(lateral - course().line(along)) + kGrooveLane : lateral * side(along);
}

std::vector<OvalTrack::Turn> OvalTrack::turns() const {
    if (road) {
        return course().turns();
    }
    return {{straight_length, turn_length(), turn_radius, eight ? -1.0 : 1.0}, {2.0 * straight_length + turn_length(), turn_length(), turn_radius, 1.0}};
}

std::vector<OvalTrack::Stand> OvalTrack::stands() const {
    const Vec3 up{0.0, 1.0, 0.0}, x{1.0, 0.0, 0.0}, z{0.0, 0.0, 1.0};
    if (made && made->stand_length() <= 0.0) {
        return {};
    }
    if (road) {
        return {{{{point_at(0.0).x, 0.0, made ? made->stand_at() : -8.0}, x, up, z}, made ? made->stand_length() : kRoadStand}};
    }
    // Along the back straight; on the eight it looks into the crossing. The
    // arena has one on either side.
    const Stand back{{{-turn_radius, 0.0, 0.0}, -x, up, -z}, arena ? 36.0 : straight_length * 0.7};
    return arena ? std::vector<Stand>{back, {{{turn_radius, 0.0, 0.0}, x, up, z}, back.length}} : std::vector<Stand>{back};
}

double OvalTrack::past_crossing(double along) const {
    return eight ? std::remainder(along - straight_length * 0.5, lap_length() * 0.5) : 1e9;
}

double OvalTrack::side(double along) const {
    if (road) {
        return course().side(along);
    }
    const double d = wrap(along - straight_length * 0.5, lap_length());
    return eight && d < lap_length() * 0.5 ? -1.0 : 1.0;
}

double OvalTrack::turn_side(double along) const {
    if (road) {
        return course().turn_side(along);
    }
    return eight && wrap(along, lap_length()) < lap_length() * 0.5 ? -1.0 : 1.0;
}

double OvalTrack::swing(double along) const {
    if (!eight) {
        return 1.0;
    }
    const double t = std::clamp((std::abs(past_crossing(along)) - kPackedMiddle) / kSwingOver, 0.0, 1.0);
    return side(along) * t * t * (3.0 - 2.0 * t);
}

bool OvalTrack::walled(double along) const {
    return std::abs(past_crossing(along)) > kOpening;
}

std::vector<OvalTrack::Loop> OvalTrack::loops(double edge) const {
    if (!eight) {
        return {{0.0, lap_length(), 1.0}};
    }
    const double first = straight_length * 0.5, second = first + lap_length() * 0.5;
    return {{first + edge, second - edge, -1.0}, {second + edge, first + lap_length() - edge, 1.0}};
}

double OvalTrack::reach_ahead() const {
    if (circuit != Road::kCourse) {
        return course().reach_ahead();
    }
    return eight ? turn_radius * (1.0 + 1.0 / kDiagonal) : straight_length * 0.5 + turn_radius;
}

double OvalTrack::banking() const {
    return bank_angle * kPavingBank[static_cast<int>(paving)];
}

double OvalTrack::bank_slope(double along) const {
    if (banking() <= 0.0) {
        return 0.0;
    }
    if (road) {
        return std::tan(banking() * kPi / 180.0) * course().banked(along);
    }
    const double turn = turn_length();
    const double d = wrap(along, straight_length + turn);
    const double into_turn = d < straight_length ? -std::min(d, straight_length - d)
                                                 : std::min(d - straight_length, straight_length + turn - d);
    const double lead_in = eight ? straight_length * kEightLeadIn : std::min(kBankLeadIn, straight_length * 0.4);
    const double in_turn = std::min(kBankInTurn, turn * 0.25);
    const double t = std::clamp((into_turn + lead_in) / (lead_in + in_turn), 0.0, 1.0);
    return std::tan(banking() * kPi / 180.0) * (0.5 - 0.5 * std::cos(kPi * t));
}

double OvalTrack::height_at(double along, double lateral) const {
    const double inner = -track_width * 0.5;
    lateral *= side(along);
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
    if (road) {
        return course().point(along, lateral);
    }
    double d = wrap(along, lap_length());
    if (eight) {
        const bool second = d >= straight_length + turn_length();
        d -= second ? straight_length + turn_length() : 0.0;
        // Straight on through the middle, which both have half of behind them.
        const double way = second ? 1.0 : -1.0;  // the second comes back
        if (d < straight_length) {
            const double on = d - straight_length * 0.5;
            const double right_x = second ? -1.0 : 1.0;
            return {kDiagonal * (-on + right_x * lateral), 0.0, kDiagonal * (way * on - lateral)};
        }
        const double turned = (d - straight_length) / turn_radius;
        const double angle = second ? 0.75 * kPi + turned : 1.25 * kPi - turned;
        const double r = second ? turn_radius + lateral : turn_radius - lateral;
        return {std::cos(angle) * r, 0.0, way * turn_radius / kDiagonal - std::sin(angle) * r};
    }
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
        outward.y += bank_slope(along) * side(along);
    }
    const Vec3 up = back.cross(outward).normalized();
    return {here, up.cross(back), up, back};
}

TrackCoords OvalTrack::on_straight(const Vec3& point, int which) const {
    const double across = which == 1 ? -point.x : point.x;
    const double on = kDiagonal * (-point.x + (which == 1 ? point.z : -point.z));
    return {wrap(on + straight_length * 0.5 + which * lap_length() * 0.5, lap_length()), kDiagonal * (across - point.z)};
}

bool OvalTrack::by_crossing(const Vec3& point) const {
    return eight && std::hypot(point.x, point.z) < 17.0;
}

// Every piece of the eight with this point beside it.
std::vector<TrackCoords> OvalTrack::pieces_under(const Vec3& point) const {
    std::vector<TrackCoords> found;
    for (int which = 0; which < 2; ++which) {
        const TrackCoords straight = on_straight(point, which);
        if (std::abs(past_crossing(straight.along)) <= straight_length * 0.5) {
            found.push_back(straight);
        }
        const double middle = (which == 1 ? 1.0 : -1.0) * turn_radius / kDiagonal;
        const double angle = std::atan2(-(point.z - middle), point.x);
        const double turned = wrap(which == 1 ? angle - 0.75 * kPi : 1.25 * kPi - angle, 2.0 * kPi);
        if (turned <= 1.5 * kPi) {
            const double out = std::hypot(point.x, point.z - middle) - turn_radius;
            found.push_back({which * lap_length() * 0.5 + straight_length + turned * turn_radius, which == 1 ? out : -out});
        }
    }
    return found;
}

TrackCoords OvalTrack::coords(const Vec3& point, double near_along) const {
    const TrackCoords nearest = coords(point);
    if (!by_crossing(point)) {
        return nearest;
    }
    const auto off = [&](const TrackCoords& c) { return std::abs(std::remainder(c.along - near_along, lap_length())); };
    TrackCoords best = nearest;
    for (int which = 0; which < 2; ++which) {
        const TrackCoords here = on_straight(point, which);
        if (std::abs(here.lateral) <= track_width * 0.5 + 1.0 && off(here) < off(best)) {
            best = here;
        }
    }
    return best;
}

TrackCoords OvalTrack::coords_facing(const Vec3& point, const Vec3& ahead) const {
    if (!by_crossing(point)) {
        return coords(point);
    }
    const bool second = std::abs(ahead.x - ahead.z) > std::abs(ahead.x + ahead.z);
    return coords(point, straight_length * 0.5 + (second ? lap_length() * 0.5 : 0.0));
}

TrackCoords OvalTrack::coords(const Vec3& point) const {
    if (road) {
        return course().coords(point);
    }
    if (eight) {
        TrackCoords best = on_straight(point, 0);
        if (std::abs(best.lateral) <= track_width * 0.5 && std::abs(past_crossing(best.along)) <= track_width * 0.5) {
            return best;  // in the middle it's the first one's
        }
        best.lateral = 1e9;
        for (const TrackCoords& here : pieces_under(point)) {
            best = std::abs(here.lateral) < std::abs(best.lateral) ? here : best;
        }
        best.along = wrap(best.along, lap_length());
        return best;
    }
    TrackCoords c;
    vehicle::OvalGround shape;
    shape.straight_length = straight_length;
    shape.turn_radius = turn_radius;
    shape.track_coords(point.x, point.z, c.along, c.lateral);
    return c;
}

double OvalTrack::distance_to_turn(double along) const {
    if (road) {
        return course().to_turn(along);
    }
    const double d = wrap(along, straight_length + turn_length());
    return d < straight_length ? straight_length - d : 0.0;
}

double OvalTrack::corner_speed_limit(double along, double lateral, double grip, double braking) const {
    grip *= kPavingGrip[static_cast<int>(paving)] * weather_grip();
    braking *= kPavingGrip[static_cast<int>(paving)] * weather_grip();
    if (road) {
        // Every bend of the racing line in sight, with room to brake for it.
        grip *= made ? kCarefulHands : kQuickHands;
        braking *= kTrailBraking;
        const Road& way = course();
        const double off = lateral - way.line(along);
        const double furthest = track_width * 0.5 - kLaneRoom;
        const double eyes = circuit != Road::kCourse ? kEyesFurther : kEyesAhead;
        double most = 1e9;
        for (double ahead = 0.0; ahead < eyes; ahead += kEyesStep) {
            const double there = along + ahead, bend = way.bend(there);
            if (std::abs(bend) < kStraightest) {
                continue;
            }
            const double hand = bend > 0.0 ? 1.0 : -1.0;
            // As wide of the line as here, unless the wall is in the way: then it's as tight as that.
            const double line = way.line(there), beside = std::clamp(line + off, -std::max(furthest, std::abs(lateral)), std::max(furthest, std::abs(lateral)));
            double radius = 1.0 / std::abs(bend) + (beside - line) * hand;
            if (beside != line + off && way.to_turn(there) <= 0.0 && way.turn_side(there) == hand) {
                radius = std::min(radius, way.radius(there) + beside * hand);
            }
            radius = std::max(radius, 5.0);
            const double slope = bank_slope(there) * side(there) * hand;
            const double carried = (grip + slope) / std::max(1.0 - grip * slope, 0.2);
            most = std::min(most, carried * 9.81 * radius + 2.0 * braking * ahead);
        }
        return std::sqrt(most);
    }
    const double to_turn = distance_to_turn(along);
    const double slope = bank_slope(along + to_turn);
    const double carried = (grip + slope) / std::max(1.0 - grip * slope, 0.2);
    const double turn_speed = std::sqrt(carried * 9.81 * std::max(turn_radius + lateral * turn_side(along), 5.0));
    return std::sqrt(turn_speed * turn_speed + 2.0 * braking * to_turn);
}

Pose Outline::on(const Piece& piece, double s) const {
    const double share = piece.length > 0.0 ? s / piece.length : 0.0;
    if (piece.side == 0.0) {
        const Vec3 out = (piece.a.right * (1.0 - share) + piece.b.right * share).normalized();
        const Vec3 up{0.0, 1.0, 0.0};
        return {piece.a.origin * (1.0 - share) + piece.b.origin * share, out, up, out.cross(up)};
    }
    Pose pose = track_.pose_at(piece.from + (piece.backwards ? piece.length - s : s) * piece.pace, off_ * piece.side);
    if (piece.side < 0.0) {
        pose.right = -pose.right;
        pose.back = -pose.back;
    }
    return pose;
}

Pose Outline::at(double s) const {
    s = wrap(s, length_);
    for (const Piece& piece : pieces_) {
        if (s <= piece.length) {
            return on(piece, s);
        }
        s -= piece.length;
    }
    return on(pieces_.back(), pieces_.back().length);
}

std::vector<double> Outline::stops() const {
    std::vector<double> all{0.0};
    double from = 0.0;
    for (const Piece& piece : pieces_) {
        const int steps = piece.side == 0.0 ? 7 : static_cast<int>(std::ceil(piece.length * piece.pace * (track_.arena ? 2.0 : 1.0)));
        for (int i = 1; i <= steps; ++i) {
            all.push_back(from + piece.length * i / steps);
        }
        from += piece.length;
    }
    all.back() = std::nextafter(length_, 0.0);  // the end, and not the start again
    return all;
}

void Outline::cut(const Pose& a, const Pose& b) {
    pieces_.push_back({0.0, (b.origin - a.origin).length(), 0.0, false, a, b, 1.0});
}

std::vector<Outline> outlines(const OvalTrack& track, double lateral) {
    if (track.arena && lateral < 0.0) {
        return {};
    }
    const std::vector<OvalTrack::Loop> loops = track.loops(track.eight ? kOpening : 0.0);
    std::vector<Outline> all(lateral < 0.0 ? loops.size() : 1);
    for (Outline& line : all) {
        line.track_ = track;
        line.off_ = lateral;
    }
    const auto piece = [](const OvalTrack::Loop& loop, bool backwards) {
        return Outline::Piece{loop.from, loop.to - loop.from, loop.side, backwards, {}, {}, 1.0};
    };
    const auto start = [&](const Outline::Piece& p) { return all[0].on(p, 0.0); };
    const auto end = [&](const Outline::Piece& p) { return all[0].on(p, p.length); };
    if (track.arena) {
        // So much further round the outside that the difference shows.
        for (int half = 0; half < 2; ++half) {
            const double from = half * 0.5 * track.lap_length(), pace = track.turn_radius / (track.turn_radius + lateral);
            all[0].pieces_.push_back({from, track.straight_length, 1.0, false, {}, {}, 1.0});
            all[0].pieces_.push_back({from + track.straight_length, track.turn_length() / pace, 1.0, false, {}, {}, pace});
        }
    } else if (!track.eight) {
        all[0].pieces_.push_back(piece(loops[0], false));
    } else if (lateral < 0.0) {
        for (std::size_t i = 0; i < loops.size(); ++i) {
            const Outline::Piece round = piece(loops[i], false);
            all[i].pieces_.push_back(round);
            all[i].cut(end(round), start(round));
            all[i].middle = {0.0, 0.0, (i == 0 ? -1.0 : 1.0) * track.turn_radius / kDiagonal};
        }
    } else {
        // Once round both: the second loop from its end to its start.
        const Outline::Piece first = piece(loops[0], false), second = piece(loops[1], true);
        all[0].pieces_.push_back(first);
        all[0].cut(end(first), start(second));
        all[0].pieces_.push_back(second);
        all[0].cut(end(second), start(first));
    }
    for (Outline& line : all) {
        for (const Outline::Piece& each : line.pieces_) {
            line.length_ += each.length;
        }
    }
    return all;
}

std::vector<std::array<int, 3>> fill(const std::vector<Vec3>& ring) {
    std::vector<int> left(ring.size());
    std::iota(left.begin(), left.end(), 0);
    const auto at = [&](std::size_t i) -> const Vec3& { return ring[static_cast<std::size_t>(left[i % left.size()])]; };
    const auto turns = [](const Vec3& a, const Vec3& b, const Vec3& c) { return (b - a).cross(c - b).y; };
    std::vector<std::array<int, 3>> all;
    std::size_t i = 0;
    for (std::size_t tried = 0; left.size() > 2 && tried <= left.size();) {
        const std::size_t count = left.size();
        const Vec3 &a = at(i), &b = at(i + 1), &c = at(i + 2);
        // An ear: it turns inwards there, and nothing else is in the way.
        bool ear = turns(a, b, c) > 1e-9;
        for (std::size_t k = 3; ear && k < count; ++k) {
            const Vec3& p = at(i + k);
            ear = turns(a, b, p) < 0.0 || turns(b, c, p) < 0.0 || turns(c, a, p) < 0.0;
        }
        if (!ear) {
            i = (i + 1) % count;
            ++tried;
            continue;
        }
        const std::size_t cut = (i + 1) % count;
        all.push_back({left[i % count], left[cut], left[(i + 2) % count]});
        left.erase(left.begin() + static_cast<std::ptrdiff_t>(cut));
        // On to the next, or they'd all start at the same corner.
        i = (cut > i ? i + 1 : i) % left.size();
        tried = 0;
    }
    return all;
}

std::vector<StraightWall> straight_walls(const OvalTrack& track) {
    std::vector<StraightWall> found;
    const double middle = (track.track_width + track.wall_thickness) * 0.5;
    for (const double lateral : {middle, -middle}) {
        for (const Outline& line : outlines(track, lateral)) {
            for (const Outline::Piece& piece : line.pieces_) {
                if (piece.side == 0.0) {
                    Pose at = line.on(piece, piece.length * 0.5);
                    // The way it runs, which isn't quite across the ends' ways out.
                    at.back = (piece.a.origin - piece.b.origin).normalized();
                    at.right = at.up.cross(at.back).normalized();
                    at.up = at.back.cross(at.right);
                    found.push_back({at, piece.length});
                }
            }
        }
    }
    return found;
}

double OvalTrack::weather_grip() const {
    return raining ? kRainGrip[static_cast<int>(paving)] : 1.0;
}

vehicle::SurfaceGrip TrackGround::made_up(double along, double lateral, Tyres tyres) const {
    using vehicle::Surface;
    const bool snowy = paving == vehicle::Paving::Snow;
    const auto pure = [tyres](Surface it) { return on_tyres(tyres, static_cast<int>(it), vehicle::surface_grip(static_cast<int>(it))); };
    if (std::abs(lateral) > half_width) {
        return pure(snowy ? Surface::DeepSnow : lateral < 0.0 ? Surface::Grass : Surface::LooseDirt);
    }
    const double t = std::clamp((std::abs(lateral - groove_center) - groove_half_width) / std::max(groove_fade, 1e-6), 0.0, 1.0);
    const vehicle::SurfaceGrip firm = vehicle::blend_grip(pure(snowy ? Surface::Snow : Surface::PackedDirt), pure(snowy ? Surface::DeepSnow : Surface::LooseDirt), t * t * (3.0 - 2.0 * t));
    return vehicle::blend_grip(firm, pure(snowy ? Surface::Ice : Surface::Mud), kSlickShare * dampness(along, lateral));
}

vehicle::GroundSample TrackGround::sample(double x, double z, Tyres tyres, double speed) const {
    if (shape.eight || shape.road) {
        const TrackCoords here = on_oval(shape.coords({x, 0.0, z}));
        const Vec3 there = OvalTrack().point_at(here.along, here.lateral);
        x = there.x;
        z = there.z;
    }
    vehicle::GroundSample out = OvalGround::sample(x, z);
    const bool asphalt = out.surface == static_cast<int>(vehicle::Surface::Asphalt);
    if (tyres == Tyres::AllTerrain && !(asphalt && shape.raining)) {
        return out;
    }
    TrackCoords here;
    track_coords(x, z, here.along, here.lateral);
    if (!asphalt) {
        out.grip = made_up(here.along, here.lateral, tyres);
        return out;
    }
    const double wet = shape.raining ? dampness(here.along, here.lateral) : 0.0;
    out.grip = vehicle::blend_grip(on_tyres(tyres, out.surface, out.grip), on_wet_asphalt(tyres, out.grip), wet / kWetThrough);
    out.grip = vehicle::blend_grip(out.grip, on_wet_asphalt(tyres, kStandingWater), wet);
    out.grip.mu *= floating(tyres, wet, speed);
    return out;
}

TrackCoords TrackGround::on_oval(const TrackCoords& here) const {
    if (std::abs(here.lateral) > half_width) {
        return {shape.road ? here.along / shape.lap_length() * OvalTrack().lap_length() : here.along, here.lateral * (shape.eight ? shape.side(here.along) : 1.0)};
    }
    if (!shape.road) {
        return {here.along, shape.lane_of(here)};
    }
    const double most = half_width - 1e-6;
    return {here.along / shape.lap_length() * OvalTrack().lap_length(), std::clamp(shape.lane_of(here), -most, most)};
}

double TrackGround::water(double x, double z) const {
    if (!shape.raining) {
        return 0.0;
    }
    const TrackCoords here = shape.coords({x, 0.0, z});
    const TrackCoords there = on_oval(here);
    return std::abs(here.lateral) > half_width ? 0.0 : dampness(there.along, there.lateral);
}

TrackGround OvalTrack::ground() const {
    TrackGround g;
    g.shape = *this;
    if (arena) {
        g.straight_length = straight_length;
        g.turn_radius = turn_radius;
        g.half_width = track_width * 0.5;
        g.paving = paving;
        g.groove_center = -g.half_width;
        g.groove_half_width = kArenaPacked;
        g.groove_fade = track_width - kArenaPacked;
        if (paving != vehicle::Paving::Asphalt || raining) {
            g.damp_columns = 52;
            g.damp_rows = 268;  // about half a metre each way
            for (int row = 0; row < g.damp_rows; ++row) {
                for (int column = 0; column < g.damp_columns; ++column) {
                    const Vec3 at = flat_point_at((row + 0.5) / g.damp_rows * lap_length(), ((column + 0.5) / g.damp_columns - 0.5) * track_width);
                    double damp = arena_damp(at.x, at.z) * (paving == vehicle::Paving::Snow ? kArenaIce : 1.0);
                    if (raining) {
                        // Laid out from above, or they'd run together in the middle.
                        damp = std::max({damp, rain_puddle(at.z + 200.0, at.x, 400.0, 0.0), kRainSoaks[static_cast<int>(paving)]});
                    }
                    g.damp.push_back(static_cast<float>(damp));
                }
            }
        }
        return g;
    }
    const OvalTrack oval;
    g.straight_length = oval.straight_length;
    g.turn_radius = oval.turn_radius;
    g.half_width = track_width * 0.5;
    g.paving = paving;
    if (paving == vehicle::Paving::Asphalt && !raining) {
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
    if (raining) {
        const vehicle::OvalGround watered = g;  // by the truck, before it began
        g.damp_columns = kRainColumns;
        g.damp_rows = kRainRows;
        g.damp.clear();
        for (int row = 0; row < g.damp_rows; ++row) {
            const double along = (row + 0.5) / g.damp_rows * oval.lap_length();
            const double here = along / oval.lap_length() * lap_length();
            const double banked = road ? course().banked(here) : oval.bank_slope(along) / oval.bank_slope(oval.straight_length + 0.5 * oval.turn_length());
            for (int column = 0; column < g.damp_columns; ++column) {
                const double lateral = ((column + 0.5) / g.damp_columns * 2.0 - 1.0) * g.half_width;
                const double old = paving == vehicle::Paving::Clay ? watered.dampness(along, lateral) : 0.0;
                const double up = road ? std::clamp((lateral - kGrooveLane + course().line(here)) / g.half_width, -1.0, 1.0) * side(here) : lateral / g.half_width;
                g.damp.push_back(static_cast<float>(std::max({old, rain_puddle(here, lateral, lap_length(), -up * banked), kRainSoaks[static_cast<int>(paving)]})));
            }
        }
    }
    return g;
}

}  // namespace dh::port
