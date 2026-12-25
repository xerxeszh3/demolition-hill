// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/oval_track.hpp"

#include <algorithm>
#include <iterator>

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

OvalTrack OvalTrack::figure_eight(vehicle::Paving paving) {
    OvalTrack it;
    const double lap = it.lap_length();
    it.paving = paving;
    it.eight = true;
    it.turn_radius = lap / (4.0 + 3.0 * kPi);
    it.straight_length = 2.0 * it.turn_radius;
    return it;
}

double OvalTrack::past_crossing(double along) const {
    return eight ? std::remainder(along - straight_length * 0.5, lap_length() * 0.5) : 1e9;
}

double OvalTrack::side(double along) const {
    const double d = wrap(along - straight_length * 0.5, lap_length());
    return eight && d < lap_length() * 0.5 ? -1.0 : 1.0;
}

double OvalTrack::turn_side(double along) const {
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
    return eight ? turn_radius * (1.0 + 1.0 / kDiagonal) : straight_length * 0.5 + turn_radius;
}

double OvalTrack::banking() const {
    return bank_angle * kPavingBank[static_cast<int>(paving)];
}

double OvalTrack::bank_slope(double along) const {
    if (banking() <= 0.0) {
        return 0.0;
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
    const double d = wrap(along, straight_length + turn_length());
    return d < straight_length ? straight_length - d : 0.0;
}

double OvalTrack::corner_speed_limit(double along, double lateral, double grip, double braking) const {
    grip *= kPavingGrip[static_cast<int>(paving)];
    braking *= kPavingGrip[static_cast<int>(paving)];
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
    Pose pose = track_.pose_at(piece.from + (piece.backwards ? piece.length - s : s), off_ * piece.side);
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
        const int steps = piece.side == 0.0 ? 7 : static_cast<int>(std::ceil(piece.length));
        for (int i = 1; i <= steps; ++i) {
            all.push_back(from + piece.length * i / steps);
        }
        from += piece.length;
    }
    all.back() = std::nextafter(length_, 0.0);  // the end, and not the start again
    return all;
}

void Outline::cut(const Pose& a, const Pose& b) {
    pieces_.push_back({0.0, (b.origin - a.origin).length(), 0.0, false, a, b});
}

std::vector<Outline> outlines(const OvalTrack& track, double lateral) {
    const std::vector<OvalTrack::Loop> loops = track.loops(track.eight ? kOpening : 0.0);
    std::vector<Outline> all(lateral < 0.0 ? loops.size() : 1);
    for (Outline& line : all) {
        line.track_ = track;
        line.off_ = lateral;
    }
    const auto piece = [](const OvalTrack::Loop& loop, bool backwards) {
        return Outline::Piece{loop.from, loop.to - loop.from, loop.side, backwards, {}, {}};
    };
    const auto start = [&](const Outline::Piece& p) { return all[0].on(p, 0.0); };
    const auto end = [&](const Outline::Piece& p) { return all[0].on(p, p.length); };
    if (!track.eight) {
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

vehicle::GroundSample TrackGround::sample(double x, double z) const {
    if (!shape.eight) {
        return OvalGround::sample(x, z);
    }
    const TrackCoords here = shape.coords({x, 0.0, z});
    OvalTrack oval;
    const bool on = std::abs(here.lateral) <= half_width;
    const Vec3 there = oval.point_at(here.along, here.lateral * (on ? shape.swing(here.along) : shape.side(here.along)));
    return OvalGround::sample(there.x, there.z);
}

TrackGround OvalTrack::ground() const {
    TrackGround g;
    g.shape = *this;
    const OvalTrack oval;
    g.straight_length = oval.straight_length;
    g.turn_radius = oval.turn_radius;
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
