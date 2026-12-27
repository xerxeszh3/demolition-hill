// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <memory>
#include <vector>

#include "dh/port/vec.hpp"
#include "dh/port/tyres.hpp"
#include "dh/vehicle/surface.hpp"

namespace dh::port {

struct TrackCoords {
    double along = 0.0;    // m along the lap from the start line
    double lateral = 0.0;  // m off the centreline, + = to the right, measured on the map; that's outside on the oval
};

struct TrackGround;
struct OwnTrack;
class Road;

// The shape of the oval: two straights joined by banked half circles, run
// counter-clockwise. The same maths as game/scripts/track/oval_track.gd.
//
// With `eight` the straights cross in the middle, level and at a right angle,
// and each leads round three quarters of a circle: the first to the right, the
// second to the left. Its lap is as long as the oval's.
//
// An `arena` is a small level oval with nothing in the middle: it's as wide as
// its turns, so their inner edge is a line the two halves share.
//
// A `road` bends both ways (see road.hpp), and its packed groove follows the
// racing line from one side to the other.
class OvalTrack {
public:
    static OvalTrack figure_eight(vehicle::Paving paving = vehicle::Paving::Clay);
    static OvalTrack derby_arena(vehicle::Paving paving = vehicle::Paving::Clay);
    static OvalTrack road_course(vehicle::Paving paving = vehicle::Paving::Clay);
    // The long one of the arcade races: a road too, only another and wider.
    static OvalTrack county_loop(vehicle::Paving paving = vehicle::Paving::Clay);

    // One that somebody has drawn (own_track.hpp). If it can't be raced it's the road course.
    static OvalTrack own(const OwnTrack& drawn, vehicle::Paving paving = vehicle::Paving::Clay);

    bool eight = false;
    bool arena = false;
    bool road = false;
    int circuit = 0;  // which one, see Road::course
    std::shared_ptr<const Road> made;  // unless it's a drawn one: then this
    const Road& course() const;
    vehicle::Paving paving = vehicle::Paving::Clay;
    bool raining = false;  // not on snow
    double straight_length = 100.0;
    double turn_radius = 32.0;
    double track_width = 18.0;
    double bank_angle = 10.0;  // degrees, before the surface's share
    double wall_height = 1.1;
    double wall_thickness = 0.7;

    double turn_length() const { return (eight ? 1.5 : 1.0) * kPi * turn_radius; }
    double lap_length() const { return lap_ > 0.0 ? lap_ : 2.0 * straight_length + 2.0 * turn_length(); }
    double banking() const;                 // degrees on this surface
    double bank_slope(double along) const;  // metres up per metre outward
    double crest() const { return track_width * 0.5 + wall_thickness + 0.2; }
    double height_at(double along, double lateral) const;
    Vec3 point_at(double along, double lateral = 0.0) const;
    // On the ground facing the direction of travel, tilted with the slope.
    Pose pose_at(double along, double lateral = 0.0) const;
    TrackCoords coords(const Vec3& point) const;
    // Where the eight crosses a point is on two pieces of the lap at once: the
    // one nearest to `near_along`, or the one that leads the way `ahead` points.
    TrackCoords coords(const Vec3& point, double near_along) const;
    TrackCoords coords_facing(const Vec3& point, const Vec3& ahead) const;

    // Where a lane of the oval's (m off the centreline, its groove is at
    // kGrooveLane) runs on this track, and the lane something's in.
    static constexpr double kGrooveLane = -2.16;
    double lane_at(double along, double lane) const;
    double lane_of(const TrackCoords& at) const;
    // How far out of the groove that is, as if it were towards the oval's outside.
    double loose_at(double along, double lateral) const;

    struct Turn {
        double from, length, radius, side;  // m along, m, m, +1 = outside is on the right
    };
    std::vector<Turn> turns() const;
    // Where there's a grandstand: the middle of the road in front of it, its
    // right pointing at the seats.
    struct Stand {
        Pose at;
        double length;
    };
    std::vector<Stand> stands() const;

