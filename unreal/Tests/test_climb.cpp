// SPDX-License-Identifier: GPL-3.0-or-later
// Big wheels: up onto other cars from every side, flattening them, and never
// through them.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "dh/port/climb.hpp"
#include "dh/port/mods.hpp"
#include "dh/port/rig.hpp"
#include "dh/port/wreck.hpp"
#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

constexpr double kStep = 1.0 / 120.0;
int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 25) {
        std::printf("FAIL %s\n", what.c_str());
    }
}

const char* const kMonster = R"({"name": "Monster", "base": "suv", "size": {"wheel_radius": 0.75, "wheel_width": 0.6, "track": 2.5, "lift": 0.35},
    "drive": {"mass": 3600, "power": 3.5, "brakes": 2.5, "body": 1.4, "firm": 0.8, "lean": 3.0, "slip": 0.5}})";
const char* const kHuge = R"({"name": "Huge", "base": "van", "size": {"wheel_radius": 1.0, "wheel_width": 0.8, "lift": 0.6}, "drive": {"mass": 5000, "power": 5, "lean": 4}})";
const char* const kTall = R"({"name": "Tall", "base": "sedan", "size": {"wheel_radius": 0.55}})";

CarSetup car_from(const char* recipe) {
    Troubles troubles;
    const ModCar* const car = mod_car(admit_car("test/" + std::string(recipe).substr(10, 4), recipe, troubles));
    check(car != nullptr, "the recipe is no good");
    return car != nullptr ? car->setup : CarSetup{};
}

struct Scene {
    OvalTrack track;
    std::vector<TestCar> cars;
    std::vector<Wreck> wrecks;
    CrashTest crashes;
    bool all_alike = false;  // everybody does what the driver of car 0 does

