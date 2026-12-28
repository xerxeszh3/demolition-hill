// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/climb.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dh::port {
namespace {

constexpr double kFoot = -0.45;       // m; where the slope up its sides and ends begins
constexpr double kSideSlope = 0.5;   // m it takes to get up there
constexpr double kPillars = 0.4;     // m, the same beside the roof
constexpr double kSinks = 0.05;       // m a tyre presses itself in
constexpr double kFloor = 0.35;       // m from the middle to the underside
constexpr double kSteepest = 68.0 * kPi / 180.0;  // round the tyre from its lowest point; kMinGroundNormalDot says no more
constexpr int kLooks = 34;            // each way round it
constexpr double kNearEnough = 7.0;   // m
constexpr double kHoldsBack = 0.4, kMostBack = 0.5;  // of what the slope would, and of the spring's push
constexpr double kMostLoad = 2.5;     // times what a wheel carries standing: the metal gives way before it's more
constexpr double kPastStop = 0.07;     // m, for the same reason
constexpr double kReachIn = 0.35;     // m that a wheel's inside counts for more, or a car just fits between a pair
constexpr double kLightTread = 5e3, kFlatAt = 3e4;  // N on one wheel that a car carries without harm, and that flattens it
constexpr double kFlattest[] = {0.10, 0.30, 0.10};  // m: hood, roof, deck
constexpr double kFlattens = 1.2;     // m/s
constexpr double kLeans = 0.25, kRights = 25.0, kSteadies = 2.5;  // sine of the tilt that's fine; N*m per kg beyond it, and per rad/s
constexpr double kGives = 0.75, kTooTall = 1.1, kStops = 30.0, kSlows = 8.0;  // m, m; m/s^2 for each wheel; 1/s
constexpr double kRises = 2.0, kSoaks = 6.0;  // m/s; 1/s for each wheel
constexpr double kLateral = 0.8;      // how squarely the side of a wheel is hit

double between(double at, double from, double low, double to, double high) {
    return low + (high - low) * std::clamp((at - from) / std::max(to - from, 1e-6), 0.0, 1.0);
}

}  // namespace

bool height_of(const CrashBody& car, double x, double z, double& height) {
    const double wide = car.setup.lower.size.x * 0.5, half = car.setup.lower.size.z * 0.5, side = std::abs(x);
    if (side >= wide || std::abs(z) >= half) {
        return false;
    }
    CarTop top = car.top;
    top.hood -= car.flat[0];
    top.roof -= car.flat[1];
    top.deck -= car.flat[2];
    const double nose = -half + (car.folds ? car.metal.dent_at(Crumple::kFront, x) : 0.0);
    const double tail = half - (car.folds ? car.metal.dent_at(Crumple::kRear, x) : 0.0);
    double body = 0.0;
    if (z < top.hood_to) {
        body = z < top.hood_from ? between(z, nose, kFoot, top.hood_from, top.hood) : top.hood;
    } else {
        body = z > top.deck_to ? between(z, top.deck_to, top.deck, tail, kFoot) : between(z, top.hood_to, top.hood, top.deck_from, top.deck);
    }
    height = std::min(body, between(wide - side, 0.0, kFoot, kSideSlope, top.roof));
    const double cabin = z < top.roof_from ? between(z, top.hood_to, top.hood, top.roof_from, top.roof) : between(z, top.roof_to, top.roof, top.deck_from, top.deck);
    if (z > top.hood_to && z < top.deck_from) {
        height = std::max(height, std::min(cabin, between(top.roof_wide * 0.5 + kPillars - side, 0.0, body, kPillars, top.roof)));
    }
    return true;
}

