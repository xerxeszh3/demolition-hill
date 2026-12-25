// SPDX-License-Identifier: GPL-3.0-or-later
// The demo derby without an engine: the arena's shape, the rules, and whole
// rounds of bots that run into each other, and into the wall, until one is left.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "dh/port/derby.hpp"
#include "dh/port/wreck.hpp"
#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

constexpr double kStep = 1.0 / 120.0;
int failures = 0;
bool talk = false;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

void test_arena() {
    const OvalTrack arena = OvalTrack::derby_arena();
    const double half = arena.track_width * 0.5;
    // Every spot on the floor is on it, and level.
    for (double x = -24.0; x <= 24.0; x += 1.5) {
        for (double z = -24.0; z <= 24.0; z += 1.5) {
            const TrackCoords at = arena.coords({x, 0.0, z});
            if (std::hypot(x, std::max(std::abs(z) - 13.0, 0.0)) > half * 2.0) {
                continue;
            }
            check(at.lateral >= -half - 1e-9 && at.lateral <= half, "a spot isn't on the arena's floor");
            check((arena.point_at(at.along, at.lateral) - Vec3{x, 0.0, z}).length() < 1e-6, "the arena's spots don't come back");
            const GroundPlane under = ground_under(arena, {x, 1.0, z});
            check(std::abs(under.point.y) < 1e-9 && under.normal.y > 0.999999, "the arena's floor isn't level");
        }
    }
    check(outlines(arena, -half).empty() && outlines(arena, half).size() == 1, "the arena has a wall inside, or none outside");
    check(std::abs(outlines(arena, half)[0].length() - (52.0 + 2.0 * kPi * 26.0)) < 0.5, "the arena's wall is as long as it should be");

    // Packed in the middle, loose along the wall, wet here and there; no seam down the middle.
    const TrackGround clay = arena.ground();
    double wet = 0.0, spots = 0.0;
    for (double z = -30.0; z <= 30.0; z += 0.5) {
        check(std::abs(clay.sample(-0.01, z).grip.mu - clay.sample(0.01, z).grip.mu) < 0.06, "the arena's ground has a seam down the middle");
        for (double x = -20.0; x <= 20.0; x += 0.5) {
            wet += clay.sample(x, z).surface == static_cast<int>(vehicle::Surface::Mud) ? 1.0 : 0.0;
            spots += 1.0;
        }
    }
    check(wet / spots > 0.04 && wet / spots < 0.3, "the arena is all mud, or bone dry");
    check(clay.sample(25.6, 0.0).surface == static_cast<int>(vehicle::Surface::LooseDirt), "no loose dirt along the arena's wall");
    check(OvalTrack::derby_arena(vehicle::Paving::Asphalt).ground().sample(3.0, 3.0).surface == static_cast<int>(vehicle::Surface::Asphalt), "no asphalt in the arena");

    for (const int count : {1, 2, 8, 16}) {
        std::vector<SeenCar> all;
        for (int i = 0; i < count; ++i) {
            const Pose at = derby_slot(arena, i, count);
            check(at.right.cross(at.up).dot(at.back) > 0.999, "somebody starts inside out");
            check(arena.coords(at.origin).lateral < half - 3.5, "somebody starts in the wall");
            const Vec3 ahead = at.to_world({0.0, 0.0, -6.0});
            check(arena.coords(ahead).lateral < arena.coords(at.origin).lateral - 4.0, "somebody starts facing the wall");
            for (const SeenCar& other : all) {
                check((other.pose.origin - at.origin).length() > 6.0, "two start in the same place");
            }
            all.push_back({at, {}, i});
        }
    }
    // On its roof, against the wall, with somebody on top of it.
    Pose roof;
    roof.origin = {25.0, 0.6, 4.0};
    roof.up = {0.0, -1.0, 0.0};
    roof.right = {-1.0, 0.0, 0.0};
    const Pose back = tipped_back(arena, roof, {{roof, {}, 1}});
    check(back.up.y > 0.999 && back.right.cross(back.up).dot(back.back) > 0.999, "it isn't put back on its wheels");
    check(arena.coords(back.origin).lateral < half - 3.0 && !touching(back, roof), "it's put back in the wall, or in somebody");
    check((back.origin - roof.origin).length() < 9.0, "it's put back far away");
    const Pose alone = tipped_back(arena, derby_slot(arena, 0, 8), {});
    check((alone.origin - derby_slot(arena, 0, 8).origin).length() < 1e-6, "it isn't put back where it was");

    const Vec3 seen = inside_the_wall(arena, {24.0, 0.7, 0.0}, {31.5, 3.1, 0.0});
    check(arena.coords(seen).lateral < half - 0.7 && seen.y > 4.0 && seen.y < 7.0, "the camera is behind the wall");
    check((inside_the_wall(arena, {0.0, 0.7, 0.0}, {7.5, 3.1, 0.0}) - Vec3{7.5, 3.1, 0.0}).length() < 1e-9, "the camera is pulled in for nothing");
}

