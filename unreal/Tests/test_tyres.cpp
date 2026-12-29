// SPDX-License-Identifier: GPL-3.0-or-later
// The sets of tyres: that all-terrains change nothing, that each of the others
// is the one to have somewhere, and that menus and bots know how good they are.
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "dh/port/line_driver.hpp"
#include "dh/port/rig.hpp"
#include "dh/port/road.hpp"
#include "dh/port/tyres.hpp"
#include "test_body.hpp"

using namespace dh;
using namespace dh::port;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 25) {
        std::printf("FAIL %s\n", what.c_str());
    }
}

struct Condition {
    const char* name;
    vehicle::Paving paving;
    bool raining;
    Tyres best;
};
const Condition kConditions[] = {{"dry clay", vehicle::Paving::Clay, false, Tyres::Dirt},
                                 {"wet clay", vehicle::Paving::Clay, true, Tyres::Mud},
                                 {"dry asphalt", vehicle::Paving::Asphalt, false, Tyres::Slicks},
                                 {"wet asphalt", vehicle::Paving::Asphalt, true, Tyres::Rain},
                                 {"snow", vehicle::Paving::Snow, false, Tyres::Snow}};

enum class Shape { Oval, Eight, Road, Arena };
OvalTrack shaped(Shape shape, const Condition& in) {
    OvalTrack track = shape == Shape::Eight ? OvalTrack::figure_eight(in.paving) : shape == Shape::Road ? OvalTrack::road_course(in.paving) : shape == Shape::Arena ? OvalTrack::derby_arena(in.paving) : OvalTrack();
    track.paving = in.paving;
    track.raining = in.raining;
    return track;
}

bool same(const vehicle::SurfaceGrip& a, const vehicle::SurfaceGrip& b) {
    return std::abs(a.mu - b.mu) < 1e-9 && std::abs(a.sliding - b.sliding) < 1e-9 && std::abs(a.slip_scale - b.slip_scale) < 1e-9 && std::abs(a.plow - b.plow) < 1e-9 &&
           std::abs(a.rolling_resistance - b.rolling_resistance) < 1e-9;
}

// The ground is put together from the same parts as native/core has it.
void test_all_terrains() {
    for (const Condition& in : kConditions) {
        for (const Shape shape : {Shape::Oval, Shape::Arena}) {
            const OvalTrack track = shaped(shape, in);
            const TrackGround ground = track.ground();
            for (double along = 0.1; along < track.lap_length(); along += 1.3) {
                for (double lateral = -14.0; lateral <= 14.0; lateral += 0.7) {
                    const Vec3 at = track.point_at(along, lateral);
                    const vehicle::GroundSample plain = ground.vehicle::OvalGround::sample(at.x, at.z);
                    if (plain.surface != static_cast<int>(vehicle::Surface::Asphalt)) {
                        TrackCoords here;
                        ground.track_coords(at.x, at.z, here.along, here.lateral);
                        check(same(ground.made_up(here.along, here.lateral, Tyres::AllTerrain), plain.grip), std::string("other ground than native/core's: ") + in.name);
                    }
                    for (int set = 0; set < kTyreSets; ++set) {
                        const vehicle::GroundSample under = ground.sample(at.x, at.z, static_cast<Tyres>(set), 15.0);
                        check(under.surface == plain.surface && under.grip.mu > 0.03 && under.grip.mu < 1.1 && under.grip.sliding <= 1.0 && under.grip.slip_scale > 0.5 && under.grip.slip_scale < 4.0,
                              std::string("odd grip: ") + tyre_set(static_cast<Tyres>(set)).name + " on " + in.name);
                    }
                }
            }
        }
    }
    for (const vehicle::Surface deck : {vehicle::Surface::Steel, vehicle::Surface::Wood}) {
        const vehicle::SurfaceGrip bare = vehicle::surface_grip(static_cast<int>(deck));
        for (int set = 0; set < kTyreSets; ++set) {
            check(same(on_tyres(static_cast<Tyres>(set), static_cast<int>(deck), bare), bare), "the trailer isn't the same for everyone");
        }
    }
}

