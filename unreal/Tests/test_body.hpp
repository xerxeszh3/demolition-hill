// SPDX-License-Identifier: GPL-3.0-or-later
// The plain rigid body that stands in for the engine in these tests.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/line_driver.hpp"
#include "dh/port/oval_track.hpp"

struct TestCar {
    using Vec3 = dh::port::Vec3;

    dh::port::CarSetup setup;
    dh::port::Chassis chassis;
    dh::port::BodyState body;
    dh::port::DrivingAids aids;
    dh::port::KeyboardThrottle foot;
    dh::vehicle::GroundSample ground;
    const dh::port::OvalTrack* track = nullptr;  // flat and all one surface without
    dh::port::TrackGround track_ground;
    std::array<dh::port::WheelHit, dh::vehicle::kWheelCount> hits;
    Vec3 force, torque;

    TestCar(dh::port::BodyStyle style, int surface) : TestCar(dh::port::car_setup(style), surface) {}
    TestCar(const dh::port::CarSetup& what, int surface) : setup(what), chassis(what.params) {
        chassis.mount_height = setup.mount_height;
        chassis.axle_offset = setup.axle_offset;
        ground = {surface, dh::vehicle::surface_grip(surface)};
        dh::port::Pose start;
        start.origin = {0.0, 0.72, 0.0};
        place(start);
    }

    void place(const dh::port::Pose& at) {
        body.pose = at;
        body.center_of_mass = at.to_world(setup.center_of_mass);
        body.linear_velocity = body.angular_velocity = {};
    }

    void on_track(const dh::port::OvalTrack& oval) {
        track = &oval;
        track_ground = oval.ground();
    }

    void find_ground() {
        for (int i = 0; i < dh::vehicle::kWheelCount; ++i) {
            dh::port::WheelHit& hit = hits[static_cast<std::size_t>(i)];
            const Vec3 mount = body.pose.to_world(chassis.mount(i));
            const dh::port::GroundPlane plane = track ? ground_under(*track, mount) : dh::port::GroundPlane{{}, {0.0, 1.0, 0.0}};
            hit = chassis.land(i, body.pose, plane.point, plane.normal);
            hit.ground = track ? track_ground.sample(mount.x, mount.z) : ground;
        }
    }

    void push(const Vec3& by, const Vec3& at) {
        force += by;
        torque += (at - body.center_of_mass).cross(by);
    }

    // Wheels and weight. Returns what the wheels did, for whatever they stand on.
    dh::port::ChassisForces wheels(double dt) {
        const dh::port::ChassisForces out = chassis.step(dt, body, hits);
        force += out.drag + Vec3{0.0, -dh::port::kGravity * setup.mass, 0.0};
        for (const dh::port::WheelForce& w : out.wheels) {
            if (w.active) {
                push(w.force, w.point);
            }
        }
        return out;
    }

    // What a torque does to the spin.
    Vec3 turned_by(const Vec3& by) const {
        const Vec3 t = body.pose.to_local_direction(by);
        const double det = setup.inertia_yy * setup.inertia_zz - setup.inertia_yz * setup.inertia_yz;
        return body.pose.turn({t.x / setup.inertia_xx, (setup.inertia_zz * t.y - setup.inertia_yz * t.z) / det,
                               (setup.inertia_yy * t.z - setup.inertia_yz * t.y) / det});
    }

    void speed_up(double dt) {
        body.linear_velocity += force * (dt / setup.mass);
        body.angular_velocity += turned_by(torque) * dt;
        force = torque = {};
    }

    void move(double dt) {
        body.center_of_mass += body.linear_velocity * dt;
        const double turned = body.angular_velocity.length() * dt;
        if (turned > 1e-12) {
            const Vec3 axis = body.angular_velocity.normalized();
            body.pose.right = body.pose.right.rotated(axis, turned).normalized();
            body.pose.up = body.pose.up.rotated(axis, turned);
            body.pose.up = (body.pose.up - body.pose.right * body.pose.up.dot(body.pose.right)).normalized();
            body.pose.back = body.pose.right.cross(body.pose.up);
        }
        body.pose.origin = body.center_of_mass - body.pose.turn(setup.center_of_mass);
    }

    void control(const dh::vehicle::DriverInput& keys, double dt) {
        dh::vehicle::DriverInput raw = keys;
        raw.throttle = foot.update(keys.throttle, chassis, dt);
        chassis.set_input(aids.update(chassis, body, raw, dt));
    }

    void tick(const dh::vehicle::DriverInput& keys, double dt) {
        find_ground();
        wheels(dt);
        speed_up(dt);
        move(dt);
        control(keys, dt);
    }

    double yaw() const { return std::atan2(-body.pose.back.x, body.pose.back.z) * 180.0 / dh::port::kPi; }
};

// The track's walls: a corner of the car that's beyond one is stopped there,
// scrapes along it and is eased back. Hardly any bounce, like concrete.
template <class Felt>
void meet_walls(TestCar& car, Felt felt) {
    using dh::port::Vec3;
    constexpr double kNose = 2.5, kSide = 0.95;  // m from the car's middle
    constexpr double kScrape = 0.4;              // friction
    const double half = car.track->track_width * 0.5;
    for (const Vec3& corner : {Vec3{-kSide, 0.0, -kNose}, Vec3{kSide, 0.0, -kNose}, Vec3{-kSide, 0.0, kNose}, Vec3{kSide, 0.0, kNose}}) {
        const Vec3 at = car.body.pose.to_world(corner);
        const dh::port::TrackCoords here = car.track->coords(at);
        const double beyond = std::abs(here.lateral) - half;
        if (beyond <= 0.0) {
            continue;
        }
        const Vec3 out = car.track->pose_at(here.along).right * (here.lateral > 0.0 ? 1.0 : -1.0);
        const Vec3 arm = at - car.body.center_of_mass;
        const auto give = [&](const Vec3& way) { return 1.0 / car.setup.mass + car.turned_by(arm.cross(way)).cross(arm).dot(way); };
        const auto knock = [&](const Vec3& by) {
            car.body.linear_velocity += by * (1.0 / car.setup.mass);
            car.body.angular_velocity += car.turned_by(arm.cross(by));
        };
        const Vec3 v = car.body.velocity_at(at);
        const double stop = (v.dot(out) + std::min(beyond * 4.0, 2.0)) / give(out);
        if (stop <= 0.0) {
            continue;  // on its way back already
        }
        knock(out * -stop);
        felt(at, -out, stop);
        const Vec3 along = v - out * v.dot(out);
        const double slide = along.length();
        if (slide > 0.01) {
            const Vec3 way = along * (1.0 / slide);
            knock(way * -std::min(kScrape * stop, slide / give(way)));
        }
    }
}
inline void meet_walls(TestCar& car) {
    meet_walls(car, [](const dh::port::Vec3&, const dh::port::Vec3&, double) {});
}
