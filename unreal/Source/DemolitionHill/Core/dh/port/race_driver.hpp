// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "dh/port/chassis.hpp"
#include "dh/port/oval_track.hpp"

namespace dh::port {

// What anyone can see of a car: where it is and how it moves.
struct SeenCar {
    Pose pose;
    Vec3 velocity;  // m/s
    int id = -1;
    bool alive = true;
    bool aboard = false;  // riding the trailer
    double shove = 0.0;   // N it would push a rider in front of it aside with, + to its right
    bool pushes = false;  // aboard with a foot down
};

// The ordinary driving sense of the Godot game's bots, with the same numbers
// as game/scripts/vehicle/traffic.gd: pick a lane with room in it, don't run
// into the car in front, don't turn into the one alongside.
class Traffic {
public:
    // 0..1: how much of that sense it leaves out. 0 is as in the Godot game;
    // from there it brakes later, comes closer, and nudges what's in its way.
    double rough = 0.0;
    double grip = 1.0;  // of its tyres, see tyre_gain

    // Looks around. `others` leaves out the car itself. Call every step.
    void look(const OvalTrack& track, const BodyState& me, double speed, const std::vector<SeenCar>& others, double dt);

    // The line (metres off the centreline) with the most room, near
    // `preferred`. `keep_off` is a line to stay well clear of, or nan. On the
    // road course these are lanes that swing along with the racing line, see
    // OvalTrack::lane_at.
    double pick_lane(double preferred, double keep_off = std::nan(""));
    // `desired` speed, held down so we follow the car in front.
    double limit_speed(double desired) const;
    // `steer`, eased off when it would turn us into a car alongside. `hold` is
    // the wheel it takes just to follow the bend: easing off less than that
    // would send us into the outside wall instead.
    double guard_steer(double steer, double hold) const;
    // `desired`, held down to let the ones on the eight's other road over the
    // crossing first when they'd be there before us. `nerve` 0 leaves them
    // room, 1 just goes.
    static double mind_crossing(const OvalTrack& track, const TrackCoords& here, double speed, const std::vector<SeenCar>& others,
                                double nerve, double desired);

private:
    struct Near {
        double ahead = 0.0;    // m along our nose
        double right = 0.0;    // m to our right
        double speed = 0.0;    // m/s along our nose
        double drift = 0.0;    // m/s to our right, against ours
        double gap = 0.0;      // m further round the lap
        double lateral = 0.0;  // m off the centreline
    };
    std::vector<Near> near_;
    double my_lateral_ = 0.0;
    double shift_ = 0.0;  // m between a lane and its place on the road
    double my_speed_ = 0.0;
    double braking_ = 3.0;  // m/s^2 that's comfortable on this surface
    double scan_left_ = 0.0;
    double lane_left_ = 0.0;
    double lane_ = 0.0;
};

// Races round the oval among other cars, and gets itself out of trouble:
// backs off a wall, turns round after a spin, and asks to be put back on the
// track when neither helps. Gives raw pedals and wheel, like LineDriver.
class RaceDriver {
public:
    double favourite_lane = -2.16;  // m off the centreline, + = outside
    double nerve = 0.0;             // 0..1, at the eight's crossing
    double rough = 0.0;             // 0..1: see Traffic, and it goes after the others now and then
    double pace = 0.95;             // share of the track's sensible corner speed
    double top_speed = std::numeric_limits<double>::infinity();  // m/s, for now
    double keep_off = std::nan("");  // see Traffic::pick_lane
    double go_for = std::nan("");    // m off the centreline, where there's something for it
    double sticky = 1.0;             // its grip against an ordinary car's

    vehicle::DriverInput update(const OvalTrack& track, const Chassis& car, const BodyState& body,
                                const std::vector<SeenCar>& others, double dt);

    // Upside down, wedged or going nowhere for seconds. Call was_reset once
    // the car stands on the track again.
    bool stuck() const { return stuck_for_ >= kStuckSeconds || no_progress_for_ >= kNoProgressSeconds; }
    void was_reset();

    // For a driver that has other things to do as well: gets out of trouble
    // if there is any, and wants to know what was done otherwise.
    bool unstick(const OvalTrack& track, const BodyState& body, const TrackCoords& here, double speed, double dt,
                 vehicle::DriverInput& out);
    void drove(const vehicle::DriverInput& input) { last_ = input; started_ = false; }

    // The car it's after right now (SeenCar::id), or -1.
    int victim() const { return victim_; }

private:
    static constexpr double kStuckSeconds = 4.0;
    static constexpr double kNoProgressSeconds = 8.0;

    const SeenCar* pick_on(const OvalTrack& track, const BodyState& body, const TrackCoords& here, double speed,
                           const std::vector<SeenCar>& others, double dt);
    double dice();
    void hold_lane(const OvalTrack& track, const TrackCoords& here);

    Traffic traffic_;
    int victim_ = -1;
    double shoving_for_ = 0.0;  // s left
    double rest_ = 0.0;         // s before it goes after anybody again
    std::uint32_t dice_ = 0;
    vehicle::DriverInput last_;
    double line_ = 0.0;  // the lane, reached at a pace the tyres can follow; m off the centreline
    double lane_ = 0.0;  // the same as OvalTrack::lane_at has it, for the road course
    bool started_ = false;
    double stuck_for_ = 0.0;
    double no_progress_for_ = 0.0;
    double progress_at_ = 0.0;
    double along_ = 0.0;
    double blocked_for_ = 0.0;
    double reverse_left_ = 0.0;
    double reverse_steer_ = 0.0;
    double last_speed_ = 0.0;
    double turn_side_ = 0.0;
};

constexpr double kCoolDownSpeed = 9.0;  // m/s, for a RaceDriver that has finished

// Where car `slot` of `count` lines up (0 is in front): two by two on the
// front straight.
TrackCoords grid_slot(int slot, int count);
// The same on any track. On the eight and the road course they stand behind the line, round the
// bend, and not on the crossing.
TrackCoords grid_slot(const OvalTrack& track, int slot, int count);

// The lane with the most room round `along`, to put a car back on the track.
double clearest_lane(const OvalTrack& track, double along, const std::vector<SeenCar>& others);

}  // namespace dh::port
