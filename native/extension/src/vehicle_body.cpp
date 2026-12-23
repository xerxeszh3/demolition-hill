// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_body.hpp"

#include "oval_ground.hpp"

#include <algorithm>
#include <cmath>

#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/physics_direct_body_state3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_server3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/error_macros.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/typed_array.hpp>

using namespace godot;

namespace dh {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;
constexpr real_t kWheelWidth = 0.24f;          // m, width of the wheel probe cylinder
constexpr real_t kMinGroundNormalDot = 0.35f;  // steeper contacts (walls) aren't ground
constexpr real_t kMovingGroundSpeed = 0.5f;    // m/s; ground body counts as moving above this
constexpr real_t kTouchNudge = 0.004f;         // m
// Constructed on first use: godot-cpp isn't initialized while static
// globals are being constructed at library load.
const StringName& surface_meta_key() {
    static const StringName key("dh_surface");
    return key;
}

// Bodies with this meta never let a car on them select reverse (trailer deck).
const StringName& no_reverse_meta_key() {
    static const StringName key("dh_no_reverse");
    return key;
}

// A DHOvalGround on the body: grip that varies from place to place.
const StringName& ground_map_meta_key() {
    static const StringName key("dh_ground_map");
    return key;
}

vehicle::GroundSample uniform_ground(int surface) {
    return {surface, vehicle::surface_grip(surface)};
}

// What a contact stands on. A "dh_surface" meta on the CollisionShape3D node
// wins over the body, so one body can mix materials (trailer deck vs ramp);
// then a ground map; then the body's own "dh_surface". Defaults to 0 (loose
// dirt).
vehicle::GroundSample ground_under(Object* collider, int shape, const Vector3& point) {
    if (collider == nullptr) {
        return uniform_ground(0);
    }
    if (CollisionObject3D* body = Object::cast_to<CollisionObject3D>(collider)) {
        Object* owner = body->shape_owner_get_owner(body->shape_find_owner(shape));
        if (owner != nullptr && owner->has_meta(surface_meta_key())) {
            return uniform_ground(static_cast<int>(owner->get_meta(surface_meta_key())));
        }
        if (body->has_meta(ground_map_meta_key())) {
            const Ref<DHOvalGround> map = body->get_meta(ground_map_meta_key());
            if (map.is_valid()) {
                const Vector3 local = body->get_global_transform().affine_inverse().xform(point);
                return map->ground().sample(local.x, local.z);
            }
        }
    }
    return uniform_ground(static_cast<int>(collider->get_meta(surface_meta_key(), 0)));
}

// Velocity of a point on any physics body (static bodies report zero).
Vector3 body_point_velocity(const RID& body, const Vector3& world_point) {
    PhysicsDirectBodyState3D* state = PhysicsServer3D::get_singleton()->body_get_direct_state(body);
    if (state == nullptr) {
        return Vector3();
    }
    return state->get_velocity_at_local_position(world_point - state->get_transform().origin);
}

}  // namespace

int64_t DHVehicle::sim_time_usec_ = 0;

DHVehicle::DHVehicle() : sim_(params_) {
    wheel_shape_.instantiate();
    wheel_shape_->set_radius(static_cast<real_t>(params_.wheel_radius));
    wheel_shape_->set_height(kWheelWidth);
    wheel_query_.instantiate();
    wheel_query_->set_shape(wheel_shape_);
}

void DHVehicle::_notification(int what) {
    switch (what) {
        case NOTIFICATION_READY:
            on_ready();
            break;
        case NOTIFICATION_PHYSICS_PROCESS:
            physics_tick(get_physics_process_delta_time());
            break;
        default:
            break;
    }
}

