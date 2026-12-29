// SPDX-License-Identifier: GPL-3.0-or-later
// Whether a car always does what its driver asks: the lever and the gearbox
// agree, throttle means forwards, the pedal means the same in both gearboxes,
// and a battered car still gets up to speed. With "record" it prints the
// speeds of healthy cars, which is where kWas comes from.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "dh/port/gear_lever.hpp"
#include "dh/port/mods.hpp"
#include "dh/port/wreck.hpp"
#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

constexpr double kStep = 1.0 / 120.0, kMph = 2.23694;
constexpr int kDirt = 1, kAsphalt = 7;
constexpr int kGrounds[] = {kAsphalt, kDirt};
constexpr double kAgree = 0.4;      // s the lever and the gearbox may differ: a shift takes 0.18, one the automatic began 0.35
constexpr double kMovingOff = 1.0;  // m/s

std::string say(const char* format, ...) {
    char out[400];
    va_list all;
    va_start(all, format);
    std::vsnprintf(out, sizeof out, format, all);
    va_end(all);
    return out;
}

// Counts for each thing that must hold, and shows the first few that don't.
struct Section {
    const char* name;
    int checks = 0, failures = 0;
    std::mutex lock;

    explicit Section(const char* of) : name(of) {}
    void check(bool ok, const std::string& what) {
        const std::lock_guard<std::mutex> hold(lock);
        ++checks;
        if (!ok && ++failures <= 6) {
            std::printf("FAIL %s: %s\n", name, what.c_str());
        }
    }
    bool done() const {
        std::printf("%-36s %6d checks, %d failed\n", name, checks, failures);
        return failures == 0;
    }
};

std::vector<CarSetup> all_cars() {
    std::vector<CarSetup> cars;
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        cars.push_back(car_setup(static_cast<BodyStyle>(style)));
    }
    Troubles troubles;
    const int van = admit(ModKind::Car, "test-van", R"({"name": "Light van", "base": "van", "drive": {"mass": 2050, "power": 0.8}})", troubles);
    if (van < 0) {
        std::printf("FAIL the van isn't taken: %s\n", troubles.empty() ? "" : troubles[0].c_str());
        std::exit(1);
    }
    cars.push_back(car_setup(static_cast<BodyStyle>(van)));
    return cars;
}

const char* name_of(int surface) {
    switch (static_cast<vehicle::Surface>(surface)) {
        case vehicle::Surface::Asphalt: return "asphalt";
        case vehicle::Surface::PackedDirt: return "dirt";
        case vehicle::Surface::LooseDirt: return "loose dirt";
        case vehicle::Surface::Mud: return "mud";
        default: return "snow";
    }
}

// Whether the gear the lever is in has yet to go in. (Written so that it also
// builds with the lever as it was before there was any waiting.)
template <class Lever>
bool is_waiting(const Lever& lever, const Chassis& car) {
    if constexpr (requires { lever.waiting(car); }) {
        return lever.waiting(car) == lever.gear();
    } else {
        return false;
    }
}

// A player at the wheel, with the game's lever and in its order (DHCar.cpp).
struct Player {
    TestCar car;
    GearLever lever;
    vehicle::DriverInput keys;
    bool manual = true;
    double push = 0.0;                  // m/s^2, + = ahead
    double apart = 0.0, longest = 0.0;  // s the lever and the gearbox have differed, since it was last moved
    int was_in = 1;

    Player(const CarSetup& setup, int surface, bool shifts) : car(setup, surface), manual(shifts) { drive(0.5); }

