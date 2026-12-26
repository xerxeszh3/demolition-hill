// SPDX-License-Identifier: GPL-3.0-or-later
// How the cars answer somebody who drives them hard: with the wheel all the
// way over, and sliding round on the handbrake.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

constexpr double kStep = 1.0 / 120.0;
constexpr int kDirt = 1, kAsphalt = 7, kSnow = 8;
int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

const char* name_of(int surface) { return surface == kAsphalt ? "asphalt" : surface == kDirt ? "clay" : "snow"; }

TestCar rolling(BodyStyle style, int surface, double speed) {
    TestCar car(style, surface);
    for (int i = 0; i < 120; ++i) {
        car.tick({}, kStep);
    }
    car.body.linear_velocity = car.body.pose.back * -speed;
    vehicle::DriverInput easy;
    easy.throttle = 0.3;
    for (int i = 0; i < 60; ++i) {
        car.tick(easy, kStep);
    }
    return car;
}

double heading(const TestCar& car) { return std::atan2(car.body.linear_velocity.x, -car.body.linear_velocity.z) * 180.0 / kPi; }
// Degrees between where it points and where it goes, + with the tail out in a right turn.
double angle(const TestCar& car) {
    const Vec3 way = car.body.pose.to_local_direction(car.body.linear_velocity);
    return -std::atan2(way.x, -way.z) * 180.0 / kPi;
}

// The wheel hard over at speed: the car turns with nearly all the grip there
// is, both ends of it, and doesn't spin.
void test_cornering() {
    for (const int surface : {kAsphalt, kDirt, kSnow}) {
        for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
            for (const double speed : {15.0, 22.0, 30.0}) {
                for (const bool flat : {false, true}) {
                    TestCar car = rolling(static_cast<BodyStyle>(style), surface, speed);
                    double turned = 0.0, pace = 0.0, widest = 0.0, before = 0.0;
                    for (int i = 0; i < 360; ++i) {
                        const double now = car.body.linear_velocity.length();
                        vehicle::DriverInput keys;
                        keys.steer = 1.0;
                        keys.throttle = flat ? 1.0 : std::clamp((speed - now) * 0.6 + 0.15, 0.0, 1.0);
                        car.tick(keys, kStep);
                        if (i >= 120) {
                            turned += std::remainder(heading(car) - before, 360.0) * kPi / 180.0;
                            pace += now / 240.0;
                        }
                        before = heading(car);
                        widest = std::max(widest, std::abs(angle(car)));
                    }
                    const double used = turned / 2.0 * pace / kGravity / (car.ground.grip.mu * car.setup.params.grip_scale);
                    if (speed == 22.0) {
                        std::printf("%-7s %-7s at 22 m/s, %s: turns with %.0f%% of its grip, %.0f deg sideways at most\n", car.setup.name, name_of(surface), flat ? "flat out" : "steady  ", used * 100.0, widest);
                    }
                    const std::string who = std::string(car.setup.name) + " on " + name_of(surface) + " at " + std::to_string(static_cast<int>(speed)) + " m/s";
                    check(used > 0.8, who + ": runs wide with grip to spare");
                    check(widest < (surface == kSnow ? 32.0 : 20.0), who + ": spins with nothing but the wheel turned");
                }
            }
        }
    }
}

struct Drift {
    double lasted = 0.0;  // s of the 3 after the first second, sliding at 12 to 45 degrees
    double widest = 0.0;  // degrees
    double before = 0.0, after = 0.0;  // m/s
    double turned = 0.0;  // degrees
    double wheelspin = 0.0;
    double end = 0.0;     // degrees of slide
};

