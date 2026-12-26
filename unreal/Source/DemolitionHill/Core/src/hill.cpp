// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/hill.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

using namespace trailer;

constexpr double kDegrees = 180.0 / kPi;
constexpr double kMaxClosing = 8.0;       // m/s faster than the truck when closing in on it
constexpr double kChaseSpeed = 14.0;      // the same, a long way behind
constexpr double kBoardingMargin = 2.5;   // the same, right behind the ramp
constexpr double kRampMargin = 5.0;       // the same, driving up it
constexpr double kMergeDistance = 12.0;   // m behind the ramp's toe where it lines up
constexpr double kTrackDistance = 25.0;   // m behind the ramp's toe up to where it just drives round
constexpr double kSteerGain = 1.4;
constexpr double kBackInRoom = 5.0;       // m from the middle of any other car
constexpr double kBackInAhead = 40.0;     // m from the truck's nose: time to get going
constexpr double kHalfDeck = kDeckLength * 0.5;
constexpr double kHalfWidth = kDeckWidth * 0.5;

double ahead_by(const OvalTrack& track, double to, double from) {
    const double lap = track.lap_length();
    return std::fmod(std::fmod(to - from, lap) + lap, lap);
}

double sign(double v) { return v >= 0.0 ? 1.0 : -1.0; }

double angle_between(const Vec3& a, const Vec3& b) { return std::acos(std::clamp(a.dot(b), -1.0, 1.0)) * kDegrees; }

double fraction(const OvalTrack& track, const Vec3& at) { return track.coords(at).along / track.lap_length(); }

}  // namespace

TrackCoords hill_slot(const OvalTrack& track, int slot, int count) {
    constexpr int kAbreast = 4;
    const int row = slot / kAbreast;
    const int in_row = std::min(kAbreast, count - row * kAbreast);
    const double front = kTruckStart - kTruckNose.z + (1.0 - kTruckHeadStart) * track.lap_length();
    return {front - row * 8.0, (slot % kAbreast - (in_row - 1) * 0.5) * 3.2};
}

double clear_of_rig(const OvalTrack& track, double along, const RigState& rig) {
    const double nose = track.coords(rig.truck.pose.to_world(kTruckNose)).along;
    return ahead_by(track, nose, along) < kRigLength + 6.0 ? nose - kRigLength - 14.0 : along;
}

TrackCoords back_in_slot(const OvalTrack& track, const RigState& rig, const std::vector<SeenCar>& others) {
    const double nose = track.coords(rig.truck.pose.to_world(kTruckNose)).along;
    TrackCoords slot;
    for (int row = 0; row < 4; ++row) {  // further on if it's crowded there
        slot.along = std::fmod(nose + kBackInAhead + row * 8.0, track.lap_length());
        slot.lateral = clearest_lane(track, slot.along, others);
        const Vec3 at = track.point_at(slot.along, slot.lateral);
        if (std::none_of(others.begin(), others.end(), [&](const SeenCar& other) { return (other.pose.origin - at).length() < kBackInRoom; })) {
            break;
        }
    }
    return slot;
}

void HillRound::start(const OvalTrack& track, const RigState& rig, const std::vector<SeenCar>& cars) {
    const double truck = fraction(track, rig.truck.pose.to_world(kTruckNose));
    rules_.reset();
    truck_.reset(truck);
    laps_.assign(cars.size(), {});
    for (std::size_t i = 0; i < cars.size(); ++i) {
        // Everyone starts on the truck's lap, most of it behind.
        double lag = truck - fraction(track, cars[i].pose.origin);
        laps_[i].reset(truck - (lag - std::floor(lag)));
    }
}

void HillRound::update(const OvalTrack& track, const RigState& rig, const std::vector<SeenCar>& cars) {
    truck_.update(fraction(track, rig.truck.pose.to_world(kTruckNose)));
    std::vector<rules::CarStatus> status(cars.size());
    for (std::size_t i = 0; i < cars.size() && i < laps_.size(); ++i) {
        laps_[i].update(fraction(track, cars[i].pose.origin));
        status[i] = {static_cast<int>(i), cars[i].alive, laps_[i].total(), cars[i].aboard};
    }
    if (!rules_.finished() && std::none_of(cars.begin(), cars.end(), [](const SeenCar& car) { return car.alive; })) {
        rules_.reset();  // the rules would call it a day
        return;
    }
    rules_.update(truck_.total(), status);
}

void HillRound::back_in(const OvalTrack& track, int car, double along) {
    if (car >= 0 && car < static_cast<int>(laps_.size())) {
        const double lag = truck_.total() - along / track.lap_length();
        laps_[static_cast<std::size_t>(car)].reset(truck_.total() - (lag - std::floor(lag)));
    }
}

