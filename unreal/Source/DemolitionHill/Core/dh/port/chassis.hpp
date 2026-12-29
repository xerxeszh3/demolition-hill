// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>

#include "dh/port/tyres.hpp"
#include "dh/port/vec.hpp"
#include "dh/vehicle/vehicle_sim.hpp"

namespace dh::port {

// The rigid body as the engine has it at the start of a step.
struct BodyState {
    Pose pose;  // of the body's origin, not its centre of mass
    Vec3 center_of_mass;  // world
    Vec3 linear_velocity;   // of the centre of mass, m/s
    Vec3 angular_velocity;  // rad/s, right-hand rule

    Vec3 velocity_at(const Vec3& world_point) const {
        return linear_velocity + angular_velocity.cross(world_point - center_of_mass);
    }
};

// What the engine found sweeping one wheel down its suspension travel.
struct WheelHit {
    bool hit = false;
    Vec3 point;   // world
    Vec3 normal;  // world, out of the ground
    double compression = 0.0;    // m, 0 = full droop
    Vec3 ground_velocity;        // of a moving body under the wheel, at `point`
    bool blocks_reverse = false; // the trailer deck: braking there never selects reverse
    bool on_track = false;       // on the ground itself, which gives way: see ruts.hpp
    Vec3 uphill;                 // in the ground's plane: m it rises per metre, where it isn't level under the tyre
    double rising = 0.0;         // m/s the ground comes up at the wheel, rolling over what's uneven
    vehicle::GroundSample ground;
};

struct WheelForce {
    bool active = false;
    Vec3 force;  // N, world. The opposite goes to whatever moving body is underneath.
    Vec3 point;  // world
};

struct ChassisForces {
    std::array<WheelForce, vehicle::kWheelCount> wheels;
    Vec3 drag;  // N at the centre of mass
};

// Steeper than this against the car's own up is a wall, not ground.
constexpr double kMinGroundNormalDot = 0.35;

constexpr double kWheelWidth = 0.24;  // m

// Chassis::waiting() when it isn't. Neutral is 0 and reverse -1.
constexpr int kNotWaiting = -100;

// Takes the foot off the pedal it only rests on, while the other one is pressed.
vehicle::DriverInput without_resting(const vehicle::DriverInput& pedals);

// Everything between "the engine swept four wheels" and "push the body here,
// this hard". The same steps as native/extension/src/vehicle_body.cpp.
class Chassis {
public:
    explicit Chassis(const vehicle::VehicleParams& params = {}) : params_(params), sim_(params) {}

    // What it runs on. Whoever finds the ground under the wheels has to ask for
    // it with these; the bots go by them too.
    Tyres tyres = Tyres::AllTerrain;

    // On the trailer braking doesn't select reverse, or it would back a car off
    // that only wants to stay. With this, pressing the brake once more does,
    // from a standstill: for players, who may want another run at somebody.
    bool backs_up_aboard = false;
    // Seconds since another car last touched this one, for land_on_trailer.
    double left_alone_for = 1e9;

    void set_input(const vehicle::DriverInput& input) { input_ = input; }
    ChassisForces step(double dt, const BodyState& body, const std::array<WheelHit, vehicle::kWheelCount>& hits);
    void reset();

    const vehicle::VehicleParams& params() const { return params_; }
    vehicle::VehicleSim& sim() { return sim_; }
    const vehicle::VehicleSim& sim() const { return sim_; }
    const std::array<WheelHit, vehicle::kWheelCount>& hits() const { return hits_; }
    double ground_speed() const { return ground_speed_; }  // m/s over the ground, + ahead
    // The gear a manual was asked for that can't go in yet: reverse while it
    // still rolls ahead, or one that would over-rev. It goes in by itself.
    int waiting() const { return waiting_; }
    bool manual() const { return input_.gear != vehicle::kAutomatic; }
    double steering() const { return input_.steer; }  // -1..1, + right
    bool foot_down() const { return input_.throttle > 0.3 && input_.brake < 0.1; }
    double spin_angle(int wheel) const { return spin_[static_cast<std::size_t>(wheel)]; }

    // Lets wheel `wheel` down its travel onto the plane through `ground_point`
    // facing `ground_normal`. It stands on the middle of its tread, as an axle
    // would have it, and only a car about to roll over goes up on the edges.
    // Fills in everything but what the ground is made of and how it moves.
    WheelHit land(int wheel, const Pose& pose, const Vec3& ground_point, const Vec3& ground_normal) const;

    // Top of a wheel's travel in the body's space; it hangs rest_length below.
    Vec3 mount(int wheel) const;
    // Centre of the wheel now, in the body's space.
    Vec3 wheel_center(int wheel) const;

    // As the Godot game has it: a wheel is a cylinder kWheelWidth across that
    // leans with the car, so it always stands on an edge. That props the car up
    // in turns and hides much of its lean. For comparing with the recordings.
    bool on_edges = false;

    double mount_height = -0.1;  // m from the body's origin
    double axle_offset = 0.0;    // m the wheels sit further back

private:
    // What the pedals and the lever come to for the gearbox.
    vehicle::DriverInput to_gearbox(bool stays, double dt);
    bool goes_in(int gear) const;

    vehicle::VehicleParams params_;
    vehicle::VehicleSim sim_;
    vehicle::DriverInput input_;
    std::array<WheelHit, vehicle::kWheelCount> hits_{};
    std::array<vehicle::GroundSample, vehicle::kWheelCount> last_ground_{};
    std::array<double, vehicle::kWheelCount> spin_{};
    double ground_speed_ = 0.0;
    bool braked_ = false;
    bool may_back_up_ = false;
    int waiting_ = kNotWaiting;
    double turning_back_ = 0.0;  // s the throttle has been down in the automatic's reverse
};

}  // namespace dh::port