    int gearbox() const { return car.chassis.sim().telemetry().gear; }
    double speed() const { return car.chassis.ground_speed(); }
    bool waits() const { return is_waiting(lever, car.chassis); }
    // There's something to wait for: reverse while it rolls on, or a gear too low.
    bool may_wait() const {
        return lever.gear() < 0 ? speed() > 2.9 : lever.gear() > 0 && speed() > 0.0 && manual_revs(car.chassis, lever.gear()) > car.setup.params.engine.redline_rpm * 0.95;
    }
    void tick() {
        keys.gear = manual ? lever.gear() : vehicle::kAutomatic;
        car.force += car.body.pose.back * (-push * car.setup.mass);
        car.tick(keys, kStep);
        const bool moved = lever.gear() != was_in;
        was_in = lever.gear();
        apart = manual && !moved && was_in != gearbox() && !(waits() && may_wait()) ? apart + kStep : 0.0;
        longest = std::max(longest, apart);
    }
    void drive(double seconds) {
        for (int i = static_cast<int>(std::lround(seconds / kStep)); i > 0; --i) {
            tick();
        }
    }
    void roll(double along) { car.body.linear_velocity = car.body.pose.back * -along; }
    void lift(double by) {
        car.body.pose.origin.y += by;
        car.body.center_of_mass.y += by;
    }
    // Up until it says first, or down to it, `gap` seconds apart; without a
    // gap all in one step, and then as fast as it goes.
    double to_first(double gap) {
        for (int i = 0; gap <= 0.0 && i < 2 && lever.gear() < 1; ++i) {
            lever.move(1, car.chassis);
        }
        double t = 0.0;
        for (; lever.gear() != 1 && t < 6.0; t += std::max(gap, kStep)) {
            lever.move(lever.gear() < 1 ? 1 : -1, car.chassis);
            drive(std::max(gap, kStep));
        }
        return t;
    }
    // Seconds until it's on its way forwards, or `within` if it isn't by then.
    double sets_off(double within) {
        for (double t = 0.0; t < within; t += kStep) {
            tick();
            if (speed() > kMovingOff && gearbox() > 0) {
                return t;
            }
        }
        return within;
    }
    std::string now() const {
        return say("lever %d%s, gearbox %d, %.1f m/s", lever.gear(), waits() ? " (waiting)" : "", gearbox(), speed());
    }
};

template <class Do>
void crew(int jobs, Do each) {
    std::atomic<int> next{0};
    std::vector<std::thread> all;
    for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); ++i) {
        all.emplace_back([&] {
            for (int job = next++; job < jobs; job = next++) {
                each(job);
            }
        });
    }
    for (std::thread& one : all) {
        one.join();
    }
}

// a. Whatever the car is doing, up into first with a foot down drives off.
bool test_first(const std::vector<CarSetup>& cars) {
    Section holds("a. first drives off");
    std::mutex lock;
    double slowest = 0.0, apart = 0.0;
    crew(static_cast<int>(cars.size()) * 2, [&](int job) {
        const CarSetup& setup = cars[static_cast<std::size_t>(job / 2)];
        const int ground = kGrounds[job % 2];
        for (const double back : {0.0, 0.5, 1.0, 2.0, 2.5, 2.9, 3.1, 3.5, 5.0, 8.0, 12.0}) {
            for (const int from : {-1, 0, 1}) {
                for (const double gap : {0.0, 0.05, 0.2}) {
                    for (int how = 0; how < 6; ++how) {  // foot down after the shift, before it, mid-shift, pushed, off the ground, put back
                        Player me(setup, ground, true);
                        for (int i = 0; i < 5 && me.lever.gear() > from; ++i) {
                            me.lever.move(-1, me.car.chassis);
                            me.drive(how == 2 ? kStep : 0.4);
                        }
                        me.roll(-back);
                        me.drive(kStep * 2);
                        if (how == 3) {
                            me.push = -1.5;
                        } else if (how == 4) {
                            me.lift(0.6);
                        } else if (how == 5) {
                            me.car.chassis.reset();  // as ADHCar::Place does
                            me.lever.reset();
                        }
                        me.keys.throttle = how == 1 ? 1.0 : 0.0;
                        const double pressed = me.to_first(gap);
                        me.keys.throttle = 1.0;
                        const double limit = 2.5 + back / 2.5 + (how == 3 ? 1.0 + back / 2.0 : 0.0);
                        const double took = pressed + me.sets_off(limit + 2.0);
                        const std::string what = say("%s on %s, %.1f m/s backwards in %d, presses %.2f s apart, case %d", setup.name, name_of(ground), back, from, gap, how);
                        holds.check(took < limit, what + say(": %.1f s (limit %.1f), ", took, limit) + me.now());
                        holds.check(me.longest < kAgree, what + say(": lever and gearbox differ for %.2f s, ", me.longest) + me.now());
                        holds.check(me.lever.gear() == 1, what + ": not in first, " + me.now());
                        const std::lock_guard<std::mutex> hold(lock);
                        slowest = std::max(slowest, took / limit);
                        apart = std::max(apart, me.longest);
                    }
                }
            }
        }
    });
    std::printf("   the slowest took %.0f%% of its limit, lever and gearbox differed for %.2f s at most\n", slowest * 100.0, apart);
    return holds.done();
}