void DHVehicle::on_ready() {
    if (Engine::get_singleton()->is_editor_hint()) {
        set_physics_process(false);
        return;
    }
    // Godot damps every body by 10% of its speed a second unless told not to.
    // On a car that's a phantom 0.1 g brake at racing speed; air and rolling
    // drag are already in the sim.
    set_linear_damp_mode(RigidBody3D::DAMP_MODE_REPLACE);
    set_angular_damp_mode(RigidBody3D::DAMP_MODE_REPLACE);
    TypedArray<RID> exclude;
    exclude.push_back(get_rid());
    wheel_query_->set_exclude(exclude);
    wheel_query_->set_collision_mask(wheel_collision_mask_);
    if (damage_enabled_) {
        set_contact_monitor(true);
        set_max_contacts_reported(std::max(get_max_contacts_reported(), 8));
    }
    set_physics_process(true);
}

namespace {
// A crash resolves over a few physics steps; impulses from one collider are
// summed until contact ends or this many ticks pass, then applied as one hit.
constexpr int kImpactWindowTicks = 12;
// Impacts below this are not even reported (resting contact, scrapes).
constexpr double kReportImpulse = 800.0;
}  // namespace

void DHVehicle::gather_impacts(PhysicsDirectBodyState3D* state, const Transform3D& xf) {
    for (PendingImpact& p : pending_impacts_) {
        p.seen = false;
    }
    const Transform3D to_local = xf.affine_inverse();
    const int count = state->get_contact_count();
    for (int i = 0; i < count; ++i) {
        const double impulse = state->get_contact_impulse(i).length();
        if (!(impulse > 0.0)) {
            continue;
        }
        const int64_t id = static_cast<int64_t>(state->get_contact_collider_id(i));
        auto it = std::find_if(pending_impacts_.begin(), pending_impacts_.end(),
                               [id](const PendingImpact& p) { return p.collider_id == id; });
        if (it == pending_impacts_.end()) {
            pending_impacts_.push_back({});
            it = std::prev(pending_impacts_.end());
            it->collider_id = id;
        }
        const Vector3 point = to_local.xform(state->get_contact_local_position(i));
        const Vector3 normal = xf.basis.xform_inv(state->get_contact_local_normal(i));
        it->impulse += impulse;
        it->weighted_point += point * static_cast<real_t>(impulse);
        it->weighted_normal += normal * static_cast<real_t>(impulse);
        it->seen = true;
    }
    for (auto it = pending_impacts_.begin(); it != pending_impacts_.end();) {
        ++it->ticks;
        if (!it->seen || it->ticks >= kImpactWindowTicks) {
            flush_impact(*it);
            it = pending_impacts_.erase(it);
        } else {
            ++it;
        }
    }
}

void DHVehicle::flush_impact(const PendingImpact& p) {
    if (p.impulse < kReportImpulse) {
        return;
    }
    const real_t inv = static_cast<real_t>(1.0 / p.impulse);
    const Vector3 point = p.weighted_point * inv;
    Vector3 normal = p.weighted_normal * inv;
    if (normal.length_squared() > 1e-8f) {
        normal.normalize();
    }
    const double dealt = apply_impact(point, p.impulse * fragility_);
    emit_signal("impacted", point, normal, p.impulse, dealt);
}

double DHVehicle::apply_impact(const Vector3& local_point, double impulse) {
    if (!damage_enabled_) {
        return 0.0;
    }
    const double dealt = damage_.apply_impact({local_point.x, local_point.y, local_point.z, impulse});
    update_damage_effects();
    return dealt;
}

void DHVehicle::update_damage_effects() {
    const damage::DamageEffects fx = damage_.effects();
    vehicle::HandlingModifiers mods;
    mods.engine_power = fx.engine_power;
    for (std::size_t i = 0; i < mods.grip.size(); ++i) {
        mods.grip[i] = fx.wheel_grip[i];
    }
    mods.steer_offset = fx.steer_pull;
    sim_.set_modifiers(mods);
    if (was_alive_ && !fx.alive) {
        was_alive_ = false;
        emit_signal("destroyed");
    }
}

void DHVehicle::set_damage_enabled(bool enabled) {
    damage_enabled_ = enabled;
}

