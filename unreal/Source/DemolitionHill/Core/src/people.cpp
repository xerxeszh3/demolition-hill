// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/people.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "dh/port/mods.hpp"

namespace dh::port {
namespace {

constexpr Person kCast[] = {
#include "people.inc"
};
static_assert(sizeof(kCast) / sizeof(kCast[0]) == kPeople);

constexpr int kTrucker = 0;  // Earl
constexpr int kStandIn = 7;  // Bubba

// Where fit_car.py put each car's seat.
constexpr Seat kSeats[] = {
    {{-0.396, -0.224, 0.073}, 0.97},   // Sedan
    {{-0.396, -0.162, -0.027}, 0.97},  // Coupe
    {{-0.385, -0.172, 0.138}, 0.97},   // Wagon
    {{-0.459, -0.161, 0.110}, 0.97},   // Hatch
    {{-0.418, 0.168, -0.702}, 1.00},   // Van
    {{-0.377, -0.240, 0.447}, 0.97},   // Muscle
};
static_assert(sizeof(kSeats) / sizeof(kSeats[0]) == static_cast<std::size_t>(BodyStyle::Count));
constexpr Seat kTruckSeat{{-0.400, 0.111, -0.191}, 1.00};

constexpr double kLook = 0.38;       // rad, at full lock
constexpr double kLookQuick = 6.0;   // rad/s
constexpr double kNeckQuick = 13.0;  // rad/s, as it swings
constexpr double kPerPull = 0.024;   // rad for each m/s²
constexpr double kMostPull = 60.0;   // m/s²; nobody's neck gives more
constexpr double kMostNod = 0.55, kMostTilt = 0.45, kMostYaw = 0.6;  // rad
constexpr double kDamping = 0.45;

constexpr double kArmLean = 0.21;                   // rad
constexpr double kArmTakes = 0.28, kArmBack = 0.4;  // s
constexpr double kArmHolds = 1.1;                   // s at least, however short the honk

}  // namespace

const Person& person(int index) { return kCast[std::clamp(index, 0, kPeople - 1)]; }

Seat seat_of(BodyStyle style) {
    Seat seat = kSeats[static_cast<std::size_t>(built_on(style))];
    if (const ModCar* mod = mod_car(static_cast<int>(style))) {
        // Under a low roof they sit lower, and in a small car nobody's big.
        const BodyFit& fit = mod->setup.fit;
        const double size = seat.size * std::clamp(std::min(fit.high, (fit.to[3] - fit.to[2]) / (fit.from[3] - fit.from[2])), 0.86, 1.0);
        seat.hips = fit.at(seat.hips);
        seat.hips.y -= std::clamp((1.0 - fit.high) * 0.5, 0.0, 0.12);
        seat.size = size;
    }
    return seat;
}
Seat truck_seat() { return kTruckSeat; }
Vec3 arm_goes_out(const Seat& seat) { return seat.hips + Vec3{-0.42, 0.72, -0.20} * seat.size; }

void Salute::step(double delta, bool on) {
    holds_ = on ? kArmHolds : std::max(holds_ - delta, 0.0);
    out_ = std::clamp(out_ + (holds_ > 0.0 ? delta / kArmTakes : -delta / kArmBack), 0.0, 1.0);
}

double Salute::lean() const { return kArmLean * out_ * out_ * (3.0 - 2.0 * out_); }

int Salute::arm() const { return static_cast<int>(std::lround(out_ * (kArms - 1))); }

int truck_driver(const std::vector<int>& players) {
    return std::find(players.begin(), players.end(), kTrucker) == players.end() ? kTrucker : kStandIn;
}

std::vector<int> crowd(int bots, const std::vector<int>& taken, int truck, std::uint32_t seed) {
    const auto roll = [&seed](int below) {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int>((seed >> 8) % static_cast<std::uint32_t>(below));
    };
    std::vector<int> found;
    for (bool first = true; static_cast<int>(found.size()) < bots; first = false) {
        std::vector<int> left;
        for (int i = 0; i < kPeople; ++i) {
            if (i != truck && !(first && std::find(taken.begin(), taken.end(), i) != taken.end())) {
                left.push_back(i);
            }
        }
        for (int i = static_cast<int>(left.size()) - 1; i > 0; --i) {
            std::swap(left[static_cast<std::size_t>(i)], left[static_cast<std::size_t>(roll(i + 1))]);
        }
        found.insert(found.end(), left.begin(), left.end());
    }
    found.resize(static_cast<std::size_t>(std::max(bots, 0)));
    return found;
}

void HeadSway::Spring::step(double delta, double to, double quick, double most) {
    going += ((to - at) * quick - 2.0 * kDamping * going) * quick * delta;
    at += going * delta;
    if (std::abs(at) > most) {
        at = std::copysign(most, at);
        going = 0.0;
    }
}

void HeadSway::step(double delta, const Vec3& pull, double steer) {
    const double length = pull.length();
    const Vec3 felt = length > kMostPull ? pull * (kMostPull / length) : pull;
    // In small steps, or a slow frame would have it swing up.
    const int steps = std::clamp(static_cast<int>(std::ceil(delta * 120.0)), 1, 30);
    const double each = std::min(delta, 0.25) / steps;
    for (int i = 0; i < steps; ++i) {
        yaw_.step(each, -std::clamp(steer, -1.0, 1.0) * kLook, kLookQuick, kMostYaw);
        nod_.step(each, -felt.z * kPerPull, kNeckQuick, kMostNod);
        tilt_.step(each, felt.x * kPerPull, kNeckQuick, kMostTilt);
    }
}

Pose HeadSway::pose() const {
    Pose pose;
    const auto turn = [&pose](const Vec3& about, double angle) {
        pose.right = pose.right.rotated(about, angle);
        pose.up = pose.up.rotated(about, angle);
        pose.back = pose.back.rotated(about, angle);
    };
    turn({0.0, 1.0, 0.0}, yaw_.at);
    turn({1.0, 0.0, 0.0}, nod_.at);
    turn({0.0, 0.0, 1.0}, tilt_.at);
    return pose;
}

}  // namespace dh::port