// a. Anything at all with the lever, the pedals and the wheel, and it can
// still be driven off.
bool test_mashing(const std::vector<CarSetup>& cars) {
    Section holds("a. after random mashing");
    constexpr int kRuns = 6000;
    constexpr vehicle::Surface kAll[] = {vehicle::Surface::Asphalt, vehicle::Surface::PackedDirt, vehicle::Surface::LooseDirt, vehicle::Surface::Mud, vehicle::Surface::Snow};
    std::mutex lock;
    double slowest = 0.0, apart = 0.0;
    crew(kRuns, [&](int run) {
        std::mt19937 dice(static_cast<unsigned>(run) + 1u);
        // Not std::uniform_real_distribution, which every library does its own way.
        const auto roll = [&](double low, double high) { return low + (high - low) * (dice() / 4294967296.0); };
        const int ground = static_cast<int>(kAll[static_cast<int>(roll(0.0, 4.999))]);
        const CarSetup& setup = cars[static_cast<std::size_t>(run) % cars.size()];
        Player me(setup, ground, true);
        vehicle::HandlingModifiers hurt;
        hurt.engine_power = roll(0.38, 1.0);
        for (double& each : hurt.grip) {
            each = roll(0.6, 1.0);
        }
        me.car.chassis.sim().set_modifiers(hurt);
        for (int step = 0; step < 12; ++step) {
            me.keys.throttle = roll(0.0, 1.0) < 0.6 ? 1.0 : roll(0.0, 1.0);
            me.keys.brake = roll(0.0, 1.0) < 0.25 ? roll(0.0, 1.0) : 0.0;
            me.keys.steer = roll(-1.0, 1.0);
            me.keys.handbrake = roll(0.0, 1.0) < 0.1;
            me.push = roll(0.0, 1.0) < 0.15 ? roll(-6.0, 6.0) : 0.0;
            if (roll(0.0, 1.0) < 0.05) {
                me.lift(roll(0.1, 0.8));
            }
            if (roll(0.0, 1.0) < 0.05) {
                me.car.chassis.reset();
                me.lever.reset();
            }
            if (roll(0.0, 1.0) < 0.07) {  // the other gearbox for a while, as with G
                me.manual = false;
                me.drive(roll(0.0, 1.0));
                me.manual = true;
                me.lever.take_over(me.car.chassis);
            }
            const int way = roll(0.0, 1.0) < 0.5 ? 1 : -1;
            for (int i = static_cast<int>(roll(0.0, 4.0)); i > 0; --i) {
                me.lever.move(way, me.car.chassis);
                me.drive(roll(0.0, 1.0) < 0.5 ? roll(0.0, 0.2) : 0.0);
            }
            me.drive(roll(0.0, 1.5));
        }
        const double mashed = me.longest;
        me.keys = {};
        me.push = 0.0;
        const double from = me.speed();
        // Going fast forwards, first is no good to anybody: brake.
        me.keys.brake = from > 8.0 ? 1.0 : 0.0;
        for (int i = 0; i < 1800 && me.speed() > 8.0; ++i) {
            me.tick();
        }
        me.keys.brake = 0.0;
        me.keys.throttle = 1.0;
        const double pressed = me.to_first(0.1);
        const double mu = me.car.ground.grip.mu;
        const double limit = 4.0 + std::max(-from, 0.0) / (mu * 2.0) + (mu < 0.5 ? 2.0 : 0.0);
        const double took = pressed + me.sets_off(limit);
        const std::string what = say("run %d, %s on %s from %.1f m/s", run, setup.name, name_of(ground), from);
        holds.check(took < limit && me.lever.gear() == 1, what + say(": %.1f s (limit %.1f), ", took, limit) + me.now());
        holds.check(mashed < kAgree, what + say(": lever and gearbox differed for %.2f s", mashed));
        const std::lock_guard<std::mutex> hold(lock);
        slowest = std::max(slowest, took / limit);
        apart = std::max(apart, me.longest);
    });
    std::printf("   the slowest took %.0f%% of its limit, lever and gearbox differed for %.2f s at most\n", slowest * 100.0, apart);
    return holds.done();
}

