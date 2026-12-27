// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/rig.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

using namespace trailer;

constexpr double kDegrees = 180.0 / kPi;

constexpr double kToeClearance = 0.07;  // m the ramp's toe hangs off the ground at least
constexpr double kRaiseLimit = 0.35;    // rad
constexpr double kRaiseSpeed = 0.6;     // rad/s

constexpr double kSnowChains = 1.35;
constexpr double kBaseSpeed = 9.5;                         // m/s
constexpr double kPavingSpeed[] = {1.0, 1.0, 0.75};        // at full speed nobody would catch it in the snow
constexpr double kPlateGrip = 0.62;                        // the deck is tread plate, wet or dry
constexpr double kRainSpeed = 0.93, kRainGrip = 0.8;       // of the next two and of kBaseSpeed: it has passengers
// Shoving on the deck: a car that's hit or pushed loses its footing for a
// moment, unless its driver has their foot down, and then it bites. Between
// cars of one weight on plain steel nobody would ever get anybody off. Only
// standing up against somebody is no push: they'd both slide off in a turn.
constexpr double kKnock = 0.6;       // m/s
constexpr double kJostledFor = 0.6;  // s
constexpr double kJostledGrip = 0.14;
constexpr double kDrivenGrip = 0.8;
constexpr double kDrivenSliding = 0.9;
constexpr double kShove = 0.5;  // of its weight
// Up against each other: the outlines of their bodies, and a hand's breadth.
constexpr double kReachAhead = kLowerBox.size.z * 0.5 + 0.06, kReachAside = kLowerBox.size.x * 0.5 + 0.06, kReachUp = 1.2;  // m
constexpr double kTruckGrip = 0.4;                         // g it plans its corners for, with a trailer pushing
constexpr double kTruckBraking = 2.0;                      // m/s^2
constexpr double kFoldedAngle = 80.0;                      // degrees

struct Profile {
    double speed_wobble, line_wobble, event_gap, strength, bias;
};
constexpr Profile kProfiles[] = {{0.10, 1.5, 10.0, 0.7, 1.0}, {0.18, 2.5, 5.0, 1.0, 1.0}, {0.22, 2.0, 7.0, 1.2, 1.06}};

double toward(double from, double to, double step) { return from + std::clamp(to - from, -step, step); }

// A wobble between -1 and 1 that never repeats, one bend per second or so.
double wobble(std::uint32_t seed, double t) {
    const auto at = [seed](std::int64_t i) {
        std::uint32_t h = seed * 374761393u + static_cast<std::uint32_t>(i) * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<double>(h ^ (h >> 16)) / 2147483647.5 - 1.0;
    };
    const double whole = std::floor(t);
    const double f = t - whole;
    const std::int64_t i = static_cast<std::int64_t>(whole);
    return at(i) + (at(i + 1) - at(i)) * f * f * (3.0 - 2.0 * f);
}

}  // namespace

CarSetup truck_setup(vehicle::Paving paving) {
    CarSetup truck;
    truck.name = truck.body = "Truck";
    truck.mass = 4000.0;
    truck.center_of_mass = {0.0, -0.1, 0.3};
    truck.lower = {{0.0, 0.0, 0.0}, {2.05, 0.8, 5.9}};
    truck.cabin = {{0.0, 0.8, -0.6}, {1.95, 0.85, 1.9}};
    truck.set_inertia({truck.lower, truck.cabin});
    truck.indestructible = true;
    truck.fragility = 0.0;
    vehicle::VehicleParams& p = truck.params;
    p.wheelbase = 3.5;
    p.track_width = 1.7;
    p.wheel_radius = 0.38;
    p.suspension.spring_rate = 120000.0;
    p.suspension.bump_damping = 7000.0;
    p.suspension.rebound_damping = 7000.0;
    p.engine.torque_scale = 1.8;
    p.max_brake_torque_front = 3500.0;
    p.max_brake_torque_rear = 2500.0;
    p.grip_scale = 1.2 * (paving == vehicle::Paving::Snow ? kSnowChains : 1.0);
    return truck;
}

