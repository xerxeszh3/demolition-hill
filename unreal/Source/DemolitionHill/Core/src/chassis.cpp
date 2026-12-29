// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/chassis.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace dh::port {
namespace {
constexpr double kMovingGroundSpeed = 0.5;  // m/s
constexpr double kBrakePressed = 0.1;
constexpr double kResting = 0.15;  // of a pedal: no more than a foot on it, or a worn trigger
constexpr double kClearly = 0.05;  // more than the other pedal
constexpr double kReverseBelow = 3.0;  // m/s ahead a manual's reverse goes in at
constexpr double kFloored = 0.9, kKickdown = 0.6;  // of the throttle, and of the redline in the gear below
constexpr double kIdlePull = 0.05;     // of the throttle
constexpr double kDriveBelow = 3.0, kDriveAfter = 1.0, kDriveAnyway = 2.5;  // m/s backwards, s and s
// Lean (sine) at which a tyre is fully on its edge. Next to nothing, but it
// keeps the contact point from jumping about on level ground.
constexpr double kEdgeLean = 0.0005;
// An axle keeps its tyres flat on the ground until the car has leaned this
// far; from there it goes up on their edges.
constexpr double kFlatUntil = 0.2, kOnEdgeFrom = 0.4;
// A wheel that's locked pushes a wedge of whatever is loose ahead of it, as one
// going sideways does beside it (SurfaceGrip::plow). On loose gravel cars with
// anti-lock brakes, which never build one, took 27 % further to stop in NHTSA's
// tests (SAE 1999-01-1287), and less far on everything firmer, packed snow and
// clay among it: there's nothing there to push.
constexpr double kWedge = 2.0, kWedgeFrom = 0.3, kFirmPlow = 0.05;
constexpr double kWedgeBelow = 1.0;  // m/s it fades out at
}

vehicle::DriverInput without_resting(const vehicle::DriverInput& pedals) {
    vehicle::DriverInput out = pedals;
    double& lesser = out.brake < out.throttle ? out.brake : out.throttle;
    if (std::abs(out.throttle - out.brake) > kClearly && lesser <= kResting) {
        lesser = 0.0;
    }
    return out;
}

Vec3 Chassis::mount(int wheel) const {
    const bool left = wheel == vehicle::kFrontLeft || wheel == vehicle::kRearLeft;
    const bool front = wheel < vehicle::kRearLeft;
    return {params_.track_width * (left ? -0.5 : 0.5), mount_height, params_.wheelbase * (front ? -0.5 : 0.5) + axle_offset};
}

Vec3 Chassis::wheel_center(int wheel) const {
    const WheelHit& hit = hits_[static_cast<std::size_t>(wheel)];
    const double rest = params_.suspension.rest_length;
    Vec3 at = mount(wheel);
    at.y -= rest - (hit.hit ? std::min(hit.compression, rest) : 0.0);
    return at;
}

WheelHit Chassis::land(int wheel, const Pose& pose, const Vec3& ground_point, const Vec3& ground_normal) const {
    WheelHit hit;
    const double facing = pose.up.dot(ground_normal);
    if (facing < kMinGroundNormalDot) {
        return hit;  // a wall
    }
    // The point of the cylinder that sticks out furthest toward the ground.
    const double lean = pose.right.dot(ground_normal);
    const Vec3 inward = ground_normal - pose.right * lean;
    const double edge = on_edges ? std::clamp(lean / kEdgeLean, -1.0, 1.0)
                                 : std::copysign(std::clamp((std::abs(lean) - kFlatUntil) / (kOnEdgeFrom - kFlatUntil), 0.0, 1.0), lean);
    const Vec3 lowest = inward.normalized() * -params_.wheel_radius - pose.right * (kWheelWidth * 0.5 * edge);
    const Vec3 top = pose.to_world(mount(wheel)) + lowest;
    const double rest = params_.suspension.rest_length;
    const double drop = std::max((top - ground_point).dot(ground_normal) / facing, 0.0);
    if (drop >= rest) {
        return hit;  // hanging free
    }
    hit.hit = true;
    hit.compression = rest - drop;
    hit.normal = ground_normal;
    hit.point = top - pose.up * drop;
    return hit;
}

void Chassis::reset() {
    sim_.reset();
    input_ = {};
    braked_ = may_back_up_ = false;
    waiting_ = kNotWaiting;
    turning_back_ = 0.0;
}

bool Chassis::goes_in(int gear) const {
    return gear < 0 ? ground_speed_ < kReverseBelow : sim_.can_engage(gear, ground_speed_);
}

