// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dh/port/chassis.hpp"
#include "dh/port/oval_track.hpp"

namespace dh::port {

// The track under a point, as the plane a wheel would stand on.
struct GroundPlane {
    Vec3 point;
    Vec3 normal;
};
GroundPlane ground_under(const OvalTrack& track, const Vec3& point);

// Follows the groove round the oval with nobody at the wheel, for test runs.
// Gives raw pedals and wheel, so the driving aids still belong after it.
class LineDriver {
public:
    double lateral = -2.16;  // m off the centreline, + = outside: the middle of the groove
    double pace = 0.95;      // share of the track's sensible corner speed

    vehicle::DriverInput update(const OvalTrack& track, const Chassis& car, const BodyState& body);

private:
    double along_ = 0.0;
};

// Counts laps from positions along the lap: one each time the line is crossed.
class LapClock {
public:
    // Returns true on the tick a lap is completed. Being somewhere else all of
    // a sudden is no way to cover ground: who takes the wrong road at the
    // eight's crossing gets nothing until they're back where they left theirs.
    bool update(double along, double lap_length, double dt);
    bool astray() const { return astray_; }
    double along() const { return from_; }  // m, where it last was on its way

    int laps() const { return laps_; }
    double last_lap() const { return last_; }  // s
    double current() const { return time_; }   // s
    double progress(double lap_length) const { return laps_ * lap_length + covered_; }  // m since the line, for places

private:
    bool astray_ = false;
    double from_ = -1.0;
    double covered_ = 0.0;  // m past the line, below 0 when starting behind it
    double time_ = 0.0;
    double last_ = 0.0;
    int laps_ = 0;
};

}  // namespace dh::port