// b. Reverse, asked for on the move: it comes once the car is slow enough.
bool test_waiting(const std::vector<CarSetup>& cars) {
    Section holds("b. reverse asked for at speed");
    for (const CarSetup& setup : cars) {
        for (const int ground : kGrounds) {
            for (const double speed : {5.0, 12.0, 20.0}) {
                for (const bool cancel : {false, true}) {
                    Player me(setup, ground, true);
                    me.roll(speed);
                    me.drive(0.1);
                    me.lever.take_over(me.car.chassis);
                    me.drive(0.4);
                    // Down all the way, with a foot on the brake for the gears that are too low as yet.
                    for (int i = 0; i < 30 && me.lever.gear() >= 0; ++i) {
                        me.keys.brake = me.lever.move(-1, me.car.chassis) ? me.keys.brake : 1.0;
                        me.drive(0.1);
                    }
                    const std::string what = say("%s on %s at %.0f m/s%s", setup.name, name_of(ground), speed, cancel ? ", called off" : "");
                    holds.check(me.gearbox() >= 0, what + ": it's in reverse at speed");
                    if (cancel) {
                        me.lever.move(1, me.car.chassis);
                    }
                    double fastest = 0.0;  // that it was in reverse at
                    me.keys.brake = 1.0;
                    double slow = 0.0;
                    for (int i = 0; i < 120 * 12 && slow < 1.0; ++i) {
                        me.tick();
                        slow = std::abs(me.speed()) < 1.0 ? slow + kStep : 0.0;
                        fastest = me.gearbox() < 0 ? std::max(fastest, me.speed()) : fastest;
                    }
                    holds.check(fastest < 3.2, what + say(": reverse goes in at %.1f m/s", fastest));
                    if (cancel) {
                        holds.check(me.gearbox() >= 0 && !me.waits(), what + ": reverse goes in all the same, " + me.now());
                        continue;
                    }
                    holds.check(me.gearbox() == -1 && me.lever.gear() == -1 && !me.waits(), what + ": reverse never comes, " + me.now());
                    me.keys.brake = 0.0;
                    me.keys.throttle = 1.0;
                    me.drive(2.5);
                    holds.check(me.speed() < -1.0, what + ": it doesn't back up, " + me.now());
                }
            }
        }
    }
    return holds.done();
}