    explicit Scene(const OvalTrack& on) : track(on), crashes(track) {}
    void add(const CarSetup& setup, const Vec3& at, double yaw, double speed) {
        cars.emplace_back(setup, 1);
        TestCar& car = cars.back();
        car.on_track(track);
        Pose place;
        place.back = Vec3{0.0, 0.0, 1.0}.rotated({0.0, 1.0, 0.0}, yaw);
        place.right = place.up.cross(place.back);
        place.origin = at + Vec3{0.0, ride_height(setup), 0.0};
        car.place(place);
        car.body.linear_velocity = place.back * -speed;
        crashes.add(setup);
        wrecks.emplace_back(setup, static_cast<BodyStyle>(setup.built_on), 3u);
    }
    void step(const vehicle::DriverInput& input, std::size_t who = 0) {
        for (TestCar& car : cars) {
            car.find_ground();
        }
        crashes.climb(cars);
        for (std::size_t i = 0; i < cars.size(); ++i) {
            crashes.tread(cars, i, cars[i].wheels(kStep), kStep);
        }
        crashes.press(cars, kStep);
        if (cars.size() > 1) {
            cores(cars[0], cars[1]);
            cores(cars[1], cars[0]);
        }
        for (std::size_t i = 0; i < cars.size(); ++i) {
            TestCar& car = cars[i];
            for (const Press& each : crashes.all.bodies[i].presses) {
                const double share = 1.0 / std::max(each.weight, 1e-9);
                wrecks[i].crash(static_cast<std::uint64_t>(each.other + 1), each.point * share, each.push * share, each.impulse, each.expected);
            }
            crashes.all.bodies[i].presses.clear();
            wrecks[i].step(kStep, car.body.pose, car.body.linear_velocity, 0.0, -0.72);
            // The engine keeps the full boxes off the ground.
            for (const ColliderBox& box : {car.setup.lower, car.setup.cabin}) {
                for (int k = 0; k < 8; ++k) {
                    const Vec3 at = car.body.pose.to_world(box.center + Vec3{(k & 1 ? 0.5 : -0.5) * box.size.x, (k & 2 ? 0.5 : -0.5) * box.size.y, (k & 4 ? 0.5 : -0.5) * box.size.z});
                    if (at.y < 0.0) {
                        const Vec3 speed = car.body.velocity_at(at);
                        const double much = std::clamp(-at.y * 4e5 - speed.y * 1.5e4, 0.0, 1e5);
                        car.push(Vec3{0.0, much, 0.0} - Vec3{speed.x, 0.0, speed.z}.normalized() * (0.5 * much), at);
                    }
                }
            }
            car.speed_up(kStep);
            car.move(kStep);
            car.control(i == who || all_alike ? input : vehicle::DriverInput{}, kStep);
        }
    }
    // The engine keeps the rigid cores apart. Here car 0's corners and edges
    // spring out of the boxes of car 1, and the other way round.
    void cores(TestCar& mine, TestCar& its) {
        const ColliderBox own[] = {core_of(mine.setup), core_cabin_of(mine.setup)}, other[] = {core_of(its.setup), core_cabin_of(its.setup)};
        for (const ColliderBox& from : own) {
            for (int i = 0; i < 45; ++i) {
                const Vec3 at = mine.body.pose.to_world(from.center + Vec3{(i % 3 - 1) * 0.5 * from.size.x, (i / 3 % 3 - 1) * 0.5 * from.size.y, (i / 9 - 2) * 0.25 * from.size.z});
                for (const ColliderBox& into : other) {
                    const Vec3 in = its.body.pose.to_local(at) - into.center;
                    const double x = into.size.x * 0.5 - std::abs(in.x), y = into.size.y * 0.5 - std::abs(in.y), z = into.size.z * 0.5 - std::abs(in.z);
                    if (std::min({x, y, z}) <= 0.0) {
                        continue;
                    }
                    const Vec3 out = y <= x && y <= z ? Vec3{0.0, std::copysign(1.0, in.y), 0.0} : x < z ? Vec3{std::copysign(1.0, in.x), 0.0, 0.0} : Vec3{0.0, 0.0, std::copysign(1.0, in.z)};
                    const Vec3 way = its.body.pose.turn(out);
                    const double parting = (mine.body.velocity_at(at) - its.body.velocity_at(at)).dot(way);
                    const double much = std::clamp(std::min({x, y, z}) * 3e5 - parting * 1e4, 0.0, 6e4);
                    mine.push(way * much, at);
                    its.push(way * -much, at);
                }
            }
        }
    }
    // How far any wheel of car 0 is inside car 1, m.
    double inside() const {
        double worst = 0.0;
        const TestCar& car = cars[0];
        for (int i = 0; i < vehicle::kWheelCount; ++i) {
            const Vec3 middle = car.body.pose.to_world(car.chassis.wheel_center(i));
            for (int k = -9; k <= 9; ++k) {
                const double round = k * kPi / 20.0;
                const Vec3 at = cars[1].body.pose.to_local(middle + (-car.body.pose.back * std::sin(round) - car.body.pose.up * std::cos(round)) * car.setup.params.wheel_radius);
                double height = 0.0;
                if (height_of(crashes.all.bodies[1], at.x, at.z, height) && at.y > -0.7) {
                    worst = std::max(worst, height - at.y);
                }
            }
        }
        return worst;
    }
};

struct Went {
    double inside = 0.0, deep_for = 0.0, high = 0.0, beyond = 0.0, up = 1.0, moved = 0.0, hurt = 0.0, fastest_up = 0.0;
};

Went drive_over(const OvalTrack& track, const CarSetup& big, const CarSetup& small, double yaw, double aside, double speed, bool talk, const std::string& name) {
    Scene scene(track);
    scene.add(big, {aside, 0.0, 9.0}, 0.0, speed);
    scene.add(small, {0.0, 0.0, 0.0}, yaw, 0.0);
    vehicle::DriverInput go;
    go.throttle = speed > 12.0 ? 0.3 : 0.6;
    Went went;
    const double level = scene.cars[0].body.pose.origin.y;
    for (int i = 0; i < 120 * 5; ++i) {
        scene.step(go);
        const TestCar& car = scene.cars[0];
        const double in = scene.inside();
        went.inside = std::max(went.inside, in);
        went.deep_for += in > 0.3 ? kStep : 0.0;
        went.high = std::max(went.high, car.body.pose.origin.y - level);
        went.up = std::min(went.up, car.body.pose.up.y);
        went.fastest_up = std::max(went.fastest_up, car.body.linear_velocity.y);
        went.beyond = std::max(went.beyond, -car.body.pose.origin.z);
    }
    went.moved = scene.cars[1].body.pose.origin.length();
    for (int zone = 0; zone < 4; ++zone) {
        went.hurt += 100.0 - scene.wrecks[1].health(static_cast<dh::damage::Zone>(zone));
    }
    if (talk) {
        std::printf("%-34s inside %.2f m, over 0.3 for %.2f s, up %.2f m at %.1f m/s, upright %.2f, got %.1f m past, pushed it %.1f m, hurt %.0f, engine %.0f\n", name.c_str(), went.inside, went.deep_for, went.high,
                    went.fastest_up, went.up, went.beyond, went.moved, went.hurt, scene.wrecks[1].health(dh::damage::kEngine));
    }
    return went;
}