vehicle::DriverInput Chassis::to_gearbox(bool stays, double dt) {
    vehicle::DriverInput out = without_resting(vehicle::sanitize(input_));
    waiting_ = kNotWaiting;
    if (on_edges) {
        return input_;  // the Godot game's cars do what that has them do
    }
    const int now = sim_.telemetry().gear;
    const bool automatic = out.gear == vehicle::kAutomatic;
    const bool ahead = out.throttle > std::max(out.brake + kClearly, kBrakePressed);
    const bool stopped = std::abs(ground_speed_) < params_.gearbox.reverse_engage_speed;

    if (automatic && now < 0 && ahead) {
        // Brakes, and drive once it has all but stopped. If it doesn't stop,
        // because somebody pushes it, drive all the same.
        out.brake = 0.0;
        turning_back_ += dt;
        const bool in_time = turning_back_ > (ground_speed_ > -kDriveBelow ? kDriveAfter : kDriveAnyway);
        if (in_time && !stays && !stopped) {
            out.gear = 1;  // for one tick, as if with a lever
        }
    } else {
        turning_back_ = 0.0;
    }
    if (automatic && now > 1 && out.throttle > kFloored && !sim_.telemetry().shifting) {
        // Down a gear with the foot to the floor. The gearbox does that by
        // itself only when it's all but idling.
        const vehicle::GearboxParams& box = params_.gearbox;
        const double lower = ground_speed_ / params_.wheel_radius * box.forward_ratios[static_cast<std::size_t>(now) - 2] * box.final_drive * 30.0 / kPi;
        if (lower < params_.engine.redline_rpm * kKickdown) {
            out.gear = now - 1;  // for one tick, as above
        }
    }
    if (automatic && now >= 0 && stopped && out.brake <= kResting) {
        out.brake = std::min(out.brake, kBrakePressed);  // not enough to ask for reverse
    }

    if (!automatic && out.gear != now && out.gear != 0 && !goes_in(out.gear)) {
        waiting_ = out.gear;
        if (out.gear < 0) {
            out.gear = 0;
        } else {
            const int top = static_cast<int>(params_.gearbox.manual_ratios.empty() ? params_.gearbox.forward_ratios.size() : params_.gearbox.manual_ratios.size());
            while (out.gear <= top && !goes_in(out.gear)) {
                ++out.gear;
            }
            out.gear = out.gear > top ? 0 : out.gear;
        }
    }

    // An engine that's turned against its gear with the throttle shut would
    // push the way the car rolls. At idle it holds it back a little instead.
    if (now * ground_speed_ < 0.0 && !stopped) {
        double& pedal = automatic && now < 0 ? out.brake : out.throttle;
        pedal = std::max(pedal, kIdlePull);
    }
    return out;
}

ChassisForces Chassis::step(double dt, const BodyState& body,
                            const std::array<WheelHit, vehicle::kWheelCount>& hits) {
    ChassisForces out;
    const Vec3 up = body.pose.up;
    const Vec3 ahead = -body.pose.back;
    std::array<vehicle::WheelContact, vehicle::kWheelCount> contacts{};
    std::array<Vec3, vehicle::kWheelCount> rolling{};
    std::array<Vec3, vehicle::kWheelCount> sideways{};
    double speed_sum = 0.0;
    int touching = 0;
    bool on_moving_ground = false;
    hits_ = hits;

    for (std::size_t i = 0; i < hits.size(); ++i) {
        hits_[i].hit = hits[i].hit && hits[i].normal.dot(up) >= kMinGroundNormalDot;
        const WheelHit& hit = hits_[i];
        if (!hit.hit) {
            hits_[i].ground = last_ground_[i];  // the driving aids go on what it last stood on
            continue;
        }
        last_ground_[i] = hit.ground;
        // Steer angles come from the previous tick.
        const Vec3 steered = ahead.rotated(up, -sim_.wheels()[i].steer_angle);
        Vec3 along = steered - hit.normal * steered.dot(hit.normal);
        along = along.dot(along) < 1e-6 ? ahead : along.normalized();
        rolling[i] = along;
        sideways[i] = hit.normal.cross(along).normalized();

        const Vec3 v = body.velocity_at(hit.point) - hit.ground_velocity;
        on_moving_ground = on_moving_ground || hit.blocks_reverse || hit.ground_velocity.length() > kMovingGroundSpeed;
        speed_sum += v.dot(ahead);
        ++touching;
        vehicle::WheelContact& c = contacts[i];
        c.in_contact = true;
        c.compression = hit.compression;
        c.compression_velocity = -v.dot(up) + hit.rising;
        c.ground_vx = v.dot(along);
        c.ground_vy = v.dot(sideways[i]);
        c.ground = hit.ground.grip;
    }

    ground_speed_ = touching > 0 ? speed_sum / touching : body.linear_velocity.dot(ahead);
    const bool brakes = input_.brake > kBrakePressed;
    if (brakes != braked_) {
        braked_ = brakes;
        may_back_up_ = brakes && backs_up_aboard && std::abs(ground_speed_) < params_.gearbox.reverse_engage_speed;
    }
    const bool stays = on_moving_ground && !may_back_up_ && !(backs_up_aboard && sim_.telemetry().gear < 0);
    sim_.step(dt, to_gearbox(stays, dt), ground_speed_, contacts, stays);

    for (std::size_t i = 0; i < hits_.size(); ++i) {
        const vehicle::WheelOutput& w = sim_.wheels()[i];
        spin_[i] = std::fmod(spin_[i] - w.omega * dt, 2.0 * kPi);
        if (hits_[i].hit) {
            // What stands on a slope is pushed down it, however small the slope: that's
            // how a groove leads a tyre along and an edge has to be climbed.
            const Vec3 downhill = hits_[i].uphill * -w.suspension_force;
            const double rolls = contacts[i].ground_vx;
            const double drags = on_edges ? 0.0 : std::clamp((-w.slip_ratio * (rolls < 0.0 ? -1.0 : 1.0) - kWedgeFrom) / (1.0 - kWedgeFrom), 0.0, 1.0);
            const double wedge = -std::clamp(rolls / kWedgeBelow, -1.0, 1.0) * kWedge * std::max(hits_[i].ground.grip.plow - kFirmPlow, 0.0) * w.suspension_force * drags;
            out.wheels[i] = {true, up * w.suspension_force + rolling[i] * (w.fx + wedge) + sideways[i] * w.fy + downhill, hits_[i].point};
        }
    }
    const double speed = body.linear_velocity.length();
    if (speed > 0.1) {
        out.drag = body.linear_velocity * (-sim_.drag_force(speed) / speed);
    }
    return out;
}

}  // namespace dh::port