void DHVehicle::set_fragility(double value) {
    ERR_FAIL_COND_MSG(!std::isfinite(value) || value < 0.1 || value > 10.0, "DHVehicle.fragility out of range [0.1, 10].");
    fragility_ = value;
}

double DHVehicle::get_zone_health(int zone) const {
    ERR_FAIL_INDEX_V(zone, damage::kZoneCount, 0.0);
    return damage_.health(static_cast<damage::Zone>(zone));
}

void DHVehicle::reset_damage() {
    damage_.reset();
    was_alive_ = true;
    pending_impacts_.clear();
    update_damage_effects();
}

PackedByteArray DHVehicle::get_damage_state() const {
    PackedByteArray bytes;
    const auto packed = damage_.pack();
    bytes.resize(static_cast<int64_t>(packed.size()));
    for (std::size_t i = 0; i < packed.size(); ++i) {
        bytes.set(static_cast<int64_t>(i), packed[i]);
    }
    return bytes;
}

void DHVehicle::set_damage_state(const PackedByteArray& bytes) {
    ERR_FAIL_COND_MSG(bytes.size() != damage::kZoneCount, "damage state must have one byte per zone");
    std::array<std::uint8_t, damage::kZoneCount> packed{};
    for (std::size_t i = 0; i < packed.size(); ++i) {
        packed[i] = bytes[static_cast<int64_t>(i)];
    }
    damage_.unpack(packed);
    was_alive_ = damage_.alive();
    update_damage_effects();
}

bool DHVehicle::valid_wheel(int wheel) const {
    return wheel >= 0 && wheel < vehicle::kWheelCount;
}

Vector3 DHVehicle::mount_local(int wheel) const {
    const double half_track = params_.track_width * 0.5;
    const double half_base = params_.wheelbase * 0.5;
    const bool left = wheel == vehicle::kFrontLeft || wheel == vehicle::kRearLeft;
    const bool front = wheel < vehicle::kRearLeft;
    return Vector3(static_cast<real_t>(left ? -half_track : half_track), static_cast<real_t>(mount_height_),
                   static_cast<real_t>((front ? -half_base : half_base) + axle_offset_));
}

DHVehicle::WheelHit DHVehicle::probe_wheel(PhysicsDirectSpaceState3D* space, const Transform3D& xf,
                                           const Vector3& up, int wheel) {
    WheelHit hit;
    const double rest = params_.suspension.rest_length;
    // Cylinder axis (local Y) turned onto the axle (car X). The cast starts
    // with the wheel fully compressed (centre at the mount) and sweeps down.
    const Transform3D start(xf.basis * Basis(Vector3(0, 0, 1), static_cast<real_t>(kPi * 0.5)),
                            xf.xform(mount_local(wheel)));
    const Vector3 motion = -up * static_cast<real_t>(rest);
    wheel_query_->set_transform(start);
    wheel_query_->set_motion(motion);
    const PackedFloat32Array fractions = space->cast_motion(wheel_query_);
    if (fractions.size() < 2 || fractions[1] >= 1.0f) {
        return hit;  // nothing within suspension travel
    }
    Transform3D touching = start;
    touching.origin += motion * fractions[1];
    wheel_query_->set_transform(touching);
    wheel_query_->set_motion(Vector3());
    Dictionary info = space->get_rest_info(wheel_query_);
    if (info.is_empty()) {
        // Just touching a sloped mesh can round to not touching: look a hair deeper.
        touching.origin -= up * kTouchNudge;
        wheel_query_->set_transform(touching);
        info = space->get_rest_info(wheel_query_);
        if (info.is_empty()) {
            return hit;
        }
    }
    const Vector3 normal = info["normal"];
    if (normal.dot(up) < kMinGroundNormalDot) {
        return hit;  // scraping a wall, not standing on something
    }
    hit.hit = true;
    hit.point = info["point"];
    hit.normal = normal;
    hit.rid = info["rid"];
    hit.shape = info["shape"];
    hit.collider_id = info["collider_id"];
    hit.collider = ObjectDB::get_instance(static_cast<uint64_t>(hit.collider_id));
    hit.compression = rest * (1.0 - static_cast<double>(fractions[0]));
    return hit;
}