CarSetup trailer_setup() {
    CarSetup it;
    it.name = "Trailer";
    it.mass = 2200.0;
    it.center_of_mass = {0.0, -0.1, 0.6};
    it.lower = kDeckBox;
    it.cabin = kTongueBox;
    it.set_inertia({kDeckBox, kTongueBox, {{0.0, -0.15, kDeckLength * 0.5 + 1.4}, {kRampWidth, 0.3, 2.6}}});
    it.indestructible = true;
    it.mount_height = -0.15;
    it.axle_offset = 1.4;
    vehicle::VehicleParams& p = it.params;
    p.wheelbase = 1.2;
    p.track_width = 2.0;
    p.wheel_radius = 0.33;
    p.suspension.rest_length = 0.35;
    p.suspension.travel = 0.2;
    p.suspension.spring_rate = 160000.0;
    p.suspension.bump_damping = 6000.0;
    p.suspension.rebound_damping = 9000.0;
    p.front_anti_roll = 30000.0;
    p.rear_anti_roll = 30000.0;
    p.max_brake_torque_front = 0.0;
    p.max_brake_torque_rear = 0.0;
    p.handbrake_torque = 0.0;
    p.grip_scale = 1.2;
    p.drag_area = 1.2;
    p.powered = false;
    return it;
}

double ramp_raise_wanted(const OvalTrack& track, const Pose& trailer) {
    double short_of = -1e9;  // m the toe is under its clearance, as built
    for (const double side : {-0.5, 0.5}) {
        const Vec3 toe = trailer.to_world({side * kRampWidth, kDeckTop - kRampDrop, kTail});
        const TrackCoords at = track.coords(toe);
        short_of = std::max(short_of, track.height_at(at.along, at.lateral) + kToeClearance - toe.y);
    }
    return std::clamp(short_of / kRampLength, 0.0, kRaiseLimit);
}

double move_ramp(double raise, double wanted, double dt) { return toward(raise, wanted, kRaiseSpeed * dt); }

WheelHit land_on_trailer(const Chassis& car, int wheel, const Pose& pose, const TrailerState& on) {
    const Pose& deck = on.body.pose;
    const double radius = car.params().wheel_radius;
    const double rest = car.params().suspension.rest_length;
    const Vec3 top = deck.to_local(pose.to_world(car.mount(wheel)));
    const double side = std::abs(top.x) - kWheelWidth * 0.5;
    if (side > kDeckWidth * 0.5 || top.z < -kDeckLength * 0.5 - radius || top.z > kTail + radius || top.y > 2.0) {
        return {};
    }
    // From the side it's a line: along the deck and down the ramp. The wheel
    // is a circle that comes down its travel until it touches.
    const Vec3 down = deck.to_local_direction(-pose.up);
    const double slope = std::atan2(kRampDrop, kRampLength) - on.ramp_raise;
    const double reach = std::hypot(kRampDrop, kRampLength);
    struct Corner {
        double y, z;
    };
    const Corner corners[] = {{kDeckTop, -kDeckLength * 0.5},
                              {kDeckTop, kDeckLength * 0.5},
                              {kDeckTop - std::sin(slope) * reach, kDeckLength * 0.5 + std::cos(slope) * reach}};
    double least = rest;
    Vec3 point, normal;
    bool found = false, on_ramp = false;
    const auto touch = [&](double drop, double y, double z, double ny, double nz, bool ramp) {
        drop = std::max(drop, 0.0);
        if (drop < least && (!ramp || side <= kRampWidth * 0.5)) {
            least = drop;
            point = {std::clamp(top.x, -kDeckWidth * 0.5, kDeckWidth * 0.5), y, z};
            normal = {0.0, ny, nz};
            found = true;
            on_ramp = ramp;
        }
    };
    for (int i = 0; i < 2; ++i) {
        const Corner a = corners[i], b = corners[i + 1];
        const double length = std::hypot(b.y - a.y, b.z - a.z);
        const double ny = (b.z - a.z) / length, nz = -(b.y - a.y) / length;
        const double above = (top.y - a.y) * ny + (top.z - a.z) * nz;
        const double falling = -(down.y * ny + down.z * nz);
        if (above <= 0.0 || falling < kMinGroundNormalDot) {
            continue;  // beneath it, or tipped up against it
        }
        const double drop = std::max((above - radius) / falling, 0.0);
        const double y = top.y + down.y * drop - ny * radius, z = top.z + down.z * drop - nz * radius;
        const double share = ((y - a.y) * (b.y - a.y) + (z - a.z) * (b.z - a.z)) / (length * length);
        if (share >= 0.0 && share <= 1.0) {
            touch(drop, y, z, ny, nz, i == 1);
        }
    }
    for (int i = 0; i < 3; ++i) {
        const Corner c = corners[i];
        const double oy = top.y - c.y, oz = top.z - c.z;
        const double half = oy * down.y + oz * down.z;
        const double root = half * half - (oy * oy + oz * oz - radius * radius) * (down.y * down.y + down.z * down.z);
        if (oy <= 0.0 || root < 0.0 || oy * oy + oz * oz < radius * radius) {
            continue;
        }
        const double drop = (-half - std::sqrt(root)) / (down.y * down.y + down.z * down.z);
        if (drop >= 0.0) {
            touch(drop, c.y, c.z, (oy + down.y * drop) / radius, (oz + down.z * drop) / radius, i == 2);
        }
    }
    if (!found) {
        return {};
    }
    WheelHit hit = car.land(wheel, pose, deck.to_world(point), deck.turn(normal));
    const int surface = static_cast<int>(on_ramp ? vehicle::Surface::Wood : vehicle::Surface::Steel);
    hit.ground = {surface, vehicle::surface_grip(surface)};
    if (car.foot_down()) {
        hit.ground.grip.mu = kDrivenGrip;
        hit.ground.grip.sliding = kDrivenSliding;
    } else if (car.left_alone_for < kJostledFor) {
        hit.ground.grip.mu = kJostledGrip;
    } else if (!on_ramp) {
        hit.ground.grip.mu = kPlateGrip;
    }
    hit.ground_velocity = on.body.velocity_at(hit.point);
    hit.blocks_reverse = true;
    return hit;
}