    // The rest is for the eight; on the oval outside is always to the right.
    // Which way is outside of the turn this piece belongs to (+1 = right), and
    // of the turn it leads to: they differ from the crossing to the turn.
    double side(double along) const;
    double turn_side(double along) const;
    // The same, but fading to 0 over the crossing, where the groove goes from
    // one side to the other.
    double swing(double along) const;
    double past_crossing(double along) const;  // m past the nearest one, - before it; far off on the oval
    // As if the straight went on for ever: 0 is the first, 1 the second.
    TrackCoords on_straight(const Vec3& point, int which) const;
    bool by_crossing(const Vec3& point) const;
    bool walled(double along) const;  // not on the crossing
    // On the road course, side() is the bank's and swing() isn't of any use.
    // The pieces of the lap that keep `edge` metres away from the crossing's
    // middle: the whole lap, or the eight's two loops.
    struct Loop {
        double from, to;  // m along; `to` may be past the end of the lap
        double side;
    };
    std::vector<Loop> loops(double edge) const;
    double reach_ahead() const;  // m from the middle to the centreline's furthest point north or south
    double distance_to_turn(double along) const;
    double corner_speed_limit(double along, double lateral = 0.0, double grip = 0.6, double braking = 5.0) const;

    // What the weather leaves of the grip there'd be, on average.
    double weather_grip() const;
    // Where the grip is (packed groove, loose cushion, damp patches, puddles).
    TrackGround ground() const;

private:
    Vec3 flat_point_at(double along, double lateral) const;
    double lap_ = 0.0;  // when it's no two straights and two turns
    std::vector<TrackCoords> pieces_under(const Vec3& point) const;
};

// A piece of wall that doesn't follow the track but cuts a corner of the
// eight's crossing. `middle` is on the ground, its x across the wall.
struct StraightWall {
    Pose middle;
    double length = 0.0;
};
std::vector<StraightWall> straight_walls(const OvalTrack& track);

// A line right round, for whatever stands along the track: walls, fences,
// lights. At the eight's crossing it cuts the corners.
class Outline {
public:
    double length() const { return length_; }
    // Standing on the ground, x pointing away from what the line goes round.
    Pose at(double s) const;
    // About a metre apart along the lap, with every corner among them. The lines of one
    // track all have as many, side by side.
    std::vector<double> stops() const;
    Vec3 middle;  // of what it goes round

private:
    friend std::vector<Outline> outlines(const OvalTrack& track, double lateral);
    friend std::vector<StraightWall> straight_walls(const OvalTrack& track);
    struct Piece {
        double from = 0.0, length = 0.0;
        double side = 0.0;  // 0 cuts a corner, from `a` to `b`
        bool backwards = false;
        Pose a, b;
        double pace = 1.0;  // m along the lap for each of its own
    };
    void cut(const Pose& a, const Pose& b);
    Pose on(const Piece& piece, double s) const;

    OvalTrack track_;
    double off_ = 0.0;
    double length_ = 0.0;
    std::vector<Piece> pieces_;
};
// The line `lateral` metres outside the centreline, or the ones (the eight has
// two) that far inside. An arena has no inside.
std::vector<Outline> outlines(const OvalTrack& track, double lateral);
// The level ground in such a ring that's gone round the way the cars go, as triangles.
std::vector<std::array<int, 3>> fill(const std::vector<Vec3>& ring);

// native/core only knows the oval, so the others ask it about the spot that
// lies at the same place in the lap there.
// Nor does it know wet asphalt.
struct TrackGround : vehicle::OvalGround {
    OvalTrack shape;
    // As those tyres have it, going over it at `speed` (m/s).
    vehicle::GroundSample sample(double x, double z, Tyres tyres = Tyres::AllTerrain, double speed = 0.0) const;
    // The grip at a place on the oval that isn't asphalt, put together from
    // what's there: native/core's own for the all-terrains.
    vehicle::SurfaceGrip made_up(double along, double lateral, Tyres tyres) const;
    // Of the rain that stands on the ground there: 0 none .. 1 a deep puddle.
    double water(double x, double z) const;
    // The same place on the oval.
    TrackCoords on_oval(const TrackCoords& here) const;
};

}  // namespace dh::port