void DHVehicle::physics_tick(double delta) {
    const int64_t start = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());

    PhysicsDirectSpaceState3D* space = get_world_3d()->get_direct_space_state();
    PhysicsDirectBodyState3D* self = PhysicsServer3D::get_singleton()->body_get_direct_state(get_rid());
    ERR_FAIL_NULL(space);
    ERR_FAIL_NULL(self);

    const Transform3D xf = self->get_transform();
    const Vector3 up = xf.basis.get_column(1).normalized();
    const Vector3 body_forward = -xf.basis.get_column(2).normalized();
    const Vector3 velocity = self->get_linear_velocity();
    forward_speed_ = velocity.dot(body_forward);

    if (is_freeze_enabled()) {
        // Moved by something else (a network client's view of a remote car):
        // keep the wheels on the ground and rolling, apply no forces.
        for (int i = 0; i < vehicle::kWheelCount; ++i) {
            WheelState& ws = wheels_[static_cast<std::size_t>(i)];
            const WheelHit hit = probe_wheel(space, xf, up, i);
            ws.in_contact = hit.hit;
            ws.compression = hit.hit ? hit.compression : 0.0;
            if (hit.hit) {
                ws.surface = ground_under(hit.collider, hit.shape, hit.point).surface;  // for sound and dust
            }
            ws.spin_angle = std::fmod(ws.spin_angle - forward_speed_ / params_.wheel_radius * delta,
                                      2.0 * 3.14159265358979323846);
        }
        return;
    }
    double relative_speed_sum = 0.0;
    int contact_count = 0;
    bool on_moving_ground = false;

    // Gather contacts. Steer angles come from the previous tick's sim output.
    std::array<vehicle::WheelContact, vehicle::kWheelCount> contacts{};
    std::array<Vector3, vehicle::kWheelCount> wheel_fwd{};
    std::array<Vector3, vehicle::kWheelCount> wheel_side{};
    std::array<Object*, vehicle::kWheelCount> ground{};
    for (int i = 0; i < vehicle::kWheelCount; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        WheelState& ws = wheels_[idx];
        const WheelHit hit = probe_wheel(space, xf, up, i);
        ws.in_contact = hit.hit;
        if (!ws.in_contact) {
            ws.compression = 0.0;
            ws.collider_id = 0;
            continue;
        }
        const Vector3 point = hit.point;
        const Vector3 normal = hit.normal;
        Object* collider = hit.collider;
        ground[idx] = collider;

        ws.contact_point = point;
        ws.compression = hit.compression;
        ws.collider_id = hit.collider_id;
        const vehicle::GroundSample under = ground_under(collider, hit.shape, point);
        ws.surface = under.surface;
        ws.grip = under.grip;

        const double steer = sim_.wheels()[idx].steer_angle;
        const Vector3 steered = body_forward.rotated(up, static_cast<real_t>(-steer));
        Vector3 fwd = steered - normal * steered.dot(normal);
        if (fwd.length_squared() < 1e-6f) {
            fwd = body_forward;
        }
        fwd.normalize();
        wheel_fwd[idx] = fwd;
        wheel_side[idx] = normal.cross(fwd).normalized();

        Vector3 v_rel = self->get_velocity_at_local_position(point - xf.origin);
        if (Object::cast_to<RigidBody3D>(collider) != nullptr) {
            const Vector3 ground_velocity = body_point_velocity(hit.rid, point);  // trailer, other cars
            v_rel -= ground_velocity;
            // Braking on a moving body (or one that asks for it, like the
            // trailer deck even when the rig is stopped) holds the car
            // instead of selecting reverse.
            on_moving_ground = on_moving_ground || ground_velocity.length() > kMovingGroundSpeed ||
                               collider->has_meta(no_reverse_meta_key());
        }
        relative_speed_sum += v_rel.dot(body_forward);
        ++contact_count;
        vehicle::WheelContact& c = contacts[idx];
        c.in_contact = true;
        c.compression = ws.compression;
        c.compression_velocity = -static_cast<double>(v_rel.dot(up));
        c.ground_vx = v_rel.dot(fwd);
        c.ground_vy = v_rel.dot(wheel_side[idx]);
        c.ground = under.grip;
    }

    ground_relative_speed_ = contact_count > 0 ? relative_speed_sum / contact_count : forward_speed_;
    sim_.step(delta, input_, ground_relative_speed_, contacts, on_moving_ground);

    for (int i = 0; i < vehicle::kWheelCount; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        WheelState& ws = wheels_[idx];
        const vehicle::WheelOutput& out = sim_.wheels()[idx];
        ws.spin_angle = std::fmod(ws.spin_angle - out.omega * delta, 2.0 * 3.14159265358979323846);
        if (!ws.in_contact) {
            continue;
        }
        const Vector3 force = up * static_cast<real_t>(out.suspension_force) +
                              wheel_fwd[idx] * static_cast<real_t>(out.fx) +
                              wheel_side[idx] * static_cast<real_t>(out.fy);
        apply_force(force, ws.contact_point - xf.origin);
        // Newton's third law for dynamic ground (other cars, the trailer).
        if (RigidBody3D* other = Object::cast_to<RigidBody3D>(ground[idx])) {
            other->apply_force(-force, ws.contact_point - other->get_global_position());
        }
    }

    const double speed = velocity.length();
    if (speed > 0.1) {
        apply_central_force(-velocity / static_cast<real_t>(speed) * static_cast<real_t>(sim_.drag_force(speed)));
    }

    if (damage_enabled_) {
        gather_impacts(self, xf);
        if (damage_.alive()) {
            damage_.step(delta);
            update_damage_effects();
        }
    }

    sim_time_usec_ += static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - start;
}