bool HillRound::lapped(int car) const {
    if (told_) {
        return told(car).lapped;
    }
    return car >= 0 && car < static_cast<int>(laps_.size()) && is_lapped(laps_[static_cast<std::size_t>(car)].total(), truck_.total());
}

int HillRound::threat_to(int car) const {
    int most = -1;
    for (int i = 0; i < static_cast<int>(laps_.size()); ++i) {
        if (i != car && holding(i) && hold(i) > (most < 0 ? 0.0 : hold(most))) {
            most = i;
        }
    }
    return most;
}

struct HillDriver::Now {
    const OvalTrack& track;
    const Chassis& car;
    const BodyState& body;
    const std::vector<SeenCar>& others;
    const RigState& rig;
    const HillCue& cue;
    double dt;
    const Pose& deck;     // the trailer
    Vec3 local;           // us, in the trailer's space
    TrackCoords here;
    double speed;         // ours
    double truck_speed;
    bool charging;        // after a rider who's about to win
    const SeenCar* rider;  // them
};

void HillDriver::was_reset() {
    stuck_for_ = nowhere_for_ = queued_for_ = barging_ = leaning_for_ = ram_rest_ = 0.0;
    progress_at_ = -1.0;
    racing_ = false;
    racer_.was_reset();
}

vehicle::DriverInput HillDriver::update(const OvalTrack& track, const Chassis& car, const BodyState& body,
                                        const std::vector<SeenCar>& others, const RigState& rig, bool aboard,
                                        const HillCue& cue, double dt) {
    const Pose& deck = rig.trailer.body.pose;
    Now now{track, car, body, others, rig, cue, dt, deck, deck.to_local(body.pose.origin), track.coords(body.pose.origin),
            car.ground_speed(), rig.truck_speed, aggression > 0.0 && cue.threat > 0.85 - 0.55 * aggression, nullptr};
    for (const SeenCar& other : others) {
        if (now.charging && other.id == cue.threat_car) {
            now.rider = &other;
        }
    }
    direct_ = false;
    const bool moving = body.linear_velocity.length() > 0.7 || std::abs(now.speed) > 0.7;
    stuck_for_ = moving || aboard ? 0.0 : stuck_for_ + dt;
    const double gained = std::remainder(now.here.along - progress_at_, track.lap_length());
    if (progress_at_ < 0.0 || aboard || gained > 8.0 || now.truck_speed < 3.0) {
        progress_at_ = now.here.along;
        nowhere_for_ = 0.0;
    } else {
        nowhere_for_ += dt;
    }
    around_.clear();
    for (const SeenCar& other : others) {
        if (!other.aboard && &other != now.rider) {
            around_.push_back(other);
        }
    }
    barging_ = std::max(barging_ - dt, 0.0);

    if (aboard) {
        racing_ = false;
        const vehicle::DriverInput out = ride(now);
        racer_.drove({});
        return out;
    }
    vehicle::DriverInput out;
    if (cue.lapped) {
        // It can't score until it has passed the truck: round the rig on
        // whichever side it's on.
        const double gap = ahead_by(track, track.coords(rig.truck.pose.origin).along, now.here.along);
        const bool near_rig = gap < 60.0 || gap > track.lap_length() - 15.0;
        return race(now, near_rig ? 6.0 * sign(now.here.lateral) : favourite_lane, now.truck_speed + kMaxClosing, near_rig, "unlap");
    }
    if (follow_track(now, out)) {
        return out;
    }
    racing_ = false;
    traffic_.rough = rough;
    traffic_.look(track, body, now.speed, around_, dt);
    if (racer_.unstick(track, body, now.here, now.speed, dt, out)) {
        state_ = "unstick";
    } else if (!flank(now, out)) {
        out = approach(now);
    }
    racer_.drove(out);
    return out;
}

// Round the oval like any racer, no faster than `top`.
vehicle::DriverInput HillDriver::race(const Now& now, double lateral, double top, bool past_rig, const char* state) {
    state_ = state;
    if (!racing_) {
        racing_ = true;
        const double pace = racer_.pace;
        racer_.was_reset();
        racer_.pace = pace;
    }
    racer_.rough = rough;
    racer_.favourite_lane = lateral;
    racer_.keep_off = past_rig ? now.track.coords(now.deck.origin).lateral : std::nan("");
    racer_.top_speed = top;
    return racer_.update(now.track, now.car, now.body, around_, now.dt);
}