// c. The automatic: throttle means forwards, whatever else is going on.
bool test_automatic(const std::vector<CarSetup>& cars) {
    Section holds("c. the automatic");
    double slowest = 0.0;
    for (const CarSetup& setup : cars) {
        for (const int ground : kGrounds) {
            const std::string who = say("%s on %s", setup.name, name_of(ground));
            for (const double rest : {0.0, 0.03, 0.05, 0.08, 0.1, 0.12, 0.15}) {
                for (const double back : {0.0, 1.0, 3.0, 6.0}) {
                    for (const double push : {0.0, -1.0, -2.0}) {
                        Player me(setup, ground, false);
                        me.keys.brake = 1.0;
                        for (int i = 0; i < 120 * 8 && (me.gearbox() > 0 || me.speed() > -back); ++i) {
                            me.tick();
                        }
                        me.keys.brake = rest;
                        me.keys.throttle = 1.0;
                        me.push = push;
                        // Whoever holds the brake a little has less to pull away with.
                        const double limit = 3.0 + back / 3.0 + (push < 0.0 ? 2.5 : 0.0) + rest * 10.0;
                        const double took = me.sets_off(limit + 1.0);
                        slowest = std::max(slowest, took / limit);
                        holds.check(took < limit, who + say(" backing at %.0f m/s, brake at %.2f, pushed %.1f m/s2: %.1f s (limit %.1f), ", back, rest, push, took, limit) + me.now());
                    }
                }
            }
            // And the brake means backwards, once it has stopped the car.
            for (const double speed : {0.0, 10.0, 20.0}) {
                for (const double foot : {0.0, 0.04}) {  // on the throttle
                    Player me(setup, ground, false);
                    me.roll(speed);
                    me.drive(0.2);
                    me.keys.brake = 1.0;
                    me.keys.throttle = foot;
                    double stopped = -1.0, reversed = -1.0;
                    bool early = false;
                    for (int i = 0; i < 120 * 12 && reversed < 0.0; ++i) {
                        me.tick();
                        early = early || (me.gearbox() < 0 && me.speed() > 1.0);
                        stopped = stopped < 0.0 && std::abs(me.speed()) < 0.5 ? i * kStep : stopped;
                        reversed = me.gearbox() < 0 ? i * kStep : -1.0;
                    }
                    holds.check(!early, who + ": the brake selects reverse at speed");
                    holds.check(reversed >= 0.0 && reversed - stopped < 0.8, who + ": holding the brake doesn't give reverse, " + me.now());
                    me.drive(3.0);
                    holds.check(me.speed() < -2.0, who + ": holding the brake doesn't back it up, " + me.now());
                }
            }
            // Both pedals to the floor from a standstill never picks reverse.
            Player both(setup, ground, false);
            both.keys.brake = both.keys.throttle = 1.0;
            both.drive(2.0);
            holds.check(both.gearbox() > 0, who + ": both pedals give reverse");
        }
    }
    std::printf("   the slowest took %.0f%% of its limit\n", slowest * 100.0);
    return holds.done();
}

// mph after `seconds` with the pedal there, shifted as the game would; or
// `until`, and when that was.
double pull(const CarSetup& setup, int ground, bool manual, double pedal, double seconds, const vehicle::HandlingModifiers& hurt = {}, double until = 1e9, double* when = nullptr) {
    TestCar car(setup, ground);
    car.chassis.sim().set_modifiers(hurt);
    RevShifter shifter;
    for (int i = -60; i < static_cast<int>(seconds / kStep); ++i) {
        vehicle::DriverInput keys;
        keys.throttle = i < 0 ? 0.0 : pedal;
        if (manual) {
            keys = shifter.update(keys, car.chassis, kStep);
        }
        car.tick(keys, kStep);
        if (car.chassis.ground_speed() * kMph > until) {
            if (when != nullptr) {
                *when = i * kStep;
            }
            return until;
        }
    }
    return car.chassis.ground_speed() * kMph;
}

