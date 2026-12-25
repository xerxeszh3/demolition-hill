// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/chassis.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace dh::port {
namespace {
constexpr double kMovingGroundSpeed = 0.5;  // m/s
constexpr double kBrakePressed = 0.1;
// Lean (sine) at which a tyre is fully on its edge. Next to nothing, but it
// keeps the contact point from jumping about on level ground.
constexpr double kEdgeLean = 0.0005;
// An axle keeps its tyres flat on the ground until the car has leaned this
// far; from there it goes up on their edges.
constexpr double kFlatUntil = 0.2, kOnEdgeFrom = 0.4;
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
        c.compression_velocity = -v.dot(up);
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
    sim_.step(dt, input_, ground_speed_, contacts, stays);

    for (std::size_t i = 0; i < hits_.size(); ++i) {
        const vehicle::WheelOutput& w = sim_.wheels()[i];
        spin_[i] = std::fmod(spin_[i] - w.omega * dt, 2.0 * kPi);
        if (hits_[i].hit) {
            out.wheels[i] = {true, up * w.suspension_force + rolling[i] * w.fx + sideways[i] * w.fy, hits_[i].point};
        }
    }
    const double speed = body.linear_velocity.length();
    if (speed > 0.1) {
        out.drag = body.linear_velocity * (-sim_.drag_force(speed) / speed);
    }
    return out;
}

}  // namespace dh::port