void test_rules() {
    const std::vector<bool> all(4, true);
    const std::vector<double> fine{90.0, 80.0, 70.0, 60.0};
    DerbyRound round;
    round.start(4);
    round.step(0.0, all, fine);
    check(round.time() == 0.0 && round.running() == 4 && !round.finished() && round.winner() < 0, "the derby begins before the start");
    const auto wait = [&](double seconds, const std::vector<bool>& alive, const std::vector<double>& health) {
        std::vector<int> idle;
        for (int i = 0; i < static_cast<int>(std::lround(seconds / kStep)); ++i) {
            for (const int car : round.step(kStep, alive, health)) {
                idle.push_back(car);
            }
        }
        return idle;
    };
    wait(39.0, all, fine);
    check(!round.warned(0), "warned too soon");
    wait(2.0, all, fine);
    check(round.warned(0) && std::abs(round.left(0) - 19.0) < 0.1, "not warned in time");
    round.note_hit(0);
    round.note_hit(1);
    round.note_hit(2);
    check(!round.warned(0) && round.warned(3) && round.cars()[0].hits == 1, "a hit doesn't count");
    const std::vector<int> idle = wait(20.0, all, fine);
    check(idle == std::vector<int>{3} && round.out(3) && round.cars()[3].idle && round.running() == 3, "hiding is allowed");
    round.note_hit(3);
    check(round.cars()[3].hits == 0, "somebody who's out goes on scoring");
    // Two go in one crash: the one in better shape is ahead.
    round.step(kStep, {true, false, false, false}, {50.0, 0.0, 0.2, 0.0});
    check(round.finished() && round.winner() == 0 && round.second() == 2, "two that die together place wrong");
    check(round.order() == std::vector<int>({0, 2, 1, 3}), "the derby's order is wrong");
    const double end = round.time();
    round.step(1.0, all, fine);
    check(round.time() == end, "it goes on after the end");

    // Nobody dies: the wait gets shorter, and then the best car wins.
    round.start(4);
    for (int i = 0; i < 470 * 4; ++i) {
        for (int car = 0; car < 4; ++car) {
            round.note_hit(car);
        }
        round.step(0.25, all, fine);
    }
    check(std::abs(round.patience() - DerbyRound::kLeastPatience) < 1e-9 && !round.finished(), "it doesn't get stricter");
    for (int i = 0; i < 44; ++i) {
        round.step(0.25, all, fine);
    }
    check(round.finished() && round.order() == std::vector<int>({0, 1, 2, 3}), "the best one doesn't win when time is up");

    round.start(1);
    wait(70.0, {true}, {50.0});
    check(!round.finished() && !round.warned(0), "alone, you're out for hitting nobody");
    round.step(kStep, {false}, {0.0});
    check(round.finished() && round.winner() == 0, "alone, it never ends");

    // Everybody at once.
    round.start(2);
    round.step(kStep, {false, false}, {0.0, 0.0});
    check(round.finished() && round.running() == 0 && round.winner() >= 0, "nobody wins when both go");

    DerbyRound guest;
    guest.start(2);
    guest.tell(round.time(), round.cars());
    guest.tell(true);
    check(guest.order() == round.order() && guest.winner() == round.winner(), "a guest sees another winner");
}

struct Bench {
    TestCar car;
    Wreck wreck;
};