// What the menu says and the bots count on, against the ground cars drive on.
void test_gains() {
    for (const Condition& in : kConditions) {
        for (const Shape shape : {Shape::Oval, Shape::Eight, Shape::Road, Shape::Arena}) {
            const OvalTrack track = shaped(shape, in);
            const TrackGround ground = track.ground();
            double sums[kTyreSets] = {};
            for (int i = 0; i < 4000; ++i) {
                const double along = track.lap_length() * i / 4000.0;
                const Vec3 at = track.point_at(along, track.lane_at(along, -5.0 + i % 7));
                for (int set = 0; set < kTyreSets; ++set) {
                    sums[set] += ground.sample(at.x, at.z, static_cast<Tyres>(set), 17.0).grip.mu;
                }
            }
            for (int set = 1; set < kTyreSets; ++set) {
                const Tyres tyres = static_cast<Tyres>(set);
                const double real = sums[set] / sums[0], told = tyre_gain(tyres, in.paving, in.raining);
                char line[160];
                std::snprintf(line, sizeof line, "%s on %s (%d): %.3f of the all-terrains' grip, the menu says %.3f", tyre_set(tyres).name, in.name, static_cast<int>(shape), real, told);
                check(std::abs(real - told) < 0.05, line);
            }
        }
        check(best_tyres(in.paving, in.raining) == in.best, std::string("the wrong ones are best on ") + in.name);
        check(tyre_gain(Tyres::AllTerrain, in.paving, in.raining) == 1.0, "all-terrains aren't the measure");
    }
}

struct Lap {
    double time = 0.0, strayed = 0.0, sideways = 0.0;
};

Lap lap_of(const OvalTrack& track, BodyStyle style, Tyres tyres) {
    constexpr double kStep = 1.0 / 120.0;
    TestCar car(style, 1);
    car.chassis.tyres = tyres;
    car.on_track(track, std::make_shared<Ruts>(track));
    Pose start = track.pose_at(20.0, track.lane_at(20.0, -2.16));
    start.origin += start.up * 0.72;
    car.place(start);
    LineDriver driver;
    LapClock clock;
    Lap out;
    for (int i = 0; i < 120 * 200 && clock.laps() < 2; ++i) {
        car.tick(driver.update(track, car.chassis, car.body), kStep);
        const TrackCoords here = track.coords(car.body.pose.origin, clock.along());
        clock.update(here.along, track.lap_length(), kStep);
        out.strayed = std::max(out.strayed, std::abs(here.lateral));
        if (car.chassis.ground_speed() > 5.0) {
            const Vec3 v = car.body.pose.to_local_direction(car.body.linear_velocity);
            out.sideways = std::max(out.sideways, std::abs(std::atan2(v.x, -v.z)));
        }
    }
    out.time = clock.laps() == 2 ? clock.last_lap() : 999.0;
    return out;
}

// The right set is the quickest, and nobody ends up in the wall on the wrong one.
void test_laps() {
    constexpr int kStyles = static_cast<int>(BodyStyle::Count), kMany = static_cast<int>(std::size(kConditions));
    for (const Shape shape : {Shape::Oval, Shape::Road}) {
        std::vector<Lap> laps(static_cast<std::size_t>(kMany * kTyreSets * kStyles));
        std::vector<std::thread> crew;
        const auto at = [](int condition, int set, int style) { return static_cast<std::size_t>((condition * kTyreSets + set) * kStyles + style); };
        for (int c = 0; c < kMany; ++c) {
            crew.emplace_back([&, c] {
                const OvalTrack track = shaped(shape, kConditions[c]);
                for (int set = 0; set < kTyreSets; ++set) {
                    for (int style = 0; style < kStyles; ++style) {
                        laps[at(c, set, style)] = lap_of(track, static_cast<BodyStyle>(style), static_cast<Tyres>(set));
                    }
                }
            });
        }
        for (std::thread& each : crew) {
            each.join();
        }
        std::printf("%-12s", shape == Shape::Oval ? "oval" : "road course");
        for (int set = 0; set < kTyreSets; ++set) {
            std::printf(" %12s", tyre_set(static_cast<Tyres>(set)).name);
        }
        std::printf("\n");
        for (int c = 0; c < kMany; ++c) {
            double mean[kTyreSets] = {};
            std::printf("%-12s", kConditions[c].name);
            for (int set = 0; set < kTyreSets; ++set) {
                for (int style = 0; style < kStyles; ++style) {
                    const Lap& lap = laps[at(c, set, style)];
                    mean[set] += lap.time / kStyles;
                    char line[200];
                    std::snprintf(line, sizeof line, "%s on %s, %s, %s: %.1f s, %.1f m off the middle, %.0f deg sideways", car_setup(static_cast<BodyStyle>(style)).name,
                                  tyre_set(static_cast<Tyres>(set)).name, kConditions[c].name, shape == Shape::Oval ? "oval" : "road course", lap.time, lap.strayed, lap.sideways * 57.3);
                    check(lap.time < 200.0 && lap.strayed < 8.0 && lap.sideways < 0.6, line);
                }
                std::printf(" %12.1f", mean[set]);
            }
            std::printf("\n");
            for (int set = 0; set < kTyreSets; ++set) {
                check(static_cast<Tyres>(set) == kConditions[c].best || mean[set] > mean[static_cast<int>(kConditions[c].best)] + 0.15, std::string(tyre_set(static_cast<Tyres>(set)).name) + " are as quick as the right ones on " + kConditions[c].name);
            }
        }
    }
}