// Into a right turn, a pull on the handbrake, then a foot down and the wheel
// at `steer` until `lift`.
Drift drift(BodyStyle style, int surface, double speed, double pull, double steer, double lift = 4.0) {
    TestCar car = rolling(style, surface, speed);
    Drift out;
    double last = heading(car);
    for (int i = 0; i < 480; ++i) {
        const double t = i * kStep;
        vehicle::DriverInput keys;
        keys.handbrake = t > 0.15 && t < 0.15 + pull;
        const bool in = t < 0.15 + pull;
        keys.steer = in ? 1.0 : t < lift ? steer : 0.0;
        keys.throttle = in ? (t < 0.15 ? 0.4 : 0.0) : t < lift ? 1.0 : 0.0;
        car.tick(keys, kStep);
        const double now = angle(car);
        out.widest = std::max(out.widest, std::abs(now));
        out.turned += std::remainder(heading(car) - last, 360.0);
        last = heading(car);
        if (t > 1.0) {
            out.before = out.before == 0.0 ? car.body.linear_velocity.length() : out.before;
            out.lasted += now > 12.0 && now < 45.0 ? kStep : 0.0;
            out.wheelspin = std::max({out.wheelspin, car.chassis.sim().wheels()[2].slip_ratio, car.chassis.sim().wheels()[3].slip_ratio});
        }
        out.end = now;
    }
    out.after = car.body.linear_velocity.length();
    return out;
}

void test_drifts() {
    for (const int surface : {kAsphalt, kDirt, kSnow}) {
        for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
            const BodyStyle body = static_cast<BodyStyle>(style);
            const std::string who = std::string(car_setup(body).name) + " on " + name_of(surface);
            for (const double speed : {16.0, 24.0}) {
                for (const double pull : {0.3, 0.7, 1.2}) {
                    // Turned in, hands off, countersteering a little.
                    double lasted[3], turned[3];
                    int n = 0;
                    for (const double steer : {1.0, 0.0, -0.6}) {
                        const Drift it = drift(body, surface, speed, pull, steer);
                        lasted[n] = it.lasted;
                        turned[n++] = it.turned;
                        check(it.widest < 50.0, who + ": the handbrake spins it round");
                        if (pull > 0.5) {
                            check(it.lasted > 2.0, who + ": a foot down doesn't keep it sliding");
                            check(it.wheelspin > 0.3, who + ": sliding without its tyres spinning");
                        }
                        check(it.after > it.before * 0.85, who + ": sliding takes its speed away");
                    }
                    if (speed == 16.0 && pull == 0.7) {
                        std::printf("%-7s %-7s drifts for %.1f, %.1f and %.1f of 3 s turned in, hands off and countersteering, round %.0f, %.0f and %.0f deg\n",
                                    car_setup(body).name, name_of(surface), lasted[0], lasted[1], lasted[2], turned[0], turned[1], turned[2]);
                    }
                    if (pull > 0.5) {
                        check(turned[2] > (surface == kSnow ? 22.0 : 40.0), who + ": countersteering doesn't carry it round");
                    }
                }
            }
            // The wheel says how far the tail hangs out; lifting ends it.
            check(drift(body, surface, 16.0, 0.7, 1.0).end > drift(body, surface, 16.0, 0.7, -0.6).end + 4.0, who + ": the wheel doesn't change the angle");
            // On snow the tyres are at their best 20 degrees sideways, so there it takes longer.
            check(std::abs(drift(body, surface, 16.0, 0.7, 0.0, 2.5).end) < (surface == kSnow ? 20.0 : 13.0), who + ": doesn't straighten up off the throttle");
        }
    }
}

// Slow, with the wheel over: the handbrake still turns a car on the spot.
void test_slow() {
    TestCar car = rolling(BodyStyle::Muscle, kDirt, 5.0);
    vehicle::DriverInput keys;
    keys.steer = 1.0;
    keys.handbrake = true;
    const double from = car.yaw();
    double most = 0.0;
    for (int i = 0; i < 240; ++i) {
        car.tick(keys, kStep);
        most = std::max(most, std::abs(std::remainder(car.yaw() - from, 360.0)));
    }
    std::printf("the handbrake at 5 m/s: %.0f deg round\n", most);
    check(most > 20.0, "the handbrake does nothing at walking pace");
}

}  // namespace

int main() {
    test_cornering();
    test_drifts();
    test_slow();
    std::printf(failures == 0 ? "all handling checks passed\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
