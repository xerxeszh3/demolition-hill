// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/race_driver.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace dh::port {
namespace {

// Traffic, as in game/scripts/vehicle/traffic.gd.
constexpr double kScanSeconds = 0.05;
constexpr double kLaneSeconds = 0.15;
constexpr double kLanes[] = {-5.6, -4.2, -2.8, -1.4, 0.0, 1.4, 2.8, 4.2, 5.6};
constexpr double kCarLength = 5.4;
constexpr double kCarWidth = 2.0;
constexpr double kPassingRoom = 3.0;  // m, centre to centre
constexpr double kLookAhead = 45.0;

// Steering and pedals, as LineDriver does it.
constexpr double kLookNear = 6.0;
constexpr double kLookPerSpeed = 0.5;
constexpr double kSteerGain = 2.2;
constexpr double kThrottleGain = 0.6;
constexpr double kBrakeGain = 0.35;
constexpr double kCoastBand = 0.5;
constexpr double kLaneChange = 2.2;  // m/s sideways when changing lanes
constexpr double kWideSlack = 0.8;   // m outside its line before a car lifts off
constexpr double kWideLift = 1.5;    // m/s slower per metre beyond that
constexpr double kChordCut = 0.9;    // m inside its aim a car settles in a bend, aiming along the chord
constexpr double kWallRoom = 2.6;    // m from the car's middle to a wall before it steers off
constexpr double kWallSteer = 0.35;  // wheel per metre closer than that

// Beyond the packed groove the dirt is looser and holds less.
constexpr double kGrooveGrip = 0.6;
constexpr double kLooseGrip = 0.46;

// The eight's crossing.
constexpr double kCrossingFrom = 45.0;     // m before it that cars look out for each other
constexpr double kPointOfNoReturn = 9.0;   // m; from here on it's best to get it over with
constexpr double kClearedBy = 7.0;         // m past it a car is out of the way
constexpr double kCrossingMargin = 0.85;   // s between two cars' middles

double sign(double v) { return v > 0.0 ? 1.0 : (v < 0.0 ? -1.0 : 0.0); }

double smoothstep(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// Radians from the nose to `point`, + = to the right.
double bearing(const Pose& pose, const Vec3& point) {
    const Vec3 local = pose.to_local_direction(point - pose.origin);
    return std::atan2(local.x, -local.z);
}

}  // namespace

void Traffic::look(const OvalTrack& track, const BodyState& me, double speed, const std::vector<SeenCar>& others,
                   double dt) {
    lane_left_ -= dt;
    scan_left_ -= dt;
    if (scan_left_ > 0.0) {
        return;
    }
    scan_left_ += kScanSeconds;
    near_.clear();
    const TrackCoords here = track.coords_facing(me.pose.origin, -me.pose.back);
    my_lateral_ = here.lateral;
    my_speed_ = speed;
    braking_ = track.paving == vehicle::Paving::Snow ? 1.8 : 3.0;
    for (const SeenCar& other : others) {
        const Vec3 at = me.pose.to_local_direction(other.pose.origin - me.pose.origin);
        if (std::abs(at.x) > 12.0 || at.z > 10.0 || at.z < -kLookAhead || std::abs(at.y) > 2.0) {
            continue;
        }
        const TrackCoords there = track.coords_facing(other.pose.origin, -other.pose.back);
        Near seen;
        seen.ahead = -at.z;
        seen.right = at.x;
        seen.speed = -other.velocity.dot(me.pose.back);
        seen.drift = (other.velocity - me.linear_velocity).dot(me.pose.right);
        seen.gap = std::remainder(there.along - here.along, track.lap_length());
        seen.lateral = there.lateral;
        near_.push_back(seen);
    }
}

double Traffic::pick_lane(double preferred, double keep_off) {
    if (near_.empty() && std::isnan(keep_off)) {
        return lane_ = preferred;
    }
    if (lane_left_ > 0.0) {
        return lane_;
    }
    lane_left_ = kLaneSeconds;
    const double speed = std::max(my_speed_, 4.0);
    const double before = lane_;
    double best = std::numeric_limits<double>::infinity();
    const auto consider = [&](double lane) {
        double cost = std::abs(lane - preferred) * 0.35 + std::abs(lane - my_lateral_) * 0.25 + std::abs(lane - before) * 0.25;
        cost += std::isnan(keep_off) ? 0.0 : std::max(4.5 - std::abs(lane - keep_off), 0.0) * 6.0;
        for (const Near& other : near_) {
            if (std::abs(other.gap) < kCarLength + 1.0) {
                // Alongside: its lane is taken, and so is everything past it.
                if (sign(lane - my_lateral_) == sign(other.lateral - my_lateral_) &&
                    std::abs(lane - my_lateral_) > std::abs(other.lateral - my_lateral_) - kPassingRoom) {
                    cost += 8.0;
                }
            } else if (other.gap > 0.0) {
                const double overlap =
                    std::clamp(1.0 - (std::abs(lane - other.lateral) - kCarWidth) / (kPassingRoom - kCarWidth), 0.0, 1.0);
                // Only cars we'd reach soon matter; wrecks and strays the most.
                const double reach = other.gap / std::max(speed - std::max(other.speed, 0.0), 0.5);
                cost += overlap * std::clamp(6.0 / std::max(reach, 0.6), 0.3, 8.0);
            }
        }
        if (cost < best) {
            best = cost;
            lane_ = lane;
        }
    };
    consider(preferred);
    for (const double lane : kLanes) {
        consider(lane);
    }
    return lane_;
}

double Traffic::limit_speed(double desired) const {
    const double speed = std::max(my_speed_, 0.0);
    for (const Near& seen : near_) {
        const double gap = seen.ahead - kCarLength;
        if (seen.ahead < 2.0) {
            continue;
        }
        // Where it will be across our nose by the time we get there.
        const double closing = std::max(speed - seen.speed, 0.5);
        const double across = seen.right + seen.drift * std::clamp(gap / closing, 0.0, 1.0);
        if (std::min(std::abs(across), std::abs(seen.right)) > kCarWidth + 0.3) {
            continue;
        }
        // Fast enough to arrive at a car's gap with the brakes comfortably on.
        const double theirs = std::max(seen.speed, 0.0);
        const double safe = gap > 2.0 ? theirs + std::sqrt(2.0 * braking_ * (gap - 2.0)) : theirs - (2.0 - gap);
        // Keep rolling behind something parked, to be able to steer round it.
        desired = std::min(desired, std::max(safe, 2.5));
    }
    return desired;
}

double Traffic::mind_crossing(const OvalTrack& track, const TrackCoords& here, double speed, const std::vector<SeenCar>& others,
                              double nerve, double desired) {
    const double to = -track.past_crossing(here.along);
    if (to < kPointOfNoReturn || to > kCrossingFrom) {
        return desired;
    }
    const double margin = kCrossingMargin * (1.0 - nerve);
    const double mine = to / std::max(speed, 3.0);
    for (const SeenCar& other : others) {
        const TrackCoords there = track.coords_facing(other.pose.origin, -other.pose.back);
        const double theirs_to = -track.past_crossing(there.along);
        const double pace = -other.velocity.dot(other.pose.back);
        if (std::abs(std::remainder(there.along - here.along, track.lap_length())) < track.lap_length() * 0.25 ||
            theirs_to < -kClearedBy || theirs_to > kCrossingFrom || std::abs(there.lateral) > track.track_width * 0.5 || pace < 2.0) {
            continue;  // on our own road, past it, or not coming
        }
        const double theirs = theirs_to / std::max(pace, 3.0);
        if (theirs <= mine && mine - theirs < margin) {
            desired = std::min(desired, std::max(to / std::max(theirs + margin, 0.3), 4.0));
        }
    }
    return desired;
}

double Traffic::guard_steer(double steer, double hold) const {
    for (const Near& seen : near_) {
        if (std::abs(seen.ahead) > kCarLength) {
            continue;
        }
        const double side = sign(seen.right);
        // Closing on each other sideways eats the room before we get there.
        const double room = std::abs(seen.right) - kCarWidth + seen.drift * side * 0.4;
        if (room < 1.5) {
            const double most = std::clamp(room * 0.25 - 0.08, -0.25, 0.3);
            steer = side > 0.0 ? std::min(steer, hold + most) : std::max(steer, hold - most);
        }
    }
    return steer;
}

void RaceDriver::was_reset() {
    stuck_for_ = 0.0;
    no_progress_for_ = 0.0;
    blocked_for_ = 0.0;
    reverse_left_ = 0.0;
    turn_side_ = 0.0;
    last_speed_ = 0.0;
    last_ = {};
    started_ = false;
}

vehicle::DriverInput RaceDriver::update(const OvalTrack& track, const Chassis& car, const BodyState& body,
                                        const std::vector<SeenCar>& others, double dt) {
    const TrackCoords here = started_ ? track.coords(body.pose.origin, along_) : track.coords_facing(body.pose.origin, -body.pose.back);
    along_ = here.along;
    const double speed = car.ground_speed();
    if (!started_) {
        started_ = true;
        line_ = here.lateral;
        progress_at_ = here.along;
    }
    stuck_for_ = body.linear_velocity.length() > 0.7 ? 0.0 : stuck_for_ + dt;
    // Only the way forward counts: backing down the track is going nowhere.
    const double gained = std::remainder(here.along - progress_at_, track.lap_length());
    if (gained > 8.0 || std::abs(gained) > track.lap_length() * 0.25) {
        progress_at_ = here.along;
        no_progress_for_ = 0.0;
    } else {
        no_progress_for_ += dt;
    }

    traffic_.look(track, body, speed, others, dt);
    vehicle::DriverInput out;
    if (!unstick(track, body, here, speed, dt, out)) {
        const double ahead = std::max(speed, 0.0);
        const double look = here.along + kLookNear + kLookPerSpeed * ahead;
        const double lane = traffic_.pick_lane(favourite_lane * track.swing(look), keep_off);
        line_ += std::clamp(lane - line_, -kLaneChange * dt, kLaneChange * dt);
        const double turn = track.turn_side(here.along);
        const double outward = track.side(here.along);
        const bool bends = track.distance_to_turn(here.along) <= 0.0;
        // What it'll have taken to the inside by the time it gets to the turn.
        const double inside = std::min(here.lateral * turn, line_ * turn);
        const double grip = kGrooveGrip + (kLooseGrip - kGrooveGrip) * smoothstep(1.0, 4.5, std::max({here.lateral * outward, line_ * outward, lane * outward}));
        double desired = track.corner_speed_limit(here.along, (track.eight && !bends ? std::min(inside, favourite_lane) : inside) * turn, grip) * pace;
        if (bends) {
            desired -= std::max((here.lateral - line_) * turn - kWideSlack, 0.0) * kWideLift;
        }
        desired = Traffic::mind_crossing(track, here, ahead, others, nerve, desired);
        desired = traffic_.limit_speed(std::min(desired, top_speed));
        const double spare = desired - ahead;
        const double wide = bends ? kChordCut * turn : 0.0;
        const double hold = std::clamp(bearing(body.pose, track.point_at(look, here.lateral + wide)) * kSteerGain, -1.0, 1.0);
        double steer = traffic_.guard_steer(bearing(body.pose, track.point_at(look, line_)) * kSteerGain, hold);
        // A wall gives less than a neighbour does.
        const double close = std::abs(here.lateral) - (track.track_width * 0.5 - kWallRoom);
        if (close > 0.0) {
            steer = here.lateral > 0.0 ? std::min(steer, hold - close * kWallSteer) : std::max(steer, hold + close * kWallSteer);
        }
        out.steer = std::clamp(steer, -1.0, 1.0);
        out.throttle = std::clamp(spare * kThrottleGain, 0.0, 1.0);
        out.brake = std::clamp((-spare - kCoastBand) * kBrakeGain, 0.0, 1.0);
        if (ahead < 1.0) {
            out.brake = 0.0;  // standing still it would select reverse
        }
    }
    last_ = out;
    return out;
}

// The way out of trouble of game/scripts/vehicle/chaser_driver.gd.
bool RaceDriver::unstick(const OvalTrack& track, const BodyState& body, const TrackCoords& here, double speed, double dt,
                         vehicle::DriverInput& out) {
    const double off = bearing(body.pose, body.pose.origin + track.point_at(here.along + 3.0) - track.point_at(here.along)) * 180.0 / kPi;
    if (reverse_left_ > 0.0) {
        // Seconds of actually backing up: scrabbling uphill doesn't count in full.
        const double backing = -speed;
        reverse_left_ -= dt * (backing > 0.8 ? 1.0 : 0.4);
        last_speed_ = speed;
        // Straight out first: full lock scrubs off what little pull there is.
        out.brake = 1.0;
        out.steer = -reverse_steer_ * std::clamp(backing, 0.0, 1.0);
        return true;
    }
    const bool gaining = (speed - last_speed_) / dt > 0.5;
    last_speed_ = speed;
    // Pushing without picking up speed: the nose is against something.
    blocked_for_ = last_.throttle > 0.25 && speed < 1.0 && !gaining ? blocked_for_ + dt : 0.0;
    if (blocked_for_ > 1.2) {
        blocked_for_ = 0.0;
        reverse_left_ = 1.6;
        reverse_steer_ = std::abs(last_.steer) > 0.2 ? sign(last_.steer) : 1.0;
        return false;
    }
    if (turn_side_ == 0.0 && std::abs(off) > 110.0 && std::abs(speed) < 4.0) {
        // Turn over the wider part of the track, not into the near wall.
        const double toward = body.pose.right.dot(track.pose_at(here.along).right);
        const double side = -sign(here.lateral * toward);
        turn_side_ = side != 0.0 ? side : 1.0;
    }
    if (turn_side_ != 0.0) {
        if (std::abs(off) < 60.0) {
            turn_side_ = 0.0;
            line_ = here.lateral;
        } else {
            out.throttle = 0.5;
            out.steer = turn_side_;
            return true;
        }
    }
    return false;
}

TrackCoords grid_slot(int slot, int count) {
    constexpr double kRow = 8.0;     // m between rows
    constexpr double kStagger = 4.0;  // m the outside car stands back
    constexpr double kBackRow = 24.0;  // m past the line
    const int rows = (count + 1) / 2;
    const bool outside = slot % 2 == 1;
    return {kBackRow + kRow * (rows - 1 - slot / 2) - (outside ? kStagger : 0.0), outside ? 1.6 : -3.0};
}

TrackCoords grid_slot(const OvalTrack& track, int slot, int count) {
    if (!track.eight) {
        return grid_slot(slot, count);
    }
    constexpr double kFront = 7.0, kRow = 8.0, kStagger = 4.0;  // m
    const bool outside = slot % 2 == 1;
    return {track.lap_length() - kFront - kRow * (slot / 2) - (outside ? kStagger : 0.0), outside ? 1.6 : -3.0};
}

double clearest_lane(const OvalTrack& track, double along, const std::vector<SeenCar>& others) {
    double best = -1.0;
    double lane = 0.0;
    for (const double at : {-2.8, 0.0, 2.8, -5.6, 5.6}) {
        double room = 12.0;  // anything further off is no trouble
        for (const SeenCar& other : others) {
            room = std::min(room, (other.pose.origin - track.point_at(along, at)).length());
        }
        if (room > best + 0.01) {
            best = room;
            lane = at;
        }
    }
    return lane;
}

}  // namespace dh::port