void DHVehicle::set_driver_input(double throttle, double brake, double steer, bool handbrake) {
    input_.throttle = throttle;
    input_.brake = brake;
    input_.steer = steer;
    input_.handbrake = handbrake;
    // A settled body sleeps; pedal input must wake it or the car ignores its
    // driver (brake counts too: held at a standstill it engages reverse).
    if ((throttle > 0.01 || brake > 0.01) && is_sleeping()) {
        set_sleeping(false);
    }
}

PackedFloat32Array DHVehicle::get_driver_input() const {
    PackedFloat32Array values;
    values.push_back(static_cast<float>(input_.throttle));
    values.push_back(static_cast<float>(input_.brake));
    values.push_back(static_cast<float>(input_.steer));
    values.push_back(input_.handbrake ? 1.0f : 0.0f);
    return values;
}

void DHVehicle::reset_dynamics() {
    sim_.reset();
    input_ = {};
}

bool DHVehicle::is_wheel_in_contact(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), false);
    return wheels_[static_cast<std::size_t>(wheel)].in_contact;
}

double DHVehicle::get_wheel_load(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), 0.0);
    return sim_.wheels()[static_cast<std::size_t>(wheel)].suspension_force;
}

Vector2 DHVehicle::get_wheel_slip(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), Vector2());
    const vehicle::WheelOutput& w = sim_.wheels()[static_cast<std::size_t>(wheel)];
    return Vector2(static_cast<real_t>(w.slip_ratio), static_cast<real_t>(w.slip_angle));
}

int DHVehicle::get_wheel_surface(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), 0);
    return wheels_[static_cast<std::size_t>(wheel)].surface;
}

Vector3 DHVehicle::get_wheel_grip(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), Vector3());
    const auto idx = static_cast<std::size_t>(wheel);
    const vehicle::SurfaceGrip& grip = wheels_[idx].grip;
    return Vector3(static_cast<real_t>(grip.mu * params_.grip_scale * std::clamp(sim_.modifiers().grip[idx], 0.0, 1.0)),
                   static_cast<real_t>(params_.tire.peak_slip_ratio * grip.slip_scale),
                   static_cast<real_t>(params_.tire.peak_slip_angle * grip.slip_scale));
}

