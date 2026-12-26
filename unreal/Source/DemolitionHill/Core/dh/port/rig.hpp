// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstdint>

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/oval_track.hpp"
#include "dh/port/race_driver.hpp"

namespace dh::port {

// The tow truck and its trailer, which is the hill. Sizes and weights as in
// game/scenes/vehicles/pickup.tscn and game/scripts/vehicle/trailer.gd. The
// trailer's origin is the middle of its deck.
namespace trailer {
constexpr double kDeckLength = 12.0;
constexpr double kDeckWidth = 3.0;
constexpr double kDeckThickness = 0.25;
constexpr double kDeckTop = kDeckThickness * 0.5;
constexpr double kRampLength = 3.4;  // along the ground
constexpr double kRampWidth = kDeckWidth - 0.2;
constexpr double kRampDrop = 0.75;  // from the deck to the ramp's toe
constexpr double kTongueLength = 2.0;
constexpr double kTail = kDeckLength * 0.5 + kRampLength;  // z of the toe
constexpr ColliderBox kDeckBox{{0.0, 0.0, 0.0}, {kDeckWidth, kDeckThickness, kDeckLength}};
constexpr ColliderBox kTongueBox{{0.0, -0.15, -7.0}, {0.25, 0.2, 2.0}};
// A headboard at the front of the deck: without it a car that drives too far
// drops its nose in the gap behind the truck and never gets it out again. Only
// in the middle, so that one that's shoved askew can still go past it and off.
constexpr double kHeadboardHeight = 0.85;
constexpr double kHeadboardWidth = 0.7;
constexpr ColliderBox kHeadboardBox{{0.0, kDeckTop + kHeadboardHeight * 0.5, -kDeckLength * 0.5 + 0.06}, {kHeadboardWidth, kHeadboardHeight, 0.12}};
constexpr Vec3 kHitch{0.0, -0.25, -kDeckLength * 0.5 - kTongueLength};
// Under the ramp lies something solid, deep enough for the wheels never to
// touch it, so that a car can't drive through the ramp from the side.
constexpr double kWedgeDepth = 0.12;
constexpr double kWedgeThick = 0.12;
inline const double kWedgeTip = std::atan2(kRampDrop, kRampLength);  // rad, its tail down
inline const double kWedgeLong = std::hypot(kRampDrop, kRampLength);
inline const ColliderBox kWedgeBox{Vec3{0.0, kDeckTop, kDeckLength * 0.5} + Vec3{0.0, -kWedgeDepth - kWedgeThick * 0.5, kWedgeLong * 0.5}.rotated({1.0, 0.0, 0.0}, kWedgeTip),
                                   {kRampWidth - 0.1, kWedgeThick, kWedgeLong}};
}  // namespace trailer
constexpr Vec3 kTruckHitch{0.0, -0.25, 3.15};
constexpr Vec3 kTruckNose{0.0, 0.0, -3.0};  // laps are counted at the front bumper

CarSetup truck_setup(vehicle::Paving paving);  // with chains on in the snow
CarSetup trailer_setup();

struct TrailerState {
    BodyState body;
    double ramp_raise = 0.0;  // rad
};

// The rig as everyone sees it.
struct RigState {
    BodyState truck;
    double truck_speed = 0.0;  // m/s over the ground
    TrailerState trailer;
};

// The trailer's ramp is hinged at the deck: the rig is 17 m long and a banked
// turn is a bowl, so a stiff one would dig in. How far up it should be.
double ramp_raise_wanted(const OvalTrack& track, const Pose& trailer);
double move_ramp(double raise, double wanted, double dt);

// A wheel let down onto the deck or the ramp, if it's over them. The opposite
// of the force it brings goes to the trailer.
WheelHit land_on_trailer(const Chassis& car, int wheel, const Pose& pose, const TrailerState& on);

// Nose to tail on the deck two cars only lock together, however the wheels are
// turned. So with a foot down and the wheel over, a car sweeps the one ahead
// of it aside: `shove_of` is how hard, `shoved` what `me` gets of it and where.
double shove_of(const Chassis& car, double mass);
struct Shoved {
    Vec3 force, point;
};
Shoved shoved(const Pose& me, const SeenCar& by);

// Whether `by` knocks or pushes `me`, and takes its footing on the deck away.
bool jostles(const Pose& me, const Vec3& velocity, const SeenCar& by);

// Whether two cars are up against each other, going by their outlines.
bool touching(const Pose& a, const Pose& b);

// The rules' test: at least two wheels on the trailer and the middle of the
// car over the deck. Hanging off the side or standing on the ramp isn't it.
bool carries(const Pose& trailer, const Vec3& car, int wheels_on);

// Where the two stand with the truck at `along`: the trailer lies along the
// track behind it. `height` is how far above their wheels' rest they start.
struct RigPoses {
    Pose truck;
    Pose trailer;
};
RigPoses rig_poses(const OvalTrack& track, double along, double lateral, double height);
double hitch_angle(const Pose& truck, const Pose& trailer);  // degrees, 0 = straight

// Steering toward a point the way the Godot game's drivers do it: catches
// slides, and less lock at speed.
double steer_toward(const BodyState& body, const Vec3& target, double gain);

struct Dice {
    std::uint32_t state = 1;
    double roll(double from = 0.0, double to = 1.0);
};

// How the truck driver "drives": a target speed and a line that drift, plus
// the odd brake tap, surge or lazy line. Deliberately like a person, but
// rate-limited so that the truck alone never flings cars off the trailer.
// The numbers of game/scripts/vehicle/truck_behavior.gd.
class TruckBehavior {
public:
    enum class Personality { Calm, Twitchy, LeadFoot, Count };
    enum class Event { None, BrakeTap, Surge, LazyLine };

    TruckBehavior() = default;
    TruckBehavior(std::uint32_t seed, Personality who, double base_speed, double max_lateral);
    void step(double dt);

    double target_speed = 0.0;    // m/s
    double lateral_offset = 0.0;  // m
    Event event = Event::None;
    int events = 0;

private:
    double event_gap();

    Personality who_ = Personality::Calm;
    std::uint32_t seed_ = 1;
    Dice dice_;
    double base_speed_ = 0.0;
    double max_lateral_ = 0.0;
    double time_ = 0.0;
    double event_left_ = 0.0;
    double event_scale_ = 0.0;
    double event_side_ = 1.0;
    double next_event_in_ = 0.0;
};

// Drives the truck round. game/scripts/vehicle/truck_driver.gd.
class TruckDriver {
public:
    TruckDriver() = default;
    TruckDriver(const OvalTrack& track, std::uint32_t seed);

    // Straight to the pedals: no driving aids after it.
    vehicle::DriverInput update(const OvalTrack& track, const Chassis& truck, const RigState& rig, double dt);
    // Folded up or stuck for too long. Put the rig back with rig_poses, then
    // call was_reset.
    bool needs_reset() const { return folded_for_ >= 1.0 || stuck_for_ >= 6.0; }
    void was_reset() { folded_for_ = stuck_for_ = speed_integral_ = 0.0; }
    const TruckBehavior& behavior() const { return behavior_; }

private:
    TruckBehavior behavior_;
    double speed_integral_ = 0.0;
    double traction_limit_ = 1.0;
    double folded_for_ = 0.0;
    double stuck_for_ = 0.0;
};

}  // namespace dh::port