double shove_of(const Chassis& car, double mass) {
    return car.foot_down() ? std::clamp(car.steering(), -1.0, 1.0) * kShove * kGravity * mass : 0.0;
}

Shoved shoved(const Pose& me, const SeenCar& by) {
    const Vec3 nose = by.pose.to_world({0.0, 0.0, -kReachAhead});
    if (by.shove == 0.0 || by.pose.to_local(me.origin).z > -kReachAhead * 0.5 || !touching(me, by.pose)) {
        return {{}, nose};
    }
    return {by.pose.right * by.shove, nose};
}

bool jostles(const Pose& me, const Vec3& velocity, const SeenCar& by) {
    // How fast they're closing in, and not just how differently they move: the
    // deck turns under both.
    const double closing = (by.velocity - velocity).dot((me.origin - by.pose.origin).normalized());
    return touching(me, by.pose) && (by.pushes || by.shove != 0.0 || closing > kKnock);
}

bool touching(const Pose& a, const Pose& b) {
    const Vec3 apart = b.origin - a.origin;
    if (std::abs(apart.y) > kReachUp) {
        return false;
    }
    for (const Vec3& axis : {a.right, a.back, b.right, b.back}) {
        const double reach = kReachAside * (std::abs(axis.dot(a.right)) + std::abs(axis.dot(b.right))) +
                             kReachAhead * (std::abs(axis.dot(a.back)) + std::abs(axis.dot(b.back)));
        if (std::abs(axis.dot(apart)) > reach) {
            return false;
        }
    }
    return true;
}

bool carries(const Pose& trailer, const Vec3& car, int wheels_on) {
    const Vec3 at = trailer.to_local(car);
    return wheels_on >= 2 && std::abs(at.x) <= kDeckWidth * 0.5 && std::abs(at.z) <= kDeckLength * 0.5 &&
           at.y > kDeckTop - 0.3 && at.y < kDeckTop + 2.5;
}

RigPoses rig_poses(const OvalTrack& track, double along, double lateral, double height) {
    RigPoses out;
    out.truck = track.pose_at(along, lateral);
    out.truck.origin.y += 0.75 + height;
    const Vec3 hitch = out.truck.to_world(kTruckHitch);
    const double hitch_at = along - (hitch - out.truck.origin).length();
    // Tail first: the deck's middle then hangs over the inside of a turn,
    // where a slope is lower, instead of the tail digging into the outside.
    const double tail_at = hitch_at + kHitch.z - kTail;
    Pose& pose = out.trailer;
    pose.back = (track.point_at(tail_at, lateral) - track.point_at(hitch_at, lateral)).normalized();
    pose.right = track.pose_at((hitch_at + tail_at) * 0.5, lateral).up.cross(pose.back).normalized();
    pose.up = pose.back.cross(pose.right);
    pose.origin = hitch - pose.turn(kHitch);
    return out;
}

double hitch_angle(const Pose& truck, const Pose& trailer) {
    return std::acos(std::clamp(truck.back.dot(trailer.back), -1.0, 1.0)) * kDegrees;
}

double steer_toward(const BodyState& body, const Vec3& target, double gain) {
    const Vec3 local = body.pose.to_local(target);
    const double steer = std::atan2(local.x, -local.z) * gain + body.angular_velocity.y * 0.35;
    const double limit = std::clamp(7.0 / std::max(body.linear_velocity.length(), 1.0), 0.25, 1.0);
    return std::clamp(steer, -limit, limit);
}

double Dice::roll(double from, double to) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return from + (to - from) * (state / 4294967296.0);
}