Vector3 DHVehicle::get_wheel_contact_point(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), Vector3());
    return wheels_[static_cast<std::size_t>(wheel)].contact_point;
}

int64_t DHVehicle::get_wheel_collider_id(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), 0);
    return wheels_[static_cast<std::size_t>(wheel)].collider_id;
}

Transform3D DHVehicle::get_wheel_transform(int wheel) const {
    ERR_FAIL_COND_V(!valid_wheel(wheel), Transform3D());
    const auto idx = static_cast<std::size_t>(wheel);
    const WheelState& ws = wheels_[idx];
    const double compression = ws.in_contact ? std::min(ws.compression, params_.suspension.rest_length) : 0.0;
    Vector3 origin = mount_local(wheel);
    origin.y -= static_cast<real_t>(params_.suspension.rest_length - compression);
    Basis basis = Basis(Vector3(0, 1, 0), static_cast<real_t>(-sim_.wheels()[idx].steer_angle)) *
                  Basis(Vector3(1, 0, 0), static_cast<real_t>(ws.spin_angle));
    return Transform3D(basis, origin);
}

int64_t DHVehicle::consume_sim_time_usec() {
    const int64_t t = sim_time_usec_;
    sim_time_usec_ = 0;
    return t;
}

void DHVehicle::rebuild_sim() {
    sim_ = vehicle::VehicleSim(params_);
    if (wheel_shape_.is_valid()) {
        wheel_shape_->set_radius(static_cast<real_t>(params_.wheel_radius));
    }
}

void DHVehicle::set_powered(bool powered) {
    params_.powered = powered;
    rebuild_sim();
}

void DHVehicle::set_locked_differential(bool locked) {
    params_.differential = locked ? vehicle::Differential::Locked : vehicle::Differential::Open;
    rebuild_sim();
}

bool DHVehicle::get_locked_differential() const {
    return params_.differential == vehicle::Differential::Locked;
}

void DHVehicle::set_wheel_collision_mask(uint32_t mask) {
    wheel_collision_mask_ = mask;
    wheel_query_->set_collision_mask(mask);
}

// Simple tunables: each maps onto a VehicleParams field (with optional unit
// conversion) and rebuilds the sim. Values must be finite and in range.
#define DH_PARAM_IMPL(name, field, lo, hi, to_internal, from_internal)                      \
    void DHVehicle::set_##name(double value) {                                              \
        ERR_FAIL_COND_MSG(!std::isfinite(value) || value < (lo) || value > (hi),            \
                          "DHVehicle." #name " out of range [" #lo ", " #hi "].");          \
        field = (to_internal);                                                              \
        rebuild_sim();                                                                      \
    }                                                                                       \
    double DHVehicle::get_##name() const { return (from_internal); }

#define DH_PLAIN(name, field, lo, hi) DH_PARAM_IMPL(name, field, lo, hi, value, field)
#define DH_DEGREES(name, field, lo, hi) DH_PARAM_IMPL(name, field, lo, hi, value * kDegToRad, field / kDegToRad)

