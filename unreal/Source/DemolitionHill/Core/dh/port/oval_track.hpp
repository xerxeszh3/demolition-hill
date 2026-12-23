// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dh/port/vec.hpp"
#include "dh/vehicle/surface.hpp"

namespace dh::port {

struct TrackCoords {
    double along = 0.0;    // m along the lap from the start line
    double lateral = 0.0;  // m off the centreline, + = outside, measured on the map
};

// The shape of the oval: two straights joined by banked half circles, run
// counter-clockwise. The same maths as game/scripts/track/oval_track.gd.
class OvalTrack {
public:
    vehicle::Paving paving = vehicle::Paving::Clay;
    double straight_length = 100.0;
    double turn_radius = 32.0;
    double track_width = 18.0;
    double bank_angle = 10.0;  // degrees, before the surface's share
    double wall_height = 1.1;
    double wall_thickness = 0.7;

    double lap_length() const { return 2.0 * straight_length + 2.0 * kPi * turn_radius; }
    double banking() const;                 // degrees on this surface
    double bank_slope(double along) const;  // metres up per metre outward
    double crest() const { return track_width * 0.5 + wall_thickness + 0.2; }
    double height_at(double along, double lateral) const;
    Vec3 point_at(double along, double lateral = 0.0) const;
    // On the ground facing the direction of travel, tilted with the slope.
    Pose pose_at(double along, double lateral = 0.0) const;
    TrackCoords coords(const Vec3& point) const;
    double distance_to_turn(double along) const;
    double corner_speed_limit(double along, double lateral = 0.0, double grip = 0.6, double braking = 5.0) const;

    // Where the grip is (packed groove, loose cushion, damp patches).
    vehicle::OvalGround ground() const;

private:
    Vec3 flat_point_at(double along, double lateral) const;
};

}  // namespace dh::port