TruckBehavior::TruckBehavior(std::uint32_t seed, Personality who, double base_speed, double max_lateral)
    : target_speed(base_speed), who_(who), seed_(seed), dice_{seed | 1u}, base_speed_(base_speed), max_lateral_(max_lateral) {
    next_event_in_ = event_gap();
}

double TruckBehavior::event_gap() { return kProfiles[static_cast<int>(who_)].event_gap * dice_.roll(0.7, 1.5); }

void TruckBehavior::step(double dt) {
    const Profile& profile = kProfiles[static_cast<int>(who_)];
    time_ += dt;
    if (event != Event::None) {
        event_left_ -= dt;
        if (event_left_ <= 0.0) {
            event = Event::None;
            next_event_in_ = event_gap();
        }
    } else if ((next_event_in_ -= dt) <= 0.0) {
        ++events;
        event = static_cast<Event>(1 + std::min(static_cast<int>(dice_.roll(0.0, 3.0)), 2));
        event_scale_ = profile.strength * dice_.roll(0.6, 1.0);
        event_side_ = dice_.roll() < 0.5 ? 1.0 : -1.0;
        event_left_ = event == Event::BrakeTap ? dice_.roll(0.6, 1.2) : event == Event::Surge ? dice_.roll(1.5, 2.5) : dice_.roll(2.0, 4.0);
    }
    double factor = (1.0 + profile.speed_wobble * wobble(seed_, time_ * 0.16)) * profile.bias;
    double lateral = profile.line_wobble * wobble(seed_ + 7919u, time_ * 0.1);
    factor *= event == Event::BrakeTap ? 1.0 - 0.35 * event_scale_ : event == Event::Surge ? 1.0 + 0.2 * event_scale_ : 1.0;
    lateral += event == Event::LazyLine ? 2.0 * event_scale_ * event_side_ : 0.0;
    const double wanted = base_speed_ * std::clamp(factor, 0.6, 1.35);
    target_speed += std::clamp(wanted - target_speed, -3.0 * dt, 1.5 * dt);
    lateral_offset = toward(lateral_offset, std::clamp(lateral, -max_lateral_, max_lateral_), dt);
}

TruckDriver::TruckDriver(const OvalTrack& track, std::uint32_t seed) {
    Dice dice{seed | 1u};
    dice.roll();
    const auto who = static_cast<TruckBehavior::Personality>(std::min(static_cast<int>(dice.roll(0.0, 3.0)), 2));
    behavior_ = TruckBehavior(seed, who, kBaseSpeed * kPavingSpeed[static_cast<int>(track.paving)] * (track.raining ? kRainSpeed : 1.0), track.track_width * 0.5 - 4.0);
}

vehicle::DriverInput TruckDriver::update(const OvalTrack& track, const Chassis& truck, const RigState& rig, double dt) {
    behavior_.step(dt);
    const double speed = truck.ground_speed();
    folded_for_ = hitch_angle(rig.truck.pose, rig.trailer.body.pose) > kFoldedAngle ? folded_for_ + dt : 0.0;
    stuck_for_ = std::abs(speed) < 1.0 ? stuck_for_ + dt : 0.0;

    const double here = track.coords(rig.truck.pose.origin).along;
    vehicle::DriverInput out;
    out.steer = steer_toward(rig.truck, track.point_at(here + 9.0 + std::abs(speed) * 0.5, behavior_.lateral_offset), 1.8);
    const double corner = track.corner_speed_limit(here, behavior_.lateral_offset, kTruckGrip * (track.raining ? kRainGrip : 1.0), kTruckBraking);
    const double error = std::min(behavior_.target_speed, corner) - speed;
    speed_integral_ = std::clamp(speed_integral_ + error * dt * 0.1, -0.3, 0.5);
    if (error < -1.2) {
        out.brake = std::clamp(-error * 0.15, 0.0, 0.5);
        speed_integral_ = 0.0;
    } else {
        out.throttle = std::clamp(0.2 + error * 0.3 + speed_integral_, 0.0, 1.0);
    }
    // Eases off when the back tyres break loose. The slip ratio means little
    // near a standstill, so it goes by how fast they slip.
    const double ratio = std::max(truck.sim().wheels()[2].slip_ratio, truck.sim().wheels()[3].slip_ratio);
    const bool spinning = ratio > 0.15 && ratio * std::max(std::abs(speed), 0.5) > 1.2;
    traction_limit_ = std::clamp(traction_limit_ + (spinning ? -2.5 : 0.6) * dt, std::abs(speed) < 4.0 ? 0.45 : 0.1, 1.0);
    out.throttle = std::min(out.throttle, traction_limit_);
    return out;
}

}  // namespace dh::port