DH_PLAIN(wheelbase, params_.wheelbase, 1.0, 6.0)
DH_PLAIN(track_width, params_.track_width, 0.8, 3.0)
DH_PLAIN(wheel_radius, params_.wheel_radius, 0.15, 1.0)
DH_PLAIN(mount_height, mount_height_, -2.0, 2.0)
DH_PLAIN(axle_offset, axle_offset_, -2.0, 2.0)
DH_PLAIN(rest_length, params_.suspension.rest_length, 0.05, 1.5)
DH_PLAIN(travel, params_.suspension.travel, 0.02, 1.0)
DH_PLAIN(spring_rate, params_.suspension.spring_rate, 1000.0, 1000000.0)
DH_PLAIN(bump_damping, params_.suspension.bump_damping, 0.0, 100000.0)
DH_PLAIN(rebound_damping, params_.suspension.rebound_damping, 0.0, 100000.0)
DH_PLAIN(front_anti_roll, params_.front_anti_roll, 0.0, 200000.0)
DH_PLAIN(rear_anti_roll, params_.rear_anti_roll, 0.0, 200000.0)
DH_PLAIN(grip_scale, params_.grip_scale, 0.05, 5.0)
DH_PLAIN(peak_slip_ratio, params_.tire.peak_slip_ratio, 0.01, 1.0)
DH_DEGREES(peak_slip_angle_deg, params_.tire.peak_slip_angle, 1.0, 45.0)
DH_PLAIN(sliding_grip, params_.tire.sliding_grip, 0.1, 1.0)
DH_PLAIN(engine_torque_scale, params_.engine.torque_scale, 0.0, 10.0)
DH_PLAIN(brake_torque_front, params_.max_brake_torque_front, 0.0, 20000.0)
DH_PLAIN(brake_torque_rear, params_.max_brake_torque_rear, 0.0, 20000.0)
DH_PLAIN(handbrake_torque, params_.handbrake_torque, 0.0, 20000.0)
DH_DEGREES(max_steer_deg, params_.steering.max_angle, 1.0, 60.0)
DH_PLAIN(drag_area, params_.drag_area, 0.0, 10.0)

#undef DH_PLAIN
#undef DH_DEGREES
#undef DH_PARAM_IMPL

void DHVehicle::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_driver_input", "throttle", "brake", "steer", "handbrake"),
                         &DHVehicle::set_driver_input);
    ClassDB::bind_method(D_METHOD("reset_dynamics"), &DHVehicle::reset_dynamics);
    ClassDB::bind_method(D_METHOD("get_forward_speed"), &DHVehicle::get_forward_speed);
    ClassDB::bind_method(D_METHOD("get_ground_relative_speed"), &DHVehicle::get_ground_relative_speed);
    ClassDB::bind_method(D_METHOD("get_wheel_collider_id", "wheel"), &DHVehicle::get_wheel_collider_id);
    ClassDB::bind_method(D_METHOD("get_engine_rpm"), &DHVehicle::get_engine_rpm);
    ClassDB::bind_method(D_METHOD("get_gear"), &DHVehicle::get_gear);
    ClassDB::bind_method(D_METHOD("is_wheel_in_contact", "wheel"), &DHVehicle::is_wheel_in_contact);
    ClassDB::bind_method(D_METHOD("get_wheel_load", "wheel"), &DHVehicle::get_wheel_load);
    ClassDB::bind_method(D_METHOD("get_wheel_slip", "wheel"), &DHVehicle::get_wheel_slip);
    ClassDB::bind_method(D_METHOD("get_wheel_surface", "wheel"), &DHVehicle::get_wheel_surface);
    ClassDB::bind_method(D_METHOD("get_wheel_grip", "wheel"), &DHVehicle::get_wheel_grip);
    ClassDB::bind_method(D_METHOD("get_steer_angle"), &DHVehicle::get_steer_angle);
    ClassDB::bind_method(D_METHOD("get_steer_limit"), &DHVehicle::get_steer_limit);
    ClassDB::bind_method(D_METHOD("get_wheel_contact_point", "wheel"), &DHVehicle::get_wheel_contact_point);
    ClassDB::bind_method(D_METHOD("get_wheel_transform", "wheel"), &DHVehicle::get_wheel_transform);
    ClassDB::bind_static_method("DHVehicle", D_METHOD("consume_sim_time_usec"), &DHVehicle::consume_sim_time_usec);

