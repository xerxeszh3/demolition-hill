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
constexpr double kWideRoll = 5.0;    // m/s it keeps, to get back there at all
constexpr double kChordCut = 0.9;    // m inside its aim a car settles in a bend, aiming along the chord
constexpr double kWallRoom = 2.6;    // m from the car's middle to a wall before it steers off
constexpr double kWallSteer = 0.35;  // wheel per metre closer than that
constexpr double kWallLift = 2.4;     // m from it, where it starts to lift for being there...
constexpr double kWallSoon = 0.7;     // ... in as many seconds

// Beyond the packed groove the dirt is looser and holds less.
constexpr double kGrooveGrip = 0.6;
constexpr double kLooseGrip = 0.46;

// The eight's crossing.
constexpr double kCrossingFrom = 45.0;     // m before it that cars look out for each other
constexpr double kPointOfNoReturn = 9.0;   // m; from here on it's best to get it over with
constexpr double kClearedBy = 7.0;         // m past it a car is out of the way
constexpr double kCrossingMargin = 0.85;   // s between two cars' middles

// Rough driving: what `rough` 1 makes of it.
constexpr double kPush = 3.5;           // m/s faster than the car in front, when up against it
constexpr double kTightRoom = 2.2;      // m, centre to centre, where it still sees a way past
constexpr double kReachAhead = 12.0;    // m, nose to tail and some: a car to go after
constexpr double kReachBeside = 4.0;    // m
constexpr double kShoveSteer = 0.4;     // wheel, beyond what the bend takes
constexpr double kShoveFrom = 7.0;      // m/s; crawling about is no time for it
constexpr double kShoveClear = 3.4;     // m from a wall, heading for it, where it lets go
constexpr double kShoveClearRoad = 4.8;  // the same where the walls come at it from both sides

double sign(double v) { return v > 0.0 ? 1.0 : (v < 0.0 ? -1.0 : 0.0); }

