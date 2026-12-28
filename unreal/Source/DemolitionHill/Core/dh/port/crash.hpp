// SPDX-License-Identifier: GPL-3.0-or-later
// Crashes between everything on wheels, and into the walls: what presses into
// a car's crumple zones, and how that pushes everybody. All of a step at once,
// so that both sides of a crash get the same force. After Jim Smith's
// vehicle_crumple.cpp (see crumple.hpp), without an engine to ask.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/crumple.hpp"
#include "dh/port/gear.hpp"
#include "dh/port/oval_track.hpp"

namespace dh::port {

// The part of a derby car that never folds: all of it that collides with the
// others as a solid thing. The full boxes only meet the ground.
constexpr ColliderBox kCoreBox{{0.0, 0.0, 0.0}, {1.6, 0.7, 4.2}};
constexpr ColliderBox kCoreCabinBox{{0.0, 0.65, 0.3}, {1.6, 0.6, 2.6}};

// A box that something solid is made of, tipped about its x axis (rad).
struct SolidBox {
    ColliderBox box;
    double tip = 0.0;
};

// What a hit from another car does to one's grip: it loses hold of the ground
// at the end that was hit, and finds it again within a second.
struct Shaken {
    double front = 0.0, rear = 0.0;  // 0..1

    void hit(double z, double speed_change);  // where along the car, m, and how hard, m/s
    void settle(double dt);
    vehicle::HandlingModifiers on(vehicle::HandlingModifiers handling) const;
};

// Somebody pressing on a car, added up until it's taken.
struct Press {
    int other = 0;          // body, or kWall
    Vec3 point, push;       // car space, weighted by force
    double weight = 0.0;
    double impulse = 0.0;   // N*s so far, less what's only leaning
    double expected = 0.0;  // N*s the whole crash should come to, going by how fast they met
};
constexpr int kWall = -1;
constexpr int kNobody = -1;
constexpr int kUnderWheels = 1000;  // and whose: a Press from above

struct CrashBody {
    CrashBody() = default;
    static CrashBody car(const CarSetup& setup);
    static CrashBody solid(const CarSetup& setup, std::vector<SolidBox> boxes);
    // Where its wheels are, before each step; it only matters for big ones (climb.hpp).
    void stands_on(const Chassis& chassis);

    CarSetup setup;
    bool folds = false;           // has crumple zones; or else it's these:
    std::vector<SolidBox> boxes;
    bool drives = true;           // a hit from it swings a car round and shakes it
    CarTop top{};                 // what a big wheel climbs (climb.hpp), and how flat it has been driven, m
    std::array<double, 3> flat{};  // hood, roof, deck
    bool big_wheels = false;
    std::array<Vec3, vehicle::kWheelCount> wheels{};  // their middles, car space
    std::array<int, vehicle::kWheelCount> on{kNobody, kNobody, kNobody, kNobody};  // the body each stands on
    std::array<double, vehicle::kWheelCount> deep{};  // m further up than each can go at once

    // Before each step:
    BodyState state;
    bool there = false;  // left out of it, or else
    // After it:
    Vec3 force, torque;  // about the centre of mass
    // From step to step:
    Crumple metal;
    Shaken shaken;
    std::vector<Press> presses;
};

class Crashes {
public:
    Crashes() = default;
    explicit Crashes(const OvalTrack& track);

    std::vector<CrashBody> bodies;
    void step(double dt);

    // What wheel `wheel` of body `me` stands on: `ground`, or somebody's car.
    WheelHit under_wheel(int me, const Chassis& chassis, int wheel, const Pose& pose, const WheelHit& ground);
    // What standing on others does besides the wheels' own forces, after the
    // chassis' step: `torque` and `back` are on me, `down` on those underneath.
    struct Trodden {
        int who = kNobody;
        Vec3 back, down, point;
    };
    struct Climb {
        std::array<Trodden, vehicle::kWheelCount> wheels;
        Vec3 torque;
    };
    Climb climb(int me, const Chassis& chassis, const BodyState& state, const std::array<WheelHit, vehicle::kWheelCount>& hits, const ChassisForces& forces, double dt);

private:
    struct Push {
        Vec3 point, normal;  // out of the other, into this one
        double force = 0.0, closing = 0.0;
    };
    void cars(int a, int b);
    void press_on_car(int a, int b, bool turned);
    void press_on_solid(int a, int b);
    void press_on_walls(int a);
    void press_on_wheels(int a, int by, bool turned);
    // `who` has a wheel of `by` on it, and that much on the wheel.
    void tread_on(int who, int by, const Vec3& force, const Vec3& point, double dt);
    void press_on_boxes(CrashBody& car, const Pose& place, const BodyState* moving, const std::vector<SolidBox>& boxes);
    void apply(int a, int b, double dt);

    OvalTrack track_;
    std::vector<Pose> cut_places_;               // the straight walls across the eight's corners
    std::vector<std::vector<SolidBox>> cuts_;
    std::vector<Push> pushes_;                   // of the pair at hand
};

// The solid things on the hill, for `CrashBody::solid`.
std::vector<SolidBox> truck_boxes(const CarSetup& truck);
std::vector<SolidBox> trailer_boxes();

}  // namespace dh::port
