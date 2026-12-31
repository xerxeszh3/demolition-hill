// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>

#include "dh/vehicle/drivetrain.hpp"
#include "dh/vehicle/steering.hpp"
#include "dh/vehicle/suspension.hpp"
#include "dh/vehicle/tire.hpp"
#include "dh/vehicle/wheel.hpp"

namespace dh::vehicle {

// Wheel order everywhere: front-left, front-right, rear-left, rear-right.
enum WheelIndex : int { kFrontLeft = 0, kFrontRight = 1, kRearLeft = 2, kRearRight = 3, kWheelCount = 4 };

enum class Differential : int {
    Open = 0,    // equal torque to both rear wheels; the unloaded one spins up
    Locked = 1,  // welded spider gears, the demo-derby classic: both wheels turn together
};

struct VehicleParams {
    double wheelbase = 3.0;      // m
    double track_width = 1.6;    // m
    double wheel_radius = 0.36;  // m
    double wheel_inertia = 1.6;  // kg*m^2
    SuspensionParams suspension;
    double front_anti_roll = 15000.0;  // N/m
    double rear_anti_roll = 8000.0;    // N/m
    TireParams tire;
    double grip_scale = 1.0;  // tuning multiplier on every surface's friction
    double front_grip = 1.0;  // the front tyres' share of that: less, and a car pushes wide before its tail goes
    EngineParams engine;
    GearboxParams gearbox;
    SteeringParams steering;
    Differential differential = Differential::Open;
    double max_brake_torque_front = 2200.0;  // N*m per wheel
    double max_brake_torque_rear = 1300.0;   // N*m per wheel
    double handbrake_torque = 3000.0;        // N*m per rear wheel
    double drag_area = 0.95;                 // Cd * frontal area, m^2
    int substeps = 2;                        // wheel-spin substeps per physics tick
    // Static lateral friction ("bristle" model): at near-zero contact speed the
    // patch deflects like a stiff spring instead of creeping, so a car can park
    // on a slope or ride a cornering trailer. Fades out by static_fade_speed.
    double static_stiffness = 120000.0;  // N/m per wheel
    double static_damping = 8000.0;      // N*s/m per wheel
    // Metres a tire rolls before its side force catches up with a new slip
    // angle: the carcass has to wind up first. Gives turn-in its slight lag.
    double relaxation_length = 0.5;
    double static_fade_speed = 1.5;      // m/s contact speed where it is fully off
    bool powered = true;                     // false: no engine (trailer axles)
};

// What the chassis code measured for one wheel this tick.
struct WheelContact {
    bool in_contact = false;
    double compression = 0.0;           // m
    double compression_velocity = 0.0;  // m/s, + compressing
    double ground_vx = 0.0;             // m/s along the steered rolling direction
    double ground_vy = 0.0;             // m/s along the wheel's lateral axis
    SurfaceGrip ground = surface_grip(static_cast<int>(Surface::PackedDirt));
};

struct WheelOutput {
    double suspension_force = 0.0;  // N along the chassis up axis
    double fx = 0.0;                // N along rolling direction
    double fy = 0.0;                // N along lateral axis
    double steer_angle = 0.0;       // rad, positive = right
    double omega = 0.0;             // rad/s
    double slip_ratio = 0.0;
    double slip_angle = 0.0;
};

// Runtime changes to handling (from damage). Neutral by default.
struct HandlingModifiers {
    double engine_power = 1.0;                               // 0 = dead engine (coasts)
    std::array<double, kWheelCount> grip{1.0, 1.0, 1.0, 1.0};  // per-wheel friction multiplier
    double steer_offset = 0.0;                               // added to steering input, + = right
};

struct VehicleTelemetry {
    double engine_rpm = 0.0;
    int gear = 1;
    bool shifting = false;
    double drive_torque = 0.0;  // N*m at the axle
};

class VehicleSim {
public:
    explicit VehicleSim(const VehicleParams& params = {});

    // One physics tick. forward_speed: chassis speed along its nose relative
    // to the ground under it, m/s. on_moving_ground: wheels rest on a moving
    // body (blocks automatic forward/reverse changes).
    void step(double dt, const DriverInput& input, double forward_speed,
              const std::array<WheelContact, kWheelCount>& contacts, bool on_moving_ground = false);

    const std::array<WheelOutput, kWheelCount>& wheels() const { return wheels_; }
    const VehicleTelemetry& telemetry() const { return telemetry_; }
    const VehicleParams& params() const { return params_; }
    const Steering& steering() const { return steering_; }

    void set_modifiers(const HandlingModifiers& modifiers) { modifiers_ = modifiers; }
    const HandlingModifiers& modifiers() const { return modifiers_; }

    // Whether a manual driver could put it in `gear` at this speed.
    bool can_engage(int gear, double forward_speed) const;

    // Aerodynamic drag magnitude at `speed`, N.
    double drag_force(double speed) const;

    // Reset dynamic state (wheel spin, gear, steering) for a respawn.
    void reset();

private:
    double blend_static_lateral(std::size_t i, const WheelContact& contact, const WheelLoad& load, double dt,
                                double dynamic_fy);

    double relax_side_slip(std::size_t i, const WheelContact& contact, double dt);

    VehicleParams params_;
    HandlingModifiers modifiers_;
    Gearbox gearbox_;
    Steering steering_;
    std::array<double, kWheelCount> omega_{};
    std::array<double, kWheelCount> lateral_deflection_{};  // m, bristle state
    std::array<double, kWheelCount> lagged_vy_{};            // m/s, side slip the carcass has caught up with
    std::array<WheelOutput, kWheelCount> wheels_{};
    VehicleTelemetry telemetry_;
};

}  // namespace dh::vehicle
