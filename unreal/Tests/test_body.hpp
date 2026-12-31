// SPDX-License-Identifier: GPL-3.0-or-later
// The plain rigid body that stands in for the engine in these tests.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/climb.hpp"
#include "dh/port/crash.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/line_driver.hpp"
#include "dh/port/oval_track.hpp"
#include "dh/port/ruts.hpp"

struct TestCar {
    using Vec3 = dh::port::Vec3;

    dh::port::CarSetup setup;
    dh::port::Chassis chassis;
    dh::port::BodyState body;
    dh::port::DrivingAids aids;
    dh::port::KeyboardThrottle foot;
    dh::port::Help help = dh::port::Help::Full;
    dh::vehicle::GroundSample ground;
    const dh::port::OvalTrack* track = nullptr;  // flat and all one surface without
    dh::port::TrackGround track_ground;
    std::shared_ptr<dh::port::Ruts> ruts;  // whoever drives there shares them; the ground doesn't give without
    std::array<dh::port::RutFeel, dh::vehicle::kWheelCount> feels;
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

    void on_track(const dh::port::OvalTrack& oval, std::shared_ptr<dh::port::Ruts> given = nullptr) {
        track = &oval;
        ruts = std::move(given);
        track_ground = oval.ground();
    }

    void find_ground() {
        for (int i = 0; i < dh::vehicle::kWheelCount; ++i) {
            dh::port::WheelHit& hit = hits[static_cast<std::size_t>(i)];
            if (track && ruts) {
                hit = dh::port::land_on(*track, track_ground, *ruts, chassis, i, body.pose, feels[static_cast<std::size_t>(i)], 1.0 / 120.0);
                continue;
            }
            const Vec3 mount = body.pose.to_world(chassis.mount(i));
            const dh::port::GroundPlane plane = track ? ground_under(*track, mount) : dh::port::GroundPlane{{}, {0.0, 1.0, 0.0}};
            hit = chassis.land(i, body.pose, plane.point, plane.normal);
            hit.ground = track ? track_ground.sample(mount.x, mount.z, chassis.tyres, chassis.ground_speed()) : ground;
        }
    }

    void push(const Vec3& by, const Vec3& at) {
        force += by;
        torque += (at - body.center_of_mass).cross(by);
    }

    // Wheels and weight. Returns what the wheels did, for whatever they stand on.
    dh::port::ChassisForces wheels(double dt) {
        const dh::port::ChassisForces out = chassis.step(dt, body, hits);
        if (ruts) {
            dh::port::press_in(*ruts, chassis, body, hits, dt);
        }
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
        return setup.turned_by(body.pose, by);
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
        chassis.set_input(aids.update(chassis, body, raw, dt, help));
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

// The game's own crashes, between these cars and into the track's walls. There's
// no engine here to keep the rigid cores apart, but they seldom meet.
struct CrashTest {
    dh::port::Crashes all;

    explicit CrashTest(const dh::port::OvalTrack& track) : all(track) {}
    void add(const dh::port::CarSetup& setup) { all.bodies.push_back(dh::port::CrashBody::car(setup)); }

    // Before the wheels, after find_ground: some may be on somebody's car.
    void climb(std::vector<TestCar>& cars) {
        for (std::size_t i = 0; i < cars.size(); ++i) {
            all.bodies[i].state = cars[i].body;
            all.bodies[i].there = true;
            all.bodies[i].stands_on(cars[i].chassis);
        }
        for (std::size_t i = 0; i < cars.size(); ++i) {
            for (int k = 0; k < dh::vehicle::kWheelCount; ++k) {
                dh::port::WheelHit& hit = cars[i].hits[static_cast<std::size_t>(k)];
                hit = all.under_wheel(static_cast<int>(i), cars[i].chassis, k, cars[i].body.pose, hit);
            }
        }
    }
    // What car i's wheels did, to it and to whoever is under them.
    void tread(std::vector<TestCar>& cars, std::size_t i, const dh::port::ChassisForces& forces, double dt) {
        const dh::port::Crashes::Climb climb = all.climb(static_cast<int>(i), cars[i].chassis, cars[i].body, cars[i].hits, forces, dt);
        cars[i].torque += climb.torque;
        for (const dh::port::Crashes::Trodden& each : climb.wheels) {
            if (each.who != dh::port::kNobody) {
                cars[i].push(each.back, each.point);
                cars[static_cast<std::size_t>(each.who)].push(each.down, each.point);
            }
        }
    }

    // After the wheels, before anything speeds up. `of`: the TestCar in each.
    template <class Cars, class Of>
    void press(Cars& cars, double dt, Of of) {
        for (std::size_t i = 0; i < all.bodies.size(); ++i) {
            all.bodies[i].state = of(cars[i]).body;
            all.bodies[i].there = true;
        }
        all.step(dt);
        for (std::size_t i = 0; i < all.bodies.size(); ++i) {
            of(cars[i]).force += all.bodies[i].force;
            of(cars[i]).torque += all.bodies[i].torque;
        }
    }
    void press(std::vector<TestCar>& cars, double dt) {
        press(cars, dt, [](TestCar& car) -> TestCar& { return car; });
    }
};