#define DH_BIND(name)                                                                   \
    ClassDB::bind_method(D_METHOD("set_" #name, "value"), &DHVehicle::set_##name);      \
    ClassDB::bind_method(D_METHOD("get_" #name), &DHVehicle::get_##name);               \
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, #name), "set_" #name, "get_" #name);

    ADD_GROUP("Geometry", "");
    DH_BIND(wheelbase)
    DH_BIND(track_width)
    DH_BIND(wheel_radius)
    DH_BIND(mount_height)
    DH_BIND(axle_offset)
    ADD_GROUP("Suspension", "");
    DH_BIND(rest_length)
    DH_BIND(travel)
    DH_BIND(spring_rate)
    DH_BIND(bump_damping)
    DH_BIND(rebound_damping)
    DH_BIND(front_anti_roll)
    DH_BIND(rear_anti_roll)
    ADD_GROUP("Tires", "");
    DH_BIND(grip_scale)
    DH_BIND(peak_slip_ratio)
    DH_BIND(peak_slip_angle_deg)
    DH_BIND(sliding_grip)
    ADD_GROUP("Drivetrain", "");
    DH_BIND(engine_torque_scale)
    DH_BIND(brake_torque_front)
    DH_BIND(brake_torque_rear)
    DH_BIND(handbrake_torque)
    DH_BIND(max_steer_deg)
    DH_BIND(drag_area)
#undef DH_BIND
    ClassDB::bind_method(D_METHOD("set_powered", "powered"), &DHVehicle::set_powered);
    ClassDB::bind_method(D_METHOD("get_powered"), &DHVehicle::get_powered);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "powered"), "set_powered", "get_powered");
    ClassDB::bind_method(D_METHOD("set_locked_differential", "locked"), &DHVehicle::set_locked_differential);
    ClassDB::bind_method(D_METHOD("get_locked_differential"), &DHVehicle::get_locked_differential);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "locked_differential"), "set_locked_differential",
                 "get_locked_differential");
    ADD_GROUP("Wheel Rays", "");
    ClassDB::bind_method(D_METHOD("set_wheel_collision_mask", "mask"), &DHVehicle::set_wheel_collision_mask);
    ClassDB::bind_method(D_METHOD("get_wheel_collision_mask"), &DHVehicle::get_wheel_collision_mask);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "wheel_collision_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS),
                 "set_wheel_collision_mask", "get_wheel_collision_mask");

    ClassDB::bind_method(D_METHOD("get_driver_input"), &DHVehicle::get_driver_input);
    ClassDB::bind_method(D_METHOD("set_damage_enabled", "enabled"), &DHVehicle::set_damage_enabled);
    ClassDB::bind_method(D_METHOD("get_damage_enabled"), &DHVehicle::get_damage_enabled);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "damage_enabled"), "set_damage_enabled", "get_damage_enabled");
    ClassDB::bind_method(D_METHOD("set_fragility", "value"), &DHVehicle::set_fragility);
    ClassDB::bind_method(D_METHOD("get_fragility"), &DHVehicle::get_fragility);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fragility"), "set_fragility", "get_fragility");
    ClassDB::bind_method(D_METHOD("get_zone_health", "zone"), &DHVehicle::get_zone_health);
    ClassDB::bind_method(D_METHOD("is_alive"), &DHVehicle::is_alive);
    ClassDB::bind_method(D_METHOD("apply_impact", "local_point", "impulse"), &DHVehicle::apply_impact);
    ClassDB::bind_method(D_METHOD("reset_damage"), &DHVehicle::reset_damage);
    ClassDB::bind_method(D_METHOD("get_damage_state"), &DHVehicle::get_damage_state);
    ClassDB::bind_method(D_METHOD("set_damage_state", "bytes"), &DHVehicle::set_damage_state);
    ADD_SIGNAL(MethodInfo("impacted", PropertyInfo(Variant::VECTOR3, "local_point"),
                          PropertyInfo(Variant::VECTOR3, "local_normal"), PropertyInfo(Variant::FLOAT, "impulse"),
                          PropertyInfo(Variant::FLOAT, "damage")));
    ADD_SIGNAL(MethodInfo("destroyed"));
}

}  // namespace dh
