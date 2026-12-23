// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_shape_query_parameters3d.hpp>
#include <godot_cpp/classes/rigid_body3d.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <godot_cpp/classes/physics_direct_body_state3d.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include "dh/damage/damage_model.hpp"
#include "dh/vehicle/vehicle_sim.hpp"

namespace dh {

// A drivable car: a Jolt rigid body plus the dh::vehicle simulation.
// Each physics tick it shape-casts a wheel-sized cylinder down from each
// suspension mount (so tires ride up lips and ramp edges), measures the contact patch
// velocity relative to whatever the wheel touches (so cars can ride moving
// bodies like the trailer), runs the vehicle sim and applies the forces,
// with equal and opposite forces on dynamic ground bodies.
//
// Forward is -Z, right is +X, up is +Y. Wheel order: FL, FR, RL, RR.
class DHVehicle : public godot::RigidBody3D {
    GDCLASS(DHVehicle, godot::RigidBody3D)

public:
    DHVehicle();

    // Uses notifications rather than _ready/_physics_process virtuals so a
    // script on the car can override those without disabling the physics.
    void _notification(int what);

    void set_driver_input(double throttle, double brake, double steer, bool handbrake);
    void reset_dynamics();
    // The input currently applied: [throttle, brake, steer, handbrake (0/1)].
    godot::PackedFloat32Array get_driver_input() const;

    // Telemetry.
    double get_forward_speed() const { return forward_speed_; }
    // Speed along the nose relative to whatever the wheels stand on.
    double get_ground_relative_speed() const { return ground_relative_speed_; }
    double get_engine_rpm() const { return sim_.telemetry().engine_rpm; }
    int get_gear() const { return sim_.telemetry().gear; }
    bool is_wheel_in_contact(int wheel) const;
    double get_wheel_load(int wheel) const;
    godot::Vector2 get_wheel_slip(int wheel) const;  // (slip ratio, slip angle rad)
    int get_wheel_surface(int wheel) const;
    // What the ground under a wheel gives: (peak friction, slip ratio and slip
    // angle in radians where it peaks), after damage and tuning.
    godot::Vector3 get_wheel_grip(int wheel) const;
    // Angle of the front wheels now, and the most they turn at this speed:
    // radians, + = right.
    double get_steer_angle() const { return sim_.steering().angle(); }
    double get_steer_limit() const { return sim_.steering().max_angle_at(ground_relative_speed_); }
    godot::Vector3 get_wheel_contact_point(int wheel) const;
    // Instance id of the body under a wheel (0 when airborne).
    int64_t get_wheel_collider_id(int wheel) const;
    // Local transform for a visual wheel: suspension travel, steer and spin.
    godot::Transform3D get_wheel_transform(int wheel) const;

    // Total time spent in vehicle code (all cars) since the last call.
    static int64_t consume_sim_time_usec();

    // Tunables (exposed as properties).
#define DH_PARAM(name)            \
    void set_##name(double value); \
    double get_##name() const;
    DH_PARAM(wheelbase)
    DH_PARAM(track_width)
    DH_PARAM(wheel_radius)
    DH_PARAM(mount_height)
    DH_PARAM(axle_offset)
    DH_PARAM(rest_length)
    DH_PARAM(travel)
    DH_PARAM(spring_rate)
    DH_PARAM(bump_damping)
    DH_PARAM(rebound_damping)
    DH_PARAM(front_anti_roll)
    DH_PARAM(rear_anti_roll)
    DH_PARAM(grip_scale)
    DH_PARAM(peak_slip_ratio)
    DH_PARAM(peak_slip_angle_deg)
    DH_PARAM(sliding_grip)
    DH_PARAM(engine_torque_scale)
    DH_PARAM(brake_torque_front)
    DH_PARAM(brake_torque_rear)
    DH_PARAM(handbrake_torque)
    DH_PARAM(max_steer_deg)
    DH_PARAM(drag_area)
#undef DH_PARAM
    void set_powered(bool powered);
    bool get_powered() const { return params_.powered; }
    void set_locked_differential(bool locked);
    bool get_locked_differential() const;
    // Damage (gameplay zones, see dh::damage). Collisions are read from the
    // body's contact impulses; disabled bodies (truck, trailer) never take any.
    void set_damage_enabled(bool enabled);
    bool get_damage_enabled() const { return damage_enabled_; }
    // Damage per unit of impulse, relative to the standard car. The same crash
    // changes a light car's speed more, so it should bend more.
    void set_fragility(double value);
    double get_fragility() const { return fragility_; }
    double get_zone_health(int zone) const;
    bool is_alive() const { return damage_.alive(); }
    // Applies an impact directly (local point, impulse in N*s). For tests and
    // for replaying host-authoritative impacts on clients later.
    double apply_impact(const godot::Vector3& local_point, double impulse);
    void reset_damage();
    godot::PackedByteArray get_damage_state() const;
    void set_damage_state(const godot::PackedByteArray& bytes);

    void set_wheel_collision_mask(uint32_t mask);
    uint32_t get_wheel_collision_mask() const { return wheel_collision_mask_; }

protected:
    static void _bind_methods();

private:
    struct WheelState {
        bool in_contact = false;
        double compression = 0.0;
        int surface = 0;
        vehicle::SurfaceGrip grip = vehicle::surface_grip(0);
        double spin_angle = 0.0;
        godot::Vector3 contact_point;
        int64_t collider_id = 0;
    };

    struct WheelHit {
        bool hit = false;
        godot::Vector3 point;
        godot::Vector3 normal;
        godot::Object* collider = nullptr;
        godot::RID rid;
        int shape = 0;
        int64_t collider_id = 0;
        double compression = 0.0;
    };

    WheelHit probe_wheel(godot::PhysicsDirectSpaceState3D* space, const godot::Transform3D& xf,
                         const godot::Vector3& up, int wheel);

    struct PendingImpact {
        int64_t collider_id = 0;
        double impulse = 0.0;
        godot::Vector3 weighted_point;   // local, impulse-weighted sum
        godot::Vector3 weighted_normal;  // local, impulse-weighted sum
        int ticks = 0;
        bool seen = false;
    };
    void on_ready();
    void physics_tick(double delta);
    void gather_impacts(godot::PhysicsDirectBodyState3D* state, const godot::Transform3D& xf);
    void flush_impact(const PendingImpact& pending);
    void update_damage_effects();
    void rebuild_sim();
    godot::Vector3 mount_local(int wheel) const;
    bool valid_wheel(int wheel) const;

    vehicle::VehicleParams params_;
    vehicle::VehicleSim sim_;
    vehicle::DriverInput input_;
    double mount_height_ = -0.1;
    double axle_offset_ = 0.0;
    uint32_t wheel_collision_mask_ = 0xFFFFFFFFu;
    double forward_speed_ = 0.0;
    double ground_relative_speed_ = 0.0;
    std::array<WheelState, vehicle::kWheelCount> wheels_{};
    godot::Ref<godot::CylinderShape3D> wheel_shape_;
    godot::Ref<godot::PhysicsShapeQueryParameters3D> wheel_query_;

    static int64_t sim_time_usec_;

    damage::DamageModel damage_;
    bool damage_enabled_ = true;
    double fragility_ = 1.0;
    bool was_alive_ = true;
    std::vector<PendingImpact> pending_impacts_;
};

}  // namespace dh