// d. As much pedal, about as much speed, whoever shifts. With a little of it on
// dirt a torque converter creeps where a clutch doesn't.
constexpr double kAlike = 0.2, kCreep = 0.25;
bool test_pedal(const std::vector<CarSetup>& cars) {
    Section holds("d. the same pedal in both");
    for (const int ground : kGrounds) {
        double worst[4] = {};
        for (const CarSetup& setup : cars) {
            double before[2] = {};
            for (int p = 0; p < 4; ++p) {
                const double pedal = (p + 1) * 0.25;
                const double automatic = pull(setup, ground, false, pedal, 6.0), manual = pull(setup, ground, true, pedal, 6.0);
                const double off = manual / automatic - 1.0;
                worst[p] = std::abs(off) > std::abs(worst[p]) ? off : worst[p];
                holds.check(std::abs(off) < (ground == kDirt && p == 0 ? kCreep : kAlike), say("%s on %s, pedal %.2f for 6 s: automatic %.1f mph, manual %.1f (%+.0f%%)", setup.name, name_of(ground), pedal, automatic, manual, off * 100.0));
                // Where the tyres spin more of it is no use, but it may not cost much either.
                holds.check(automatic > before[0] * 0.97 && manual > before[1] * 0.97, say("%s on %s: pedal %.2f is slower than less of it, %.1f after %.1f and %.1f after %.1f mph", setup.name, name_of(ground), pedal, automatic, before[0], manual, before[1]));
                before[0] = automatic;
                before[1] = manual;
            }
        }
        std::printf("   manual against automatic on %-7s 25%%: %+.0f%%, 50%%: %+.0f%%, 75%%: %+.0f%%, 100%%: %+.0f%% at worst\n", name_of(ground), worst[0] * 100.0, worst[1] * 100.0, worst[2] * 100.0, worst[3] * 100.0);
    }
    return holds.done();
}

// e. mph flat out after these seconds before any of this: car, ground, gearbox.
constexpr double kTimes[] = {4.0, 8.0, 15.0, 20.0};
constexpr double kSlower = 0.03;  // no more than that
constexpr double kTop = 110.0;    // mph every healthy car gets to on asphalt
constexpr double kWas[7][2][2][4] = {
    {{{32.7, 55.2, 80.2, 91.2}, {31.2, 56.2, 81.5, 90.5}}, {{29.4, 53.5, 76.7, 89.0}, {27.5, 50.8, 76.7, 88.1}}},  // Sedan
    {{{34.0, 57.4, 83.7, 94.2}, {31.1, 57.8, 84.2, 90.8}}, {{30.0, 54.1, 79.9, 90.8}, {27.7, 52.0, 79.3, 88.9}}},  // Coupe
    {{{29.5, 51.6, 72.1, 84.0}, {31.5, 52.8, 75.3, 86.3}}, {{27.5, 49.1, 69.2, 80.6}, {28.0, 48.4, 71.1, 82.2}}},  // Wagon
    {{{34.9, 58.0, 83.8, 93.4}, {32.2, 58.7, 84.3, 90.5}}, {{30.8, 54.7, 80.1, 90.2}, {28.6, 53.1, 79.6, 88.7}}},  // Hatch
    {{{28.5, 50.5, 71.5, 83.7}, {29.7, 51.2, 74.3, 85.8}}, {{26.2, 47.7, 68.4, 80.1}, {25.8, 46.6, 69.8, 81.4}}},  // Van
    {{{35.9, 63.6, 93.5, 107.5}, {31.1, 61.3, 90.5, 91.2}}, {{29.9, 56.7, 89.7, 102.1}, {28.0, 54.2, 86.8, 90.2}}},  // Muscle
    {{{27.1, 47.7, 67.6, 79.0}, {29.7, 49.6, 71.2, 82.0}}, {{25.3, 45.3, 64.8, 75.7}, {25.9, 45.5, 67.1, 77.8}}},  // Light van
};