// Metres to a stop from 25 mph (40 km/h), flat out on the brake, on ground that's all one.
double stops_in(int surface, Tyres tyres) {
    constexpr double kStep = 1.0 / 120.0;
    TestCar car(BodyStyle::Sedan, surface);
    car.chassis.tyres = tyres;
    car.ground.grip = on_tyres(tyres, surface, car.ground.grip);
    for (int i = 0; i < 120; ++i) {
        car.tick({}, kStep);
    }
    car.body.linear_velocity = {0.0, 0.0, -40.0 / 3.6};
    const double from = car.body.pose.origin.z;
    vehicle::DriverInput brakes;
    brakes.brake = 1.0;
    for (int i = 0; i < 120 * 30 && (i < 3 || car.chassis.ground_speed() > 0.5); ++i) {
        car.tick(brakes, kStep);
    }
    return from - car.body.pose.origin.z;
}

void test_stops() {
    const struct {
        const char* name;
        vehicle::Surface surface;
        Tyres good, bad;
    } kStops[] = {{"packed clay", vehicle::Surface::PackedDirt, Tyres::Dirt, Tyres::Slicks},
                  {"mud", vehicle::Surface::Mud, Tyres::Mud, Tyres::Slicks},
                  {"asphalt", vehicle::Surface::Asphalt, Tyres::Slicks, Tyres::Snow},
                  {"snow", vehicle::Surface::Snow, Tyres::Snow, Tyres::Slicks},
                  {"ice", vehicle::Surface::Ice, Tyres::Snow, Tyres::Slicks}};
    for (const auto& it : kStops) {
        const int on = static_cast<int>(it.surface);
        const double usual = stops_in(on, Tyres::AllTerrain), good = stops_in(on, it.good), bad = stops_in(on, it.bad);
        std::printf("from 25 mph on %-12s all-terrains %.1f m, %s %.1f, %s %.1f\n", it.name, usual, tyre_set(it.good).name, good, tyre_set(it.bad).name, bad);
        check(good < usual * 0.95 && bad > usual * 1.04, std::string("stopping on ") + it.name);
    }
}

void test_water() {
    // In a puddle the faster you go the less the smooth ones hold; standing still it's all the same.
    check(floating(Tyres::Slicks, 1.0, 0.0) == 1.0 && floating(Tyres::Slicks, 0.0, 30.0) == 1.0, "floats without water, or at a standstill");
    double before = 1.0;
    for (double speed = 5.0; speed <= 25.0; speed += 5.0) {
        const double now = floating(Tyres::Slicks, 1.0, speed);
        check(now < before && now > 0.0 && floating(Tyres::Rain, 1.0, speed) > 1.0, "water");
        before = now;
    }
    check(before < 0.35, "slicks go through puddles as if they weren't there");
}

void test_crowd() {
    int right = 0;
    for (std::uint32_t seed = 1; seed <= 400; ++seed) {
        const std::vector<Tyres> all = crowd_tyres(10, 0.7, vehicle::Paving::Snow, false, seed);
        check(all.size() == 10 && all == crowd_tyres(10, 0.7, vehicle::Paving::Snow, false, seed), "the same crowd twice");
        for (const Tyres each : all) {
            right += each == Tyres::Snow ? 1 : 0;
            check(each == Tyres::Snow || each == Tyres::AllTerrain, "the wrong tyres on purpose");
        }
    }
    check(right > 2600 && right < 3000, std::to_string(right) + " of 4000 on the right ones");
}

}  // namespace

int main() {
    test_all_terrains();
    test_gains();
    test_water();
    test_crowd();
    test_stops();
    test_laps();
    std::printf(failures == 0 ? "all tyre checks passed\n" : "%d tyre checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