WheelHit land_on_car(const Chassis& chassis, const CarSetup& setup, int wheel, const Pose& pose, const CrashBody& other, double& deep) {
    WheelHit hit;
    const Pose& its = other.state.pose;
    const double radius = chassis.params().wheel_radius, rest = chassis.params().suspension.rest_length;
    const Vec3 hangs = pose.to_world(chassis.mount(wheel)) - pose.up * rest;
    const Vec3 middle = its.to_local(hangs);
    // Which side of it is up.
    const double on_wheels = its.up.dot(pose.up), on_side = its.right.dot(pose.up);
    const bool stands = std::abs(on_wheels) > std::abs(on_side);
    const double rises = stands ? on_wheels : on_side;
    if ((its.origin - pose.origin).length() > kNearEnough || std::abs(rises) < kMinGroundNormalDot) {
        return hit;
    }
    if ((stands ? middle.y : middle.x) * (rises > 0.0 ? 1.0 : -1.0) + radius < -kFloor) {
        return hit;  // it's the other one that is on top
    }
    const double steer = chassis.sim().wheels()[static_cast<std::size_t>(wheel)].steer_angle;
    const Vec3 ahead = (-pose.back).rotated(pose.up, -steer), axle = pose.right.rotated(pose.up, -steer);
    const double tread = kWheelWidth * setup.fit.tread;
    double most = 0.0;
    const double inside = tread * 0.35 + kReachIn, outside = tread * 0.35;
    const bool left = wheel % 2 == 0;
    for (const double across : {left ? -outside : -inside, 0.0, left ? inside : outside}) {
        for (int look = -kLooks; look <= kLooks; ++look) {
            const double round = kSteepest * look / kLooks;
            const Vec3 out = ahead * std::sin(round) - pose.up * std::cos(round);
            const Vec3 at = hangs + axle * across + out * radius;
            const Vec3 there = its.to_local(at);
            double height = 0.0, now = 0.0;
            if (!stands) {
                now = rises > 0.0 ? there.x : -there.x;
                height = other.setup.lower.size.x * 0.5;
                if (there.y < -kFloor || there.y > other.setup.cabin.center.y || std::abs(there.z) > other.setup.lower.size.z * 0.5) {
                    continue;
                }
            } else if (rises < 0.0) {
                now = -there.y;
                height = kFloor;
                if (std::abs(there.x) > other.setup.lower.size.x * 0.5 || std::abs(there.z) > other.setup.lower.size.z * 0.5) {
                    continue;
                }
            } else {
                now = there.y;
                if (!height_of(other, there.x, there.z, height)) {
                    continue;
                }
            }
            const double lift = (height - kSinks - now) / std::abs(rises);
            if (lift > most) {
                most = lift;
                hit.normal = -out;
                hit.point = at - axle * (across - std::clamp(across, -outside, outside));
            }
        }
    }
    if (!(most > 0.0)) {
        return hit;
    }
    hit.hit = true;
    const double stands_in = setup.mass * kGravity * 0.25 / chassis.params().suspension.spring_rate;
    hit.compression = std::min({most, rest, chassis.params().suspension.travel + kPastStop, stands_in * kMostLoad});
    hit.point += pose.up * hit.compression;
    deep = most - hit.compression;
    hit.ground_velocity = other.state.velocity_at(hit.point);
    const int surface = static_cast<int>(vehicle::Surface::Steel);
    hit.ground = {surface, vehicle::surface_grip(surface)};
    hit.ground.grip.mu = 1.3;  // it bites into it
    hit.ground.grip.sliding = 0.85;
    return hit;
}

Vec3 held_back(const Chassis& chassis, int wheel, const WheelHit& hit, const Vec3& up) {
    const double suspension_force = chassis.sim().wheels()[static_cast<std::size_t>(wheel)].suspension_force;
    const double facing = std::max(hit.normal.dot(up), kMinGroundNormalDot);
    const Vec3 back = (hit.normal - up * hit.normal.dot(up)) * (kHoldsBack / facing);
    const double much = back.length();
    return back * (std::max(suspension_force, 0.0) * (much > kMostBack ? kMostBack / much : 1.0));
}

void CrashBody::stands_on(const Chassis& chassis) {
    big_wheels = climbs(setup);
    for (int i = 0; big_wheels && i < vehicle::kWheelCount; ++i) {
        wheels[static_cast<std::size_t>(i)] = chassis.wheel_center(i);
    }
}

WheelHit Crashes::under_wheel(int me, const Chassis& chassis, int wheel, const Pose& pose, const WheelHit& ground) {
    CrashBody& mine = bodies[static_cast<std::size_t>(me)];
    int& on = mine.on[static_cast<std::size_t>(wheel)];
    on = kNobody;
    WheelHit best = ground;
    for (std::size_t i = 0; mine.big_wheels && i < bodies.size(); ++i) {
        const CrashBody& other = bodies[i];
        if (static_cast<int>(i) == me || !other.there || !other.drives) {
            continue;
        }
        double deep = 0.0;
        const WheelHit up = land_on_car(chassis, mine.setup, wheel, pose, other, deep);
        if (up.hit && (!best.hit || up.compression > best.compression)) {
            best = up;
            on = static_cast<int>(i);
            mine.deep[static_cast<std::size_t>(wheel)] = deep;
        }
    }
    return best;
}