bool test_speed(const std::vector<CarSetup>& cars) {
    Section healthy("e. healthy cars as fast as before"), battered("e. battered ones still get going");
    double most[2] = {0.0, 0.0}, slowest = 1e9;
    for (std::size_t c = 0; c < cars.size(); ++c) {
        for (int g = 0; g < 2; ++g) {
            for (const bool manual : {false, true}) {
                const std::string who = say("%s on %s, %s", cars[c].name, name_of(kGrounds[g]), manual ? "manual" : "automatic");
                for (int t = 0; t < 4; ++t) {
                    const double now = pull(cars[c], kGrounds[g], manual, 1.0, kTimes[t]), was = kWas[c][g][manual][t];
                    healthy.check(now > was * (1.0 - kSlower), who + say(": %.1f mph after %.0f s, it was %.1f (%+.1f%%)", now, kTimes[t], was, (now / was - 1.0) * 100.0));
                }
                if (g == 0) {
                    const double top = pull(cars[c], kAsphalt, manual, 1.0, 90.0);
                    slowest = std::min(slowest, top);
                    healthy.check(top > kTop, who + say(": %.1f mph is all it does", top));
                }
                for (const int engine : {5, 7, 10}) {
                    Wreck wreck(cars[c], static_cast<BodyStyle>(cars[c].built_on), 3);
                    Wear wear;
                    wear.health[dh::damage::kEngine] = static_cast<std::uint8_t>(engine);
                    for (const int wheel : {dh::damage::kWheelFL, dh::damage::kWheelFR, dh::damage::kWheelRL, dh::damage::kWheelRR}) {
                        wear.health[static_cast<std::size_t>(wheel)] = 20;
                    }
                    wreck.wear(wear);
                    const double enough = g == 0 ? 60.0 : 45.0;
                    double when = 99.0;
                    const double got = pull(cars[c], kGrounds[g], manual, 1.0, 30.0, wreck.handling(), enough, &when);
                    most[g] = std::max(most[g], when);
                    battered.check(got >= enough, who + say(", engine at %d%%: %.1f mph after 30 s, not %.0f", engine, got, enough));
                }
            }
        }
    }
    std::printf("   the slowest healthy car does %.0f mph on asphalt\n", slowest);
    std::printf("   a battered car takes %.1f s to 60 mph on asphalt and %.1f s to 45 mph on dirt at most (99: never)\n", most[0], most[1]);
    const bool good = healthy.done();
    return battered.done() && good;
}

// f. Rolling at a steady speed in one gear: more pedal, more torque, and all of
// it is all the engine has.
bool test_torque(const std::vector<CarSetup>& cars) {
    Section holds("f. pedal and torque");
    double least = 9.0;
    for (const CarSetup& setup : cars) {
        for (const bool manual : {false, true}) {
            for (const double speed : {8.0, 12.0, 18.0, 25.0, 32.0}) {
                double before = -1e9;
                for (int p = 0; p <= 20; ++p) {
                    Player me(setup, kAsphalt, manual);
                    me.car.ground.grip.mu = 3.0;  // it's the engine that's looked at, not the tyres
                    me.roll(speed);
                    me.drive(0.1);
                    me.lever.take_over(me.car.chassis);
                    me.keys.throttle = p * 0.05;
                    const BodyState held = me.car.body;  // on rollers
                    double torque = 0.0, revs = 0.0, coupled = 0.0;
                    constexpr int kLook = 24;
                    for (int i = 0; i < 300; ++i) {
                        me.car.body = held;
                        me.roll(speed);
                        me.tick();
                        if (i >= 300 - kLook) {
                            const vehicle::VehicleSim& sim = me.car.chassis.sim();
                            torque += sim.telemetry().drive_torque / kLook;
                            revs += sim.telemetry().engine_rpm / kLook;
                            coupled += 0.5 * (sim.wheels()[2].omega + sim.wheels()[3].omega) * 30.0 / kPi / kLook;
                        }
                    }
                    const std::string what = say("%s, %s at %.0f m/s, pedal %.2f in gear %d", setup.name, manual ? "manual" : "automatic", speed, p * 0.05, me.gearbox());
                    holds.check(torque > before - std::max(5.0, std::abs(before) * 0.01), what + say(": %.0f N m, less than %.0f with less of it", torque, before));
                    before = torque;
                    if (p == 20) {
                        const vehicle::GearboxParams& box = setup.params.gearbox;
                        const auto in = static_cast<std::size_t>(std::max(me.gearbox(), 1) - 1);
                        const double ratio = manual ? box.manual_ratios[in] * box.manual_final_drive : box.forward_ratios[in] * box.final_drive;
                        const double all = vehicle::engine_torque(setup.params.engine, revs) * ratio * box.efficiency *
                                           (manual ? 1.0 : vehicle::converter_multiplier(setup.params.engine, coupled * ratio));
                        least = std::min(least, torque / all);
                        holds.check(torque > all * 0.98, what + say(": %.0f N m of the %.0f there are", torque, all));
                    }
                }
            }
        }
    }
    std::printf("   the whole pedal gives at least %.1f%% of the curve\n", least * 100.0);
    return holds.done();
}