// One car's corners in another's box: they stop each other there.
void collide(std::vector<Bench>& cars, std::size_t a, std::size_t b) {
    constexpr double kLong = 2.4, kWide = 0.95;
    TestCar& one = cars[a].car;
    TestCar& two = cars[b].car;
    const Vec3 apart = two.body.pose.origin - one.body.pose.origin;
    if (apart.length() > 5.5) {
        return;
    }
    const auto corners = [&](std::size_t ia, std::size_t ib) {
        TestCar& in = cars[ia].car;  // the corners'
        TestCar& of = cars[ib].car;  // the box's
        for (const Vec3& corner : {Vec3{-kWide, 0.0, -kLong}, Vec3{kWide, 0.0, -kLong}, Vec3{-kWide, 0.0, kLong}, Vec3{kWide, 0.0, kLong}, Vec3{0.0, 0.0, -kLong}, Vec3{0.0, 0.0, kLong}}) {
            const Vec3 at = in.body.pose.to_world(corner);
            const Vec3 local = of.body.pose.to_local(at);
            const double deep_x = kWide - std::abs(local.x), deep_z = kLong - std::abs(local.z);
            if (deep_x <= 0.0 || deep_z <= 0.0 || std::abs(local.y) > 1.1) {
                continue;
            }
            const Vec3 out = deep_x < deep_z ? of.body.pose.right * (local.x > 0.0 ? 1.0 : -1.0) : of.body.pose.back * (local.z > 0.0 ? 1.0 : -1.0);
            const auto give = [&](const TestCar& c) {
                const Vec3 arm = at - c.body.center_of_mass;
                return 1.0 / c.setup.mass + c.turned_by(arm.cross(out)).cross(arm).dot(out);
            };
            const double closing = -(in.body.velocity_at(at) - of.body.velocity_at(at)).dot(out);
            const double stop = (closing + std::min(std::min(deep_x, deep_z) * 4.0, 1.5)) / (give(in) + give(of));
            if (stop <= 0.0) {
                continue;
            }
            const auto knock = [&](TestCar& c, const Vec3& by) {
                c.body.linear_velocity += by * (1.0 / c.setup.mass);
                c.body.angular_velocity += c.turned_by((at - c.body.center_of_mass).cross(by));
            };
            knock(in, out * stop);
            knock(of, out * -stop);
            cars[ia].wreck.touch(ib + 1, in.body.pose.to_local(at), in.body.pose.to_local_direction(out), stop);
            cars[ib].wreck.touch(ia + 1, of.body.pose.to_local(at), of.body.pose.to_local_direction(-out), stop);
        }
    };
    corners(a, b);
    corners(b, a);
}

struct Outcome {
    double time = 0.0;
    int hits = 0, idle = 0, stuck = 0;
    double strayed = 0.0;
};

Outcome test_round(vehicle::Paving paving, const char* name, double rough, std::uint32_t seed, int count = 8, bool raining = false) {
    OvalTrack arena = OvalTrack::derby_arena(paving);
    arena.raining = raining;
    std::vector<Bench> cars;
    std::vector<DerbyDriver> bots;
    for (int i = 0; i < count; ++i) {
        const BodyStyle style = static_cast<BodyStyle>((i + static_cast<int>(seed)) % static_cast<int>(BodyStyle::Count));
        cars.push_back({TestCar(style, 1), Wreck(car_setup(style), style, seed + static_cast<std::uint32_t>(i))});
        cars.back().car.on_track(arena);
        cars.back().wreck.set_frailty(DerbyRound::frailty(arena));
        cars.back().car.place(derby_slot(arena, i, count));
        bots.emplace_back(seed * 7919u + static_cast<std::uint32_t>(i) * 104729u);
        bots.back().rough = rough;
    }
    DerbyRound round;
    round.start(count);
    Outcome all;
    std::vector<SeenCar> seen(cars.size()), others;
    std::vector<bool> alive(cars.size());
    std::vector<double> health(cars.size());
    std::vector<bool> stopped(cars.size(), false);
    double time = 0.0;
    for (; time < 500.0 && !round.finished(); time += kStep) {
        for (std::size_t i = 0; i < cars.size(); ++i) {
            alive[i] = cars[i].wreck.alive() && !stopped[i];
            health[i] = cars[i].wreck.health(dh::damage::kEngine);
            seen[i] = {cars[i].car.body.pose, cars[i].car.body.linear_velocity, static_cast<int>(i), alive[i]};
        }
        for (std::size_t i = 0; i < cars.size(); ++i) {
            TestCar& car = cars[i].car;
            car.find_ground();
            car.wheels(kStep);
            car.speed_up(kStep);
        }
        for (std::size_t i = 0; i < cars.size(); ++i) {
            for (std::size_t j = 0; j < i; ++j) {
                collide(cars, i, j);
            }
        }
        for (std::size_t i = 0; i < cars.size(); ++i) {
            TestCar& car = cars[i].car;
            meet_walls(car, [&](const Vec3& at, const Vec3& push, double impulse) {
                cars[i].wreck.touch(1000, car.body.pose.to_local(at), car.body.pose.to_local_direction(push), impulse);
            });
            car.move(kStep);
            cars[i].wreck.step(kStep, car.body.pose, car.body.linear_velocity, car.chassis.ground_speed(), -0.72);
            for (const Impact& impact : cars[i].wreck.impacts()) {
                if (impact.impulse > DerbyRound::kHit && std::any_of(seen.begin(), seen.end(), [&](const SeenCar& o) { return o.id != static_cast<int>(i) && o.alive && (o.pose.origin - car.body.pose.origin).length() < DerbyRound::kReach; })) {
                    round.note_hit(static_cast<int>(i));
                }
            }
            car.chassis.sim().set_modifiers(cars[i].wreck.handling());
            others = seen;
            others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
            vehicle::DriverInput input;
            if (alive[i]) {
                bots[i].left = round.left(static_cast<int>(i));
                input = bots[i].update(arena, car.chassis, car.body, others, kStep);
                if (bots[i].stuck()) {
                    ++all.stuck;
                    if (talk) {
                        std::printf("  %.0f s: car %d %s, up %.2f, lateral %.1f, %d wrecks and %d others within 5 m\n", time, static_cast<int>(i), bots[i].state(), car.body.pose.up.y, arena.coords(car.body.pose.origin).lateral,
                                    static_cast<int>(std::count_if(others.begin(), others.end(), [&](const SeenCar& o) { return !o.alive && (o.pose.origin - car.body.pose.origin).length() < 5.0; })),
                                    static_cast<int>(std::count_if(others.begin(), others.end(), [&](const SeenCar& o) { return o.alive && (o.pose.origin - car.body.pose.origin).length() < 5.0; })));
                    }
                    car.place(tipped_back(arena, car.body.pose, others));
                    car.chassis.reset();
                    bots[i].was_reset();
                }
            } else {
                input.brake = car.chassis.ground_speed() > 0.5 ? 0.15 : 0.0;
            }
            car.control(input, kStep);
            all.strayed = std::max(all.strayed, arena.coords(car.body.pose.origin).lateral);
        }
        for (const int car : round.step(kStep, alive, health)) {
            if (talk) {
                std::printf("  %.0f s: car %d hid too long\n", time, car);
            }
            stopped[static_cast<std::size_t>(car)] = true;
            cars[static_cast<std::size_t>(car)].wreck.stop();
            check(!cars[static_cast<std::size_t>(car)].wreck.alive(), "a car out for hiding still runs");
            ++all.idle;
        }
        if (talk && std::fmod(time, 5.0) < kStep) {
            std::printf("%5.0f s", time);
            for (std::size_t i = 0; i < cars.size(); ++i) {
                const Vec3& at = cars[i].car.body.pose.origin;
                std::printf(" | %s %.0f,%.0f %.0f m/s %.0f%%", alive[i] ? bots[i].state() : "out", at.x, at.z, cars[i].car.body.linear_velocity.length(), health[i]);
            }
            std::printf("\n");
        }
    }
    all.time = time;
    for (const DerbyRound::Car& each : round.cars()) {
        all.hits += each.hits;
    }
    std::printf("%-8s derby of %d: car %d won after %.0f s, %d hits, %d out for hiding, %d tipped back or freed, %.1f m off the centreline\n",
                name, count, round.winner(), time, all.hits, all.idle, all.stuck, all.strayed);
    const std::string who = std::string("derby, ") + name;
    check(round.finished() && round.winner() >= 0, who + ": nobody wins");
    check(all.strayed < arena.track_width * 0.5, who + ": somebody leaves the arena");
    return all;
}