double mix(double a, double b, double t) { return a + (b - a) * t; }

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
    shift_ = track.road ? here.lateral - track.lane_of(here) : 0.0;
    my_lateral_ = here.lateral - shift_;
    my_speed_ = speed;
    braking_ = (track.paving == vehicle::Paving::Snow ? 1.8 : 3.0) * std::min(grip, 1.0);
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
        seen.lateral = track.road ? track.lane_of(there) : there.lateral;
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
    const double passing = mix(kPassingRoom, kTightRoom, rough);
    double best = std::numeric_limits<double>::infinity();
    const auto consider = [&](double lane) {
        double cost = std::abs(lane - preferred) * 0.35 + std::abs(lane - my_lateral_) * 0.25 + std::abs(lane - before) * 0.25;
        cost += std::isnan(keep_off) ? 0.0 : std::max(4.5 - std::abs(lane - keep_off), 0.0) * 6.0;
        for (const Near& other : near_) {
            if (std::abs(other.gap) < kCarLength + 1.0) {
                // Alongside: its lane is taken, and so is everything past it.
                if (sign(lane - my_lateral_) == sign(other.lateral - my_lateral_) &&
                    std::abs(lane - my_lateral_) > std::abs(other.lateral - my_lateral_) - passing) {
                    cost += mix(8.0, 1.5, rough);
                }
            } else if (other.gap > 0.0) {
                const double overlap =
                    std::clamp(1.0 - (std::abs(lane - other.lateral) - kCarWidth) / (passing - kCarWidth), 0.0, 1.0);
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
        consider(lane - shift_);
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
        // A rough one comes right up to it and leans on it, unless it stands still.
        const double theirs = std::max(seen.speed, 0.0);
        const double lean = rough * smoothstep(3.0, 7.0, theirs);
        const double room = 2.0 * (1.0 - lean);
        const double from = theirs + kPush * lean;
        const double safe = gap > room ? from + std::sqrt(2.0 * braking_ * (1.0 + lean) * (gap - room)) : from - (room - gap);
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
        if (room < mix(1.5, 0.5, rough)) {
            const double most = std::clamp(room * 0.25 - 0.08, -0.25, 0.3) + 0.2 * rough;
            steer = side > 0.0 ? std::min(steer, hold + most) : std::max(steer, hold - most);
        }
    }
    return steer;
}

double RaceDriver::dice() {
    dice_ ^= dice_ << 13;
    dice_ ^= dice_ >> 17;
    dice_ ^= dice_ << 5;
    return dice_ / 4294967296.0;
}

// Whoever it shoves now: the nearest just ahead or beside it, for a second or
// two, and then it lets go for a while.
const SeenCar* RaceDriver::pick_on(const OvalTrack& track, const BodyState& body, const TrackCoords& here, double speed,
                                   const std::vector<SeenCar>& others, double dt) {
    if (dice_ == 0) {
        // Every driver its own, by its habits.
        dice_ = 2463534242u ^ static_cast<std::uint32_t>(std::lround(std::abs(favourite_lane) * 100000.0 + pace * 7654321.0));
        dice_ += dice_ == 0 ? 1 : 0;
        rest_ = 1.0 + 5.0 * dice();
    }
    rest_ -= dt;
    shoving_for_ -= dt;
    const SeenCar* found = nullptr;
    // Not into the wall along with them: where it'll be in half a second counts.
    const Pose road = track.pose_at(here.along);
    const double soon = here.lateral + (!track.road ? 0.5 : track.paving == vehicle::Paving::Snow ? 1.2 : 0.7) * body.linear_velocity.dot(road.right);
    const bool clear = std::max(std::abs(here.lateral), std::abs(soon)) < track.track_width * 0.5 - (track.road ? kShoveClearRoad : kShoveClear);
    if (rough > 0.0 && clear && speed > kShoveFrom && std::isnan(keep_off) && std::isinf(top_speed) && (victim_ >= 0 ? shoving_for_ > 0.0 : rest_ <= 0.0)) {
        double nearest = std::numeric_limits<double>::infinity();
        for (const SeenCar& other : others) {
            const Vec3 at = body.pose.to_local(other.pose.origin);
            const bool in_reach = -at.z > -1.5 && -at.z < kReachAhead && std::abs(at.x) < kReachBeside && std::abs(at.y) < 2.0;
            if (!in_reach || !other.alive || other.id < 0 || (victim_ >= 0 && other.id != victim_) || -other.velocity.dot(body.pose.back) < kShoveFrom * 0.7) {
                continue;
            }
            // Not whoever crosses our way on the eight.
            const TrackCoords there = track.coords_facing(other.pose.origin, -other.pose.back);
            if (std::abs(std::remainder(there.along - here.along, track.lap_length())) > 20.0) {
                continue;
            }
            const double distance = at.length();
            if (distance < nearest) {
                nearest = distance;
                found = &other;
            }
        }
    }
    if (found && victim_ < 0) {
        victim_ = found->id;
        shoving_for_ = (1.0 + 1.6 * rough) * (0.7 + 0.6 * dice());
    } else if (!found && victim_ >= 0) {
        victim_ = -1;
        rest_ = mix(14.0, 3.0, rough) * (0.5 + dice());
    }
    return found;
}

void RaceDriver::hold_lane(const OvalTrack& track, const TrackCoords& here) {
    line_ = here.lateral;
    lane_ = track.lane_of(here);
}

void RaceDriver::was_reset() {
    victim_ = -1;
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
        hold_lane(track, here);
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

    const double gain = tyre_gain(car.tyres, track.paving, track.raining) * sticky;
    traffic_.rough = rough;
    traffic_.grip = gain;
    traffic_.look(track, body, speed, others, dt);
    const SeenCar* victim = pick_on(track, body, here, speed, others, dt);
    vehicle::DriverInput out;
    if (!unstick(track, body, here, speed, dt, out)) {
        const double ahead = std::max(speed, 0.0);
        const double look = here.along + kLookNear + kLookPerSpeed * ahead;
        double lane = traffic_.pick_lane(std::isnan(go_for) ? (track.road ? favourite_lane : track.lane_at(look, favourite_lane)) : track.road ? track.lane_of({look, go_for}) : go_for, keep_off);
        double aim = 0.0;  // where it means to be by then
        if (track.road) {
            lane_ += std::clamp(lane - lane_, -kLaneChange * dt, kLaneChange * dt);
            line_ = track.lane_at(here.along, lane_);
            aim = track.lane_at(look, lane_);
            lane = track.lane_at(here.along, lane);
        } else {
            line_ += std::clamp(lane - line_, -kLaneChange * dt, kLaneChange * dt);
            aim = line_;
        }
        const double turn = track.turn_side(here.along);
        const bool bends = track.distance_to_turn(here.along) <= 0.0;
        // What it'll have taken to the inside by the time it gets to the turn.
        const double inside = std::min(here.lateral * turn, line_ * turn);
        const double grip = kGrooveGrip + (kLooseGrip - kGrooveGrip) * smoothstep(1.0, 4.5, std::max({track.loose_at(here.along, here.lateral), track.loose_at(here.along, line_), track.loose_at(here.along, lane)}));
        double desired = track.corner_speed_limit(here.along, (track.eight && !bends ? std::min(inside, favourite_lane) : inside) * turn, grip * gain, 5.0 * gain) * pace;
        if (bends) {
            desired = std::max(desired - std::max((here.lateral - line_) * turn - kWideSlack, 0.0) * kWideLift, std::min(desired, kWideRoll));
        }
        desired = Traffic::mind_crossing(track, here, ahead, others, std::max(nerve, rough), desired);
        desired = std::min(desired, top_speed);
        // Quicker than whoever it's after, but no quicker than the bend allows.
        desired = victim ? std::min(desired, -victim->velocity.dot(body.pose.back) + 3.0 + 4.0 * rough) : traffic_.limit_speed(desired);
        const double spare = desired - ahead;
        const double wide = bends ? kChordCut * turn : 0.0;
        const double follow = track.road ? track.lane_at(look, track.lane_of(here)) : here.lateral;
        const double hold = std::clamp(bearing(body.pose, track.point_at(look, follow + wide)) * kSteerGain, -1.0, 1.0);
        double steer = traffic_.guard_steer(bearing(body.pose, track.point_at(look, aim)) * kSteerGain, hold);
        if (victim) {
            // At their tail, where a push turns them round.
            const Vec3 at = victim->pose.origin + victim->pose.back * 1.6 + (victim->velocity - body.linear_velocity) * 0.25;
            const double most = kShoveSteer * (0.5 + 0.5 * rough);
            steer = std::clamp(bearing(body.pose, at) * kSteerGain, hold - most, hold + most);
            hold_lane(track, here);
        }
        // A wall gives less than a neighbour does.
        const double close = std::abs(here.lateral) - (track.track_width * 0.5 - kWallRoom);
        if (close > 0.0) {
            steer = here.lateral > 0.0 ? std::min(steer, hold - close * kWallSteer) : std::max(steer, hold + close * kWallSteer);
        }
        out.steer = std::clamp(steer, -1.0, 1.0);
        out.throttle = std::clamp(spare * kThrottleGain, 0.0, 1.0);
        out.brake = std::clamp((-spare - kCoastBand) * kBrakeGain, 0.0, 1.0);
        // About to get close to the wall: a foot off the throttle.
        const double nearing = body.linear_velocity.dot(track.pose_at(here.along).right) * sign(here.lateral);
        if (nearing > 0.5) {
            const double soon = std::abs(here.lateral) + nearing * kWallSoon - (track.track_width * 0.5 - kWallLift);
            out.throttle *= std::clamp(1.0 - soon, 0.0, 1.0);
        }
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
            hold_lane(track, here);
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
    if (!track.eight && !track.road) {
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