Crashes::Climb Crashes::climb(int me, const Chassis& chassis, const BodyState& state, const std::array<WheelHit, vehicle::kWheelCount>& hits, const ChassisForces& forces, double dt) {
    Climb out;
    const CrashBody& mine = bodies[static_cast<std::size_t>(me)];
    bool up_there = false;
    for (std::size_t i = 0; mine.big_wheels && i < hits.size(); ++i) {
        if (mine.on[i] == kNobody || !forces.wheels[i].active) {
            continue;
        }
        Trodden& it = out.wheels[i];
        it.who = mine.on[i];
        it.point = forces.wheels[i].point;
        it.back = held_back(chassis, static_cast<int>(i), hits[i], state.pose.up);
        // Too tall a step for that speed: it runs into it instead.
        const Vec3 off = (hits[i].normal - state.pose.up * hits[i].normal.dot(state.pose.up)).normalized();
        const double closing = -(state.velocity_at(it.point) - hits[i].ground_velocity).dot(off);
        if (closing > 0.0) {
            it.back += off * (mine.setup.mass * std::min(kStops * std::clamp((mine.deep[i] - kGives) / (kTooTall - kGives), 0.0, 1.0), closing * kSlows));
        }
        // Metal that folds doesn't throw it back up.
        const double rising = (state.velocity_at(it.point) - hits[i].ground_velocity).dot(state.pose.up);
        const double pushes = chassis.sim().wheels()[i].suspension_force;
        it.back += state.pose.up * -std::min(std::max(rising - kRises, 0.0) * kSoaks * mine.setup.mass, pushes * 0.9);
        it.down = -(forces.wheels[i].force + it.back);
        tread_on(it.who, me, it.down, it.point, dt);
        up_there = true;
    }
    if (up_there && state.pose.up.y > 0.0) {
        // They're steadier than their height says.
        const Vec3 over = state.pose.up.cross({0.0, 1.0, 0.0});
        const double tilt = over.length();
        const Vec3 level{state.angular_velocity.x, 0.0, state.angular_velocity.z};
        out.torque = (over.normalized() * (std::max(tilt - kLeans, 0.0) * kRights) - level * kSteadies) * mine.setup.mass;
    }
    return out;
}

void Crashes::tread_on(int who, int by, const Vec3& force, const Vec3& point, double dt) {
    CrashBody& it = bodies[static_cast<std::size_t>(who)];
    const double much = force.length();
    if (!it.folds || !(much > 0.0)) {
        return;
    }
    const Vec3 where = it.state.pose.to_local(point);
    const std::size_t part = where.z < it.top.hood_to ? 0 : where.z > it.top.deck_from ? 2 : 1;
    if (-it.state.pose.up.dot(force) > much * 0.5 && where.y > 0.0) {
        const double to = kFlattest[part] * std::clamp((much - kLightTread) / (kFlatAt - kLightTread), 0.0, 1.0);
        it.flat[part] = std::max(it.flat[part], std::min(to, it.flat[part] + kFlattens * dt));
    }
    const int key = kUnderWheels + by;
    auto press = std::find_if(it.presses.begin(), it.presses.end(), [key](const Press& p) { return p.other == key; });
    if (press == it.presses.end()) {
        press = it.presses.insert(it.presses.end(), Press{key, {}, {}, 0.0, 0.0, 0.0});
    }
    const double weight = much * dt;
    press->point += where * weight;
    press->push += it.state.pose.to_local_direction(force) * dt;
    press->weight += weight;
    press->impulse += std::max(much - kLightTread, 0.0) * dt;
}

// The sides of `by`'s wheels are as solid as a wall to whoever drives into
// them. What meets the tread gets climbed.
void Crashes::press_on_wheels(int a, int by, bool turned) {
    CrashBody& car = bodies[static_cast<std::size_t>(a)];
    const CrashBody& tall = bodies[static_cast<std::size_t>(by)];
    if (!car.folds || !tall.big_wheels || std::find(tall.on.begin(), tall.on.end(), a) != tall.on.end()) {
        return;
    }
    const double radius = tall.setup.params.wheel_radius;
    std::vector<SolidBox> boxes;
    for (const Vec3& wheel : tall.wheels) {
        boxes.push_back({{wheel + Vec3{0.0, radius * 0.1, 0.0}, {kWheelWidth * tall.setup.fit.tread, radius * 1.2, radius * 1.7}}});
    }
    const std::size_t before = pushes_.size();
    press_on_boxes(car, tall.state.pose, &tall.state, boxes);
    std::size_t kept = before;
    for (std::size_t i = before; i < pushes_.size(); ++i) {
        Push push = pushes_[i];
        if (std::abs(push.normal.dot(tall.state.pose.right)) >= kLateral) {
            push.normal = turned ? -push.normal : push.normal;
            pushes_[kept++] = push;
        }
    }
    pushes_.resize(kept);
}

}  // namespace dh::port