void test_rounds(vehicle::Paving paving, const char* name, double rough, bool raining = false) {
    constexpr int kRounds = 5;
    Outcome all;
    for (std::uint32_t seed = 1; seed <= kRounds; ++seed) {
        const Outcome one = test_round(paving, name, rough, seed * 31u, 8, raining);
        all.time += one.time;
        all.hits += one.hits;
        all.idle += one.idle;
        all.stuck += one.stuck;
    }
    const std::string who = std::string("derbies, ") + name;
    check(all.time / kRounds > 45.0 && all.time / kRounds < 420.0, who + ": over at once, or never");
    check(all.hits >= 25 * kRounds, who + ": they hardly hit each other");
    // The polite do let the clock decide more often, and so does snow.
    check(all.idle <= (rough < 0.3 || paving == vehicle::Paving::Snow ? 5 : 2) * kRounds, who + ": too many are out for hiding");
    check(all.stuck <= 5 * kRounds, who + ": they keep getting stuck");
}

}  // namespace

int main(int argc, char**) {
    talk = argc > 1;  // any argument: how the rounds go, every 5 s
    test_arena();
    test_rules();
    test_rounds(vehicle::Paving::Clay, "polite", 0.0);
    test_rounds(vehicle::Paving::Clay, "rough", 0.7);
    test_rounds(vehicle::Paving::Clay, "mean", 1.0);
    test_rounds(vehicle::Paving::Asphalt, "asphalt", 0.7);
    test_rounds(vehicle::Paving::Snow, "snow", 0.7);
    test_rounds(vehicle::Paving::Clay, "wet clay", 0.7, true);
    test_rounds(vehicle::Paving::Asphalt, "wet asph", 0.7, true);
    test_round(vehicle::Paving::Clay, "full", 0.7, 5, 16);
    test_round(vehicle::Paving::Clay, "two", 0.7, 5, 2);
    std::printf(failures == 0 ? "all derby checks passed\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