void test_over(bool talk) {
    int runs = 0, rolled = 0;
    const OvalTrack track = OvalTrack::derby_arena();
    const struct {
        const char* name;
        CarSetup setup;
    } bigs[] = {{"monster", car_from(kMonster)}, {"huge", car_from(kHuge)}};
    for (const auto& big : bigs) {
        for (const BodyStyle style : {BodyStyle::Sedan, BodyStyle::Van}) {
            for (const double degrees : {0.0, 90.0, 180.0, 35.0}) {
                for (const double speed : {3.0, 8.0, 16.0}) {
                    for (const double aside : {0.0, 1.0}) {
                        const CarSetup small = car_setup(style);
                        const std::string name = std::string(big.name) + " " + small.name + " " + std::to_string(int(degrees)) + " deg " + std::to_string(int(speed)) + " m/s " + std::to_string(int(aside));
                        const Went went = drive_over(track, big.setup, small, degrees * kPi / 180.0, aside, speed, talk, name);
                        ++runs;
                        rolled += went.up < 0.0 ? 1 : 0;
                        check(std::isfinite(went.beyond + went.moved + went.high + went.hurt), name + ": lost track of it");
                        double high = went.high, fastest = went.fastest_up, highest = went.high;
                        if (style == BodyStyle::Van) {
                            // Its side is too tall, so a wheel leans in it for a while. How long takes a hair's
                            // breadth, and one go says little: this one and eight close by.
                            double longest = went.deep_for, all = went.deep_for;
                            for (int k = 0; k < 8; ++k) {
                                const Went near = drive_over(track, big.setup, small, degrees * kPi / 180.0, aside + 0.04 * (k % 3 - 1), speed * (0.97 + 0.01 * k), false, name);
                                all += near.deep_for;
                                longest = std::max(longest, near.deep_for);
                                high += near.high;
                                fastest += near.fastest_up;
                                highest = std::max(highest, near.high);
                            }
                            if (talk) {
                                std::printf("    nine like that: over 0.3 for %.2f s on average, %.2f at most\n", all / 9.0, longest);
                            }
                            high /= 9.0;
                            fastest /= 9.0;
                            check(all / 9.0 < 1.1 && longest < 2.0, name + ": a wheel stays inside the other car");
                        } else {
                            check(went.deep_for < 0.6, name + ": a wheel stays inside the other car");
                        }
                        // How high is as much a matter of a hair's breadth, and comes out otherwise with
                        // another compiler: over a van two metres tall one go in 50 gets past 4 m.
                        check(high < 3.5 && fastest < 7.0 && highest < 4.5, name + ": thrown into the air, " + std::to_string(high) + " m, " + std::to_string(highest) + " at most");
                        if (style == BodyStyle::Sedan && speed < 12.0) {
                            check(went.inside < 0.95, name + ": a wheel goes through the other car");
                            check(went.high > (degrees == 90.0 || aside > 0.0 || speed < 5.0 ? 0.2 : 0.8), name + ": doesn't climb");
                            check(went.hurt > 10.0, name + ": doesn't hurt it");
                            check(degrees == 90.0 || degrees == 35.0 || aside > 0.0 || (went.beyond > 5.0 && went.up > 0.7), name + ": doesn't get over it");
                        }
                    }
                }
            }
        }
    }
    check(rolled * 10 <= runs, std::to_string(rolled) + " times out of " + std::to_string(runs) + " it ends up on its roof");
}