vehicle::DriverInput HillDriver::drive_to(const Now& now, const Vec3& target, double desired, const char* state) {
    state_ = state;
    vehicle::DriverInput out;
    out.steer = steer_toward(now.body, target, kSteerGain);
    if (barging_ <= 0.0) {
        desired = traffic_.limit_speed(desired);
        out.steer = traffic_.guard_steer(out.steer, 0.0);
    }
    const double error = desired - now.speed;
    if (error < -1.0) {
        out.brake = std::clamp(-error * 0.2, 0.0, 0.7);
    } else {
        // Not flat out with the target well off the nose: that's a donut.
        const Vec3 at = now.body.pose.to_local(target);
        const double off = std::abs(std::atan2(at.x, -at.z)) * kDegrees;
        out.throttle = std::min(std::clamp(0.15 + error * 0.35, 0.0, 1.0), std::clamp(1.0 - (off - 25.0) / 50.0, 0.45, 1.0));
    }
    return out;
}

vehicle::DriverInput HillDriver::ride(const Now& now) {
    direct_ = true;
    vehicle::DriverInput out;
    const auto aim = [&](double x, double ahead, double gain) {
        out.steer = steer_toward(now.body, now.deck.to_world({x, 0.0, now.local.z - ahead}), gain);
    };
    if (now.rider) {
        const Vec3 them = now.deck.to_local(now.rider->pose.origin);
        if (now.rider->aboard && them.z < now.local.z && now.local.z - them.z < 6.5) {
            // Aboard behind the leader: keeps shoving instead of parking.
            state_ = "shove";
            aim(0.5 * side, 5.0, 1.5);
            out.throttle = 1.0;
            return out;
        }
    }
    if (now.cue.lapped) {
        // Riding a lap down scores nothing: off again, and past the truck.
        state_ = "leave";
        aim(6.0 * side, 3.0, 2.0);
        out.throttle = 1.0;
        return out;
    }
    // Along the deck's middle. Rolling wheels don't grip sideways, so it sits
    // tight on the brakes through the corners and shuffles forward between.
    state_ = "ride";
    aim(0.0, 5.0, 1.5);
    const bool turning = std::abs(now.rig.trailer.body.angular_velocity.y) > 0.12;
    if (now.local.z > kHalfDeck - 1.8) {
        // Only just over the hinge: braking here would have it roll off again.
        out.throttle = std::clamp(0.5 - 0.25 * now.speed, 0.0, 0.8);
    } else if (now.local.z > -kHalfDeck + 3.2 && !turning && std::abs(now.speed) < 1.0) {
        out.throttle = 0.25;
    } else {
        out.brake = 1.0;
    }
    return out;
}

// Far from the trailer it just drives round. False once it's close enough to
// line up.
bool HillDriver::follow_track(const Now& now, vehicle::DriverInput& out) {
    const double toe = now.track.coords(now.deck.to_world({0.0, 0.0, kTail})).along;
    const double nose = now.track.coords(now.rig.truck.pose.to_world(kTruckNose)).along;
    const double behind = ahead_by(now.track, toe, now.here.along);
    if (behind > now.track.lap_length() - kDeckLength - kRampLength) {
        return false;  // on the ramp, or beside the trailer
    }
    if (ahead_by(now.track, now.here.along, nose) < 30.0) {
        // Just ahead of the truck: being passed would put it a lap down.
        out = race(now, 6.0 * sign(now.here.lateral), now.truck_speed + kMaxClosing, true, "ahead");
        return true;
    }
    if (behind <= kTrackDistance) {
        return false;
    }
    // Its own line round, coming in to the middle as the ramp gets close.
    const double lane = favourite_lane * std::clamp((behind - kTrackDistance) / 40.0, 0.0, 1.0);
    out = race(now, lane, now.truck_speed + std::clamp(behind * 0.15, kBoardingMargin, kChaseSpeed), false, "track");
    return true;
}

// Comes up beside a rider who's about to win and steers into their side.
bool HillDriver::flank(const Now& now, vehicle::DriverInput& out) {
    if (!now.rider || now.local.z > kTail + 14.0) {
        return false;
    }
    const Vec3 them = now.deck.to_local(now.rider->pose.origin);
    // One good hit, then back off for another run: leaning on the trailer
    // doesn't reach the rider, it only folds up the rig.
    ram_rest_ = std::max(ram_rest_ - now.dt, 0.0);
    leaning_for_ = std::abs(now.local.x) < kHalfWidth + 1.4 ? leaning_for_ + now.dt : 0.0;
    if (leaning_for_ > 0.4) {
        leaning_for_ = 0.0;
        ram_rest_ = 4.0;
    }
    if (std::abs(now.local.z - them.z) < 1.8 && ram_rest_ <= 0.0 && std::abs(now.local.x) < kHalfWidth + 3.5) {
        out = drive_to(now, now.rider->pose.origin, now.truck_speed + 2.0, "ram");
    } else {
        const double at = std::abs(now.local.x) > 0.5 ? sign(now.local.x) : side;
        out = drive_to(now, now.deck.to_world({at * (kHalfWidth + 2.8), 0.0, them.z + 1.0}),
                       now.truck_speed + std::clamp((now.local.z - them.z) * 0.5, -3.0, 4.0), "flank");
    }
    return true;
}