// g. Out of a turn in top: the foot to the floor has the automatic change
// down, and it pulls about as well as somebody who shifts. Half the pedal doesn't.
double out_of_a_turn(const CarSetup& setup, int ground, bool shifts, double pedal, int& lowest, int& changes) {
    Player me(setup, ground, false);
    me.roll(27.0);
    me.drive(0.5);
    RevShifter shifter;
    for (int i = 0; i < 4000 && me.speed() > 18.0; ++i) {  // rolls out, into top
        me.car.tick(shifts ? shifter.update({}, me.car.chassis, kStep) : vehicle::DriverInput{}, kStep);
    }
    int was = me.gearbox();
    lowest = was;
    changes = 0;
    double t = 0.0;
    for (; t < 15.0 && me.speed() < 30.0; t += kStep) {
        vehicle::DriverInput keys;
        keys.throttle = pedal;
        me.car.tick(shifts ? shifter.update(keys, me.car.chassis, kStep) : keys, kStep);
        changes += me.gearbox() != was ? 1 : 0;
        was = me.gearbox();
        lowest = std::min(lowest, was);
    }
    return t;
}

bool test_kickdown(const std::vector<CarSetup>& cars) {
    Section holds("g. the automatic kicks down");
    double worst = 0.0;
    for (const CarSetup& setup : cars) {
        for (const int ground : kGrounds) {
            const std::string who = say("%s on %s", setup.name, name_of(ground));
            int lowest = 0, changes = 0, ignored = 0;
            const double manual = out_of_a_turn(setup, ground, true, 1.0, lowest, ignored);
            const double automatic = out_of_a_turn(setup, ground, false, 1.0, lowest, changes);
            worst = std::max(worst, automatic / manual);
            holds.check(automatic < manual * 1.1, who + say(": %.1f s from 18 to 30 m/s, %.1f shifted by hand", automatic, manual));
            holds.check(lowest == 2 && changes <= 2, who + say(": down to %d in %d changes", lowest, changes));
            out_of_a_turn(setup, ground, false, 0.5, lowest, changes);
            holds.check(lowest == 3, who + ": changes down on half the pedal");
        }
    }
    std::printf("   out of a turn the automatic takes %.2f of the manual's time at most\n", worst);
    return holds.done();
}

void record(const std::vector<CarSetup>& cars) {
    for (const CarSetup& setup : cars) {
        std::printf("    {");
        for (int g = 0; g < 2; ++g) {
            std::printf("%s{", g ? ", " : "");
            for (const bool manual : {false, true}) {
                std::printf("%s{", manual ? ", " : "");
                for (int t = 0; t < 4; ++t) {
                    std::printf("%s%.1f", t ? ", " : "", pull(setup, kGrounds[g], manual, 1.0, kTimes[t]));
                }
                std::printf("}");
            }
            std::printf("}");
        }
        std::printf("},  // %s\n", setup.name);
    }
}

}  // namespace

int main(int count, char** words) {
    const std::vector<CarSetup> cars = all_cars();
    if (count > 1 && std::strcmp(words[1], "record") == 0) {
        record(cars);
        return 0;
    }
    bool good = test_first(cars);
    good = test_mashing(cars) && good;
    good = test_waiting(cars) && good;
    good = test_automatic(cars) && good;
    good = test_pedal(cars) && good;
    good = test_speed(cars) && good;
    good = test_torque(cars) && good;
    good = test_kickdown(cars) && good;
    std::puts(good ? "all driving checks passed" : "some driving checks failed");
    return good ? 0 : 1;
}