// The outline to climb: all of it inside the car's boxes, and the hood below
// the roof, whatever the size.
void test_shape() {
    std::vector<CarSetup> all{car_from(kMonster), car_from(kHuge), car_from(kTall), truck_setup(vehicle::Paving::Clay)};
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        all.push_back(car_setup(static_cast<BodyStyle>(style)));
        check(!climbs(all.back()), std::string(all.back().name) + " has big wheels");
    }
    check(climbs(all[0]) && climbs(all[1]) && climbs(all[2]) && !climbs(all[3]), "the wrong ones climb");
    for (const CarSetup& setup : all) {
        const CrashBody body = CrashBody::car(setup);
        const CarTop& top = body.top;
        check(top.hood_from < top.hood_to && top.hood_to <= top.roof_from && top.roof_from < top.roof_to && top.roof_to <= top.deck_from && top.deck_from <= top.deck_to, std::string(setup.name) + ": out of order");
        check(top.roof > top.hood && top.roof > top.deck, std::string(setup.name) + ": the roof isn't the top");
        const double wide = setup.lower.size.x * 0.5, half = setup.lower.size.z * 0.5;
        for (double z = -half - 0.2; z <= half + 0.2; z += 0.05) {
            for (double x = 0.0; x <= wide + 0.2; x += 0.1) {
                double height = 9.0, other = 9.0;
                const bool on = height_of(body, x, z, height);
                check(on == (x < wide && std::abs(z) < half) && on == height_of(body, -x, z, other) && height == other, std::string(setup.name) + ": the wrong size");
                check(!on || (height > -0.5 && height <= top.roof + 1e-9), std::string(setup.name) + ": too high or too low");
            }
        }
        double roof = 0.0;
        check(height_of(body, 0.0, (top.roof_from + top.roof_to) * 0.5, roof) && std::abs(roof - top.roof) < 1e-9, std::string(setup.name) + ": the roof isn't at the roof");
    }
}

// Set down on top of a car it stays there quietly, and flattens it. It stands on
// slopes, so it may creep, and step down off the trunk with one pair at some point.
void test_on_top() {
    for (const char* recipe : {kMonster, kHuge}) {
        Scene scene(OvalTrack::derby_arena());
        const CarSetup small = car_setup(BodyStyle::Sedan);
        scene.add(car_from(recipe), {0.0, 1.5, 1.2}, 0.0, 0.0);
        scene.add(small, {}, 0.0, 0.0);
        scene.all_alike = true;
        vehicle::DriverInput still;
        still.handbrake = true;
        double fastest = 0.0, usual = 0.0;
        for (int i = 0; i < 120 * 8; ++i) {
            scene.step(still);
            if (i >= 120 * 2) {
                const double now = std::max(scene.cars[0].body.linear_velocity.length(), scene.cars[1].body.linear_velocity.length());
                fastest = std::max(fastest, now);
                usual += now / (120 * 6);
            }
        }
        const std::array<int, vehicle::kWheelCount>& on = scene.crashes.all.bodies[0].on;
        const std::array<double, 3>& flat = scene.crashes.all.bodies[1].flat;
        check(usual < 0.4 && fastest < 1.5, "it can't stand still on a car, " + std::to_string(usual) + " and up to " + std::to_string(fastest) + " m/s");
        check(std::count(on.begin(), on.end(), 1) >= 2, "it slides off a car it stands on");
        check(flat[0] + flat[1] + flat[2] > 0.05 && flat[1] <= 0.3, "what it stands on doesn't get any flatter");
    }
}

// Wheels of the usual size go on as if none of this were there.
void test_small_wheels() {
    Scene with(OvalTrack::derby_arena());
    with.add(car_setup(BodyStyle::Van), {0.4, 0.0, 9.0}, 0.0, 14.0);
    with.add(car_setup(BodyStyle::Hatch), {}, 0.6, 0.0);
    vehicle::DriverInput go;
    go.throttle = 0.5;
    for (int i = 0; i < 360; ++i) {
        with.step(go);
        for (const CrashBody& body : with.crashes.all.bodies) {
            check(std::count(body.on.begin(), body.on.end(), kNobody) == vehicle::kWheelCount && body.flat[0] + body.flat[1] + body.flat[2] == 0.0, "a car on ordinary wheels climbs");
        }
    }
}

}  // namespace

int main(int count, char**) {
    test_shape();
    test_small_wheels();
    test_on_top();
    test_over(count > 1);
    std::printf(failures == 0 ? "ok\n" : "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