// Whether to wait for a car ahead of us at the ramp. Not for ever.
bool HillDriver::must_queue(const Now& now) {
    if (now.charging || barging_ > 0.0) {
        return false;
    }
    bool waiting = false;
    for (const SeenCar& other : around_) {
        const Vec3 at = now.deck.to_local(other.pose.origin);
        if (other.alive && std::abs(at.x) < 2.6 && at.z > kHalfDeck - 1.0 && at.z < now.local.z - 1.5 && std::abs(at.y) < 3.0) {
            queue_ahead_ = waiting ? std::max(queue_ahead_, at.z) : at.z;
            waiting = true;
        }
    }
    if (!waiting) {
        queued_for_ = std::max(queued_for_ - now.dt, 0.0);
        return false;
    }
    queued_for_ += now.dt;
    if (queued_for_ > 14.0 - 9.0 * aggression) {
        queued_for_ = 0.0;
        barging_ = 3.0;
        return false;
    }
    return true;
}

// Goes for the ramp only on a fairly straight run and lined up with it, and
// gives up when it hangs off the side. After a rider it's less particular.
bool HillDriver::boarding_ok(const Now& now) const {
    const double slack = now.charging ? 1.6 : 1.0;
    const double off = angle_between(now.body.pose.back, now.deck.back);
    if (now.local.z < kTail + 1.0) {
        return std::abs(now.local.x) < 0.8 * slack && off < 25.0 * slack;
    }
    return hitch_angle(now.rig.truck.pose, now.deck) < 8.0 * slack && off < 12.0 * slack && std::abs(now.local.x) < 1.5 * slack;
}

vehicle::DriverInput HillDriver::approach(const Now& now) {
    const Vec3& at = now.local;
    const double gap = at.z - kTail;
    const bool behind = at.z > kHalfDeck - 1.0;
    if (!behind && at.z > -kHalfDeck - 6.0 && std::abs(at.x) < kHalfWidth + 3.0) {
        // Beside the trailer: drops back on its own side rather than shove it.
        return drive_to(now, now.deck.to_world({sign(at.x) * 4.5, 0.0, at.z - 10.0}), now.truck_speed - 3.0, "alongside");
    }
    const bool queuing = behind && must_queue(now);
    if (queuing) {
        const double place = std::max(queue_ahead_ + 8.5, kTail + 3.0);
        return drive_to(now, now.deck.to_world({1.6 * side, 0.0, std::min(at.z, place + 8.0) - 8.0}),
                        now.truck_speed + std::clamp((at.z - place) * 0.4, -3.0, 4.0), "queue");
    }
    if (behind && gap < kMergeDistance) {
        if (std::abs(at.x) < 3.0 && boarding_ok(now)) {
            // After a rider it aims off the middle, to spin them off the side.
            return drive_to(now, now.deck.to_world({now.charging ? 0.6 * side : 0.0, 0.0, at.z - 6.0}),
                            now.truck_speed + kRampMargin + (now.charging ? 4.0 * aggression : 0.0), now.charging ? "charge" : "attack");
        }
        // Close but not lined up, or the rig is in a bend: keeps its distance.
        return drive_to(now, now.deck.to_world({0.0, 0.0, std::min(at.z, kTail + 6.0) - 6.0}),
                        now.truck_speed + std::clamp((gap - 6.0) * 0.5, -3.0, 2.0), "hold");
    }
    const Vec3 target = now.deck.to_world({0.0, 0.0, kTail + 4.0});
    const double distance = (target - now.body.pose.origin).length();
    const double desired = now.truck_speed + std::clamp(distance * 0.4, kBoardingMargin, kMaxClosing + (now.charging ? 3.0 : 0.0));
    return drive_to(now, target, std::min(desired, now.track.corner_speed_limit(now.here.along, 0.0, 0.5 * tyre_gain(now.car.tyres, now.track.paving, now.track.raining), 4.0 * tyre_gain(now.car.tyres, now.track.paving, now.track.raining))), "close");
}

}  // namespace dh::port
