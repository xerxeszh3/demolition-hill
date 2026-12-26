// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/line_driver.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {
constexpr double kLookNear = 6.0;         // m ahead at a standstill
constexpr double kLookPerSpeed = 0.5;     // s of travel on top
constexpr double kSteerGain = 2.2;        // wheel per radian off the line
constexpr double kThrottleGain = 0.6;     // pedal per m/s short of the target
constexpr double kBrakeGain = 0.35;
constexpr double kFoundAgain = 20.0;      // m from where it left its way
constexpr double kCoastBand = 0.5;        // m/s over the target before braking
}  // namespace

GroundPlane ground_under(const OvalTrack& track, const Vec3& point) {
    const TrackCoords at = track.coords(point);
    const Pose pose = track.pose_at(at.along, at.lateral);
    return {pose.origin, pose.up};
}

vehicle::DriverInput LineDriver::update(const OvalTrack& track, const Chassis& car, const BodyState& body) {
    const TrackCoords here = track.coords(body.pose.origin, along_);
    along_ = here.along;
    const double speed = std::max(car.ground_speed(), 0.0);
    const double look = here.along + kLookNear + kLookPerSpeed * speed;
    const Vec3 aim = track.point_at(look, track.lane_at(look, lateral)) - body.pose.origin;
    const Vec3 local = body.pose.to_local_direction(aim);
    vehicle::DriverInput input;
    input.steer = std::clamp(std::atan2(local.x, -local.z) * kSteerGain, -1.0, 1.0);
    const double gain = tyre_gain(car.tyres, track.paving, track.raining);
    const double spare = track.corner_speed_limit(here.along, here.lateral, 0.6 * gain, 5.0 * gain) * pace - speed;
    input.throttle = std::clamp(spare * kThrottleGain, 0.0, 1.0);
    input.brake = std::clamp((-spare - kCoastBand) * kBrakeGain, 0.0, 1.0);
    return input;
}

bool LapClock::update(double along, double lap_length, double dt) {
    time_ += dt;
    const double off = std::abs(std::remainder(along - from_, lap_length));
    astray_ = from_ >= 0.0 && off > (astray_ ? kFoundAgain : lap_length * 0.25);
    if (astray_) {
        return false;
    }
    if (from_ >= 0.0) {
        covered_ += std::remainder(along - from_, lap_length);
    } else {
        covered_ = std::remainder(along, lap_length);
    }
    from_ = along;
    if (covered_ < lap_length) {
        return false;
    }
    covered_ -= lap_length;
    last_ = time_;
    time_ = 0.0;
    ++laps_;
    return true;
}

}  // namespace dh::port
