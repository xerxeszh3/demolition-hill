// SPDX-License-Identifier: GPL-3.0-or-later
// The hill without an engine: the truck tows its trailer round, bots drive up
// the ramp and ride it, and somebody wins. Cars don't bump into each other or
// the trailer here; wheels do stand on it, and the track's walls stop them.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "dh/port/hill.hpp"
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

struct TestRig {
    TestCar truck, trailer;
    double raise = 0.0;

    TestRig(const OvalTrack* track, double along) : truck(truck_setup(track ? track->paving : vehicle::Paving::Clay), 1), trailer(trailer_setup(), 1) {
        if (track) {
            const auto ruts = std::make_shared<Ruts>(*track);
            truck.on_track(*track, ruts);
            trailer.on_track(*track, ruts);
            put(rig_poses(*track, along, 0.0, 0.1));
        } else {
            Pose at;
            at.origin = {0.0, 0.75, 0.0};
            RigPoses flat{at, at};
            flat.trailer.origin = at.to_world(kTruckHitch) - trailer::kHitch;
            put(flat);
        }
    }
    void put(const RigPoses& at) {
        truck.place(at.truck);
        trailer.place(at.trailer);
        raise = truck.track ? ramp_raise_wanted(*truck.track, at.trailer) : 0.0;
    }
    RigState state() const { return {truck.body, truck.chassis.ground_speed(), {trailer.body, raise}}; }
    Vec3 gap() const { return truck.body.pose.to_world(kTruckHitch) - trailer.body.pose.to_world(trailer::kHitch); }

    void tick(const vehicle::DriverInput& input) {
        for (TestCar* each : {&truck, &trailer}) {
            each->find_ground();
            each->wheels(kStep);
            each->speed_up(kStep);
        }
        // The ball: whatever push takes away the difference in speed there.
        const Vec3 at = truck.body.pose.to_world(kTruckHitch);
        const Vec3 off = truck.body.velocity_at(at) - trailer.body.velocity_at(at) + gap() * (0.2 / kStep);
        std::array<Vec3, 3> k;
        const Vec3 ways[] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
        for (std::size_t i = 0; i < 3; ++i) {
            for (const TestCar* each : {&truck, &trailer}) {
                const Vec3 arm = at - each->body.center_of_mass;
                k[i] += ways[i] * (1.0 / each->setup.mass) + each->turned_by(arm.cross(ways[i])).cross(arm);
            }
        }
        const double det = k[0].dot(k[1].cross(k[2]));
        const Vec3 push{-off.dot(k[1].cross(k[2])) / det, -k[0].dot(off.cross(k[2])) / det, -k[0].dot(k[1].cross(off)) / det};
        double way = 1.0;
        for (TestCar* each : {&truck, &trailer}) {
            each->body.linear_velocity += push * (way / each->setup.mass);
            each->body.angular_velocity += each->turned_by((at - each->body.center_of_mass).cross(push * way));
            each->move(kStep);
            way = -1.0;
        }
        truck.chassis.set_input(input);
        if (truck.track) {
            raise = move_ramp(raise, ramp_raise_wanted(*truck.track, trailer.body.pose), kStep);
        }
    }
};

// One car's wheels on the track or the trailer, whichever holds it higher.
int stand(TestCar& car, TestRig& rig) {
    car.find_ground();
    int on = 0;
    std::array<bool, vehicle::kWheelCount> aboard{};
    const TrailerState deck = rig.state().trailer;
    for (int i = 0; i < vehicle::kWheelCount; ++i) {
        WheelHit& hit = car.hits[static_cast<std::size_t>(i)];
        const WheelHit up = land_on_trailer(car.chassis, i, car.body.pose, deck);
        if (up.hit && (!hit.hit || up.compression > hit.compression)) {
            hit = up;
            aboard[static_cast<std::size_t>(i)] = true;
            ++on;
        }
    }
    // Only what stands on the trailer weighs on it.
    const ChassisForces did = car.wheels(kStep);
    for (std::size_t i = 0; i < aboard.size(); ++i) {
        if (did.wheels[i].active && aboard[i]) {
            rig.trailer.push(-did.wheels[i].force, did.wheels[i].point);
        }
    }
    car.speed_up(kStep);
    car.move(kStep);
    return on;
}

void test_parked() {
    TestRig rig(nullptr, 0.0);
    vehicle::DriverInput hold;
    hold.handbrake = true;
    TestCar car(BodyStyle::Sedan, 1);
    Pose at = rig.trailer.body.pose;
    at.origin += {0.0, 0.85, 2.6};
    car.place(at);
    int on = 0;
    vehicle::DriverInput brake;
    brake.brake = 1.0;
    for (int i = 0; i < 480; ++i) {
        on = stand(car, rig);
        rig.tick(hold);
        car.chassis.set_input(brake);
    }
    const Vec3 local = rig.trailer.body.pose.to_local(car.body.pose.origin);
    const double toe = rig.trailer.body.pose.to_world({0.0, trailer::kDeckTop - trailer::kRampDrop, trailer::kTail}).y;
    std::printf("parked: hitch %.3f m apart, car %.2f m along the deck and %.2f m above it, ramp's toe %.2f m up\n",
                rig.gap().length(), local.z, local.y, toe);
    check(rig.gap().length() < 0.05 && hitch_angle(rig.truck.body.pose, rig.trailer.body.pose) < 3.0, "the rig doesn't stand hitched and straight");
    for (const WheelHit& hit : rig.trailer.chassis.hits()) {
        check(hit.hit, "a trailer wheel hangs in the air");
    }
    check(on == 4 && carries(rig.trailer.body.pose, car.body.pose.origin, on) && std::abs(local.z - 2.6) < 0.3, "a parked car doesn't stay on the deck");
    check(toe > 0.02, "a loaded trailer's ramp drags on the ground");
    check(car.chassis.sim().telemetry().gear >= 0, "braking on the deck selects reverse");

    // A player's car stays as well for as long as they hold the brake, backs
    // up when they press it again, and pulls away forwards after that.
    car.chassis.backs_up_aboard = true;
    const auto drive = [&](double throttle, double braked, double seconds) {
        const double from = rig.trailer.body.pose.to_local(car.body.pose.origin).z;
        vehicle::DriverInput keys;
        keys.throttle = throttle;
        keys.brake = braked;
        for (int i = 0; i < static_cast<int>(seconds * 120.0); ++i) {
            stand(car, rig);
            rig.tick(hold);
            car.control(keys, kStep);
        }
        return rig.trailer.body.pose.to_local(car.body.pose.origin).z - from;
    };
    // Somebody up against it takes its footing away, but not with a foot down.
    const auto grip = [&](double throttle, double braked, double alone) {
        vehicle::DriverInput keys;
        keys.throttle = throttle;
        keys.brake = braked;
        Chassis tyres = car.chassis;
        tyres.set_input(keys);
        tyres.left_alone_for = alone;
        return land_on_trailer(tyres, 0, car.body.pose, rig.state().trailer).ground.grip.mu;
    };
    const double steel = grip(0.0, 1.0, 60.0);
    check(grip(0.0, 1.0, 0.0) < steel * 0.5 && grip(0.0, 1.0, 5.0) == steel && grip(1.0, 0.0, 0.0) > steel, "nobody can shove anybody on the deck");
    Pose beside = car.body.pose;
    beside.origin += beside.back * (car.setup.lower.size.z + 0.02);
    check(touching(car.body.pose, beside), "nose to tail isn't touching");
    SeenCar behind{beside, {}};
    behind.shove = 5000.0;
    check(shoved(car.body.pose, behind).force.dot(car.body.pose.right) > 4900.0, "a shove doesn't reach the car ahead");
    check(shoved(beside, {car.body.pose, {}, -1, true, true, 5000.0}).force.length() == 0.0, "a car shoves the one behind it");
    beside.origin += beside.back * 0.5;
    behind.pose = beside;
    check(!touching(car.body.pose, beside) && shoved(car.body.pose, behind).force.length() == 0.0, "half a metre apart is touching");

    const double held = drive(0.0, 1.0, 2.0);
    drive(0.0, 0.0, 0.3);
    const double back = drive(0.0, 1.0, 1.5);
    drive(1.0, 0.0, 1.0);
    const double ahead = drive(0.6, 0.0, 0.6);
    const double stopped = drive(0.0, 1.0, 1.5);
    std::printf("a player on the deck: %.2f m while braking, %.2f m back, %.2f m ahead, %.2f m to stop\n", held, back, -ahead, -stopped);
    check(std::abs(held) < 0.1, "a player's car doesn't stay when it brakes");
    check(back > 0.8, "a player can't back up on the deck");
    check(ahead < -0.8, "a player can't drive forward again");
    check(std::abs(stopped) < 3.0 && car.chassis.sim().telemetry().gear > 0 && std::abs(car.chassis.ground_speed()) < 0.1, "braking from a roll backs it up");
}

// Two cars up against each other on the deck, both on the brake, all the way
// round and round. Leaning on somebody isn't pushing them, whatever the truck
// and the weather do.
void test_rides(vehicle::Paving paving, const char* name, bool raining) {
    double aside = 0.0, corner = 0.0;
    for (int seed = 1; seed <= 4; ++seed) {
        OvalTrack track;
        track.paving = paving;
        track.raining = raining;
        TestRig rig(&track, kTruckStart);
        TruckDriver driver(track, static_cast<std::uint32_t>(seed * 7717));
        std::vector<TestCar> cars;
        std::vector<SeenCar> seen(2);
        for (std::size_t i = 0; i < 2; ++i) {
            TestCar& car = cars.emplace_back(seed % 2 ? BodyStyle::Muscle : static_cast<BodyStyle>(i), 1);
            car.on_track(track, rig.truck.ruts);
            Pose at = rig.trailer.body.pose;
            at.origin += at.up * 0.85 + at.back * (i * 5.43 - 2.7);
            car.place(at);
            seen[i] = {at, {}, static_cast<int>(i), true, true};
        }
        for (int step = 0; step < 120 * 45; ++step) {
            for (std::size_t i = 0; i < 2; ++i) {
                TestCar& car = cars[i];
                car.chassis.left_alone_for = jostles(car.body.pose, car.body.linear_velocity, seen[1 - i]) ? 0.0 : car.chassis.left_alone_for + kStep;
                stand(car, rig);
                vehicle::DriverInput brake;
                brake.brake = 1.0;
                car.control(brake, kStep);
                seen[i].pose = car.body.pose;
                seen[i].velocity = car.body.linear_velocity;
                aside = std::max(aside, std::abs(rig.trailer.body.pose.to_local(car.body.pose.origin).x));
            }
            rig.tick(driver.update(track, rig.truck.chassis, rig.state(), kStep));
            corner = std::max(corner, std::abs(rig.trailer.body.angular_velocity.y) * rig.trailer.body.linear_velocity.length() / kGravity);
        }
    }
    std::printf("%-8s two riders, bumper to bumper: %.2f m to the side at most, in turns of up to %.2f g\n", name, aside, corner);
    check(aside < 0.3, std::string("riding on ") + name + ": they slide off the deck in the turns");
}

// Somebody breaks down: back in just ahead of the truck, with all the way round
// to go, and the round never ends for want of a car that runs.
void test_breakdowns() {
    const OvalTrack track;
    RigState rig;
    const double lap = track.lap_length();
    const auto drive = [&](double along) {
        const RigPoses at = rig_poses(track, along, 0.0, 0.0);
        rig.truck.pose = at.truck;
        rig.trailer.body.pose = at.trailer;
    };
    std::vector<SeenCar> cars(2);
    for (int i = 0; i < 2; ++i) {
        cars[static_cast<std::size_t>(i)] = {track.pose_at(10.0 + 8.0 * i, 0.0), {}, i};
    }
    drive(kTruckStart);
    HillRound round;
    round.start(track, rig, cars);
    double truck = kTruckStart;
    for (int i = 0; i < 700; ++i) {  // a lap and some, one car keeping up
        drive(truck += 1.0);
        cars[1].pose = track.pose_at(truck - 30.0, 0.0);
        round.update(track, rig, cars);
    }
    check(round.lapped(0) && !round.lapped(1), "a parked car isn't lapped, or one that keeps up is");
    for (SeenCar& car : cars) {
        car.alive = false;
    }
    round.update(track, rig, cars);
    check(!round.finished(), "the round ends when everybody's broken down for a moment");
    const TrackCoords back = back_in_slot(track, rig, {cars[1]});
    const double nose = track.coords(rig.truck.pose.to_world(kTruckNose)).along;
    const double ahead = std::fmod(back.along - nose + lap, lap);
    std::printf("a car that broke down is back %.0f m ahead of the truck\n", ahead);
    check(ahead > 20.0 && ahead < 60.0, "it isn't back just ahead of the truck");
    // Everybody at once, one after the other.
    std::vector<SeenCar> all;
    for (int i = 0; i < 8; ++i) {
        const TrackCoords slot = back_in_slot(track, rig, all);
        SeenCar next;
        next.pose = track.pose_at(slot.along, slot.lateral);
        const double on = std::fmod(slot.along - nose + lap, lap);
        check(on > 20.0 && on < 70.0 && std::abs(slot.lateral) < 7.0, "one of many isn't back just ahead of the truck");
        for (const SeenCar& other : all) {
            check((other.pose.origin - next.pose.origin).length() > 4.9, "two that broke down are back in the same place");
        }
        all.push_back(next);
    }
    cars[0].pose = track.pose_at(back.along, back.lateral);
    cars[0].alive = true;
    round.back_in(track, 0, back.along);
    round.update(track, rig, cars);
    check(!round.lapped(0), "a car that's back in starts a lap down");
    // Lets the truck past: that's a lap down, so waiting for the ramp is no good.
    HillRound waits = round;
    double on = truck;
    for (int i = 0; i < 80; ++i) {
        drive(on += 1.0);
        waits.update(track, rig, cars);
    }
    check(waits.lapped(0), "waiting for the trailer to come by counts");
    // Goes all the way round instead, and rides.
    double here = back.along;
    for (int i = 0; i < 3000 && !round.finished(); ++i) {
        drive(truck += 0.5);
        const double gap = std::fmod(std::fmod(truck - 10.0 - here, lap) + lap, lap);
        cars[0].aboard = cars[0].aboard || gap < 2.0;
        here = cars[0].aboard ? truck - 10.0 : here + 1.0;
        cars[0].pose = track.pose_at(here, 0.0);
        round.update(track, rig, cars);
    }
    check(round.finished() && round.winner() == 0, "a car that's back in can't win any more");
}

void test_tows(vehicle::Paving paving, const char* name, bool raining = false) {
    OvalTrack track;
    track.paving = paving;
    track.raining = raining;
    double worst_fold = 0.0, strayed = 0.0, apart = 0.0, slowest = 99.0;
    int resets = 0;
    constexpr int kTrucks = 4;
    for (int seed = 1; seed <= kTrucks; ++seed) {
        TestRig rig(&track, kTruckStart);
        TruckDriver driver(track, static_cast<std::uint32_t>(seed * 7717));
        double driven = 0.0;
        double from = track.coords(rig.truck.body.pose.origin).along;
        for (int i = 0; i < 120 * 90; ++i) {
            rig.tick(driver.update(track, rig.truck.chassis, rig.state(), kStep));
            const TrackCoords at = track.coords(rig.truck.body.pose.origin);
            driven += std::remainder(at.along - from, track.lap_length());
            from = at.along;
            worst_fold = std::max(worst_fold, hitch_angle(rig.truck.body.pose, rig.trailer.body.pose));
            strayed = std::max({strayed, std::abs(at.lateral), std::abs(track.coords(rig.trailer.body.pose.to_world({0.0, 0.0, trailer::kTail})).lateral)});
            apart = std::max(apart, rig.gap().length());
            if (driver.needs_reset()) {
                ++resets;
                driver.was_reset();
                rig.put(rig_poses(track, at.along, 0.0, 0.15));
            }
        }
        slowest = std::min(slowest, driven / 90.0);
    }
    std::printf("%-8s %d trucks: slowest %.1f m/s, %.0f deg at the hitch, %.1f m off the centreline, hitch %.3f m apart at most, reset %d times\n",
                name, kTrucks, slowest, worst_fold, strayed, apart, resets);
    const std::string who = std::string("towing on ") + name;
    check(resets == 0 && worst_fold < 45.0, who + ": the rig folds up");
    check(slowest > 5.0, who + ": the truck crawls");
    check(strayed < track.track_width * 0.5 - 0.5, who + ": into the wall");
    check(apart < 0.15, who + ": the hitch comes apart");
}

struct Mishaps {
    int resets = 0, stuck = 0;
};

Mishaps test_round(vehicle::Paving paving, const char* name, double rough, std::uint32_t truck, bool raining) {
    OvalTrack track;
    track.paving = paving;
    track.raining = raining;
    constexpr int kCars = 4;
    TestRig rig(&track, kTruckStart);
    TruckDriver driver(track, truck);
    std::vector<TestCar> cars;
    std::vector<HillDriver> bots(kCars);
    std::vector<SeenCar> seen(kCars);
    for (int i = 0; i < kCars; ++i) {
        const std::size_t n = static_cast<std::size_t>(i);
        TestCar& car = cars.emplace_back(static_cast<BodyStyle>(i), 1);
        car.on_track(track, rig.truck.ruts);
        const TrackCoords slot = hill_slot(track, i, kCars);
        Pose at = track.pose_at(slot.along, slot.lateral);
        at.origin += at.up * 0.72;
        car.place(at);
        seen[n] = {at, {}, i};
        bots[n].aggression = 0.2 + 0.25 * i;
        bots[n].rough = rough;
        bots[n].side = i % 2 ? 1.0 : -1.0;
        bots[n].favourite_lane = -4.0 + 2.0 * i;
    }
    HillRound round;
    round.start(track, rig.state(), seen);
    // Into the walls, each other and the rig.
    Crashes crashes(track);
    for (const TestCar& car : cars) {
        crashes.bodies.push_back(CrashBody::car(car.setup));
    }
    crashes.bodies.push_back(CrashBody::solid(rig.truck.setup, truck_boxes(rig.truck.setup)));
    crashes.bodies.push_back(CrashBody::solid(rig.trailer.setup, trailer_boxes()));
    crashes.bodies.back().drives = false;
    for (int i = 0; i < kCars; ++i) {
        check(!round.lapped(i), "someone starts a lap down");
    }
    const auto body = [&](std::size_t i) -> TestCar& { return i < cars.size() ? cars[i] : i == cars.size() ? rig.truck : rig.trailer; };
    double boarded = 0.0, time = 0.0;
    int resets = 0, stuck = 0, boardings = 0;
    std::vector<SeenCar> others;
    for (; time < 480.0 && !round.finished(); time += kStep) {
        const RigState state = rig.state();
        for (std::size_t i = 0; i < crashes.bodies.size(); ++i) {
            crashes.bodies[i].state = body(i).body;
            crashes.bodies[i].there = true;
        }
        crashes.step(kStep);
        for (std::size_t i = 0; i < crashes.bodies.size(); ++i) {
            body(i).force += crashes.bodies[i].force;
            body(i).torque += crashes.bodies[i].torque;
        }
        for (int i = 0; i < kCars; ++i) {
            const std::size_t n = static_cast<std::size_t>(i);
            TestCar& car = cars[n];
            car.chassis.sim().set_modifiers(crashes.bodies[n].shaken.on({}));
            const int on = stand(car, rig);
            const bool aboard = carries(state.trailer.body.pose, car.body.pose.origin, on);
            boardings += aboard && !seen[n].aboard ? 1 : 0;
            boarded = aboard && boarded == 0.0 ? time : boarded;
            seen[n] = {car.body.pose, car.body.linear_velocity, i, true, aboard, aboard ? shove_of(car.chassis, car.setup.mass) : 0.0, aboard && car.chassis.foot_down()};
            others = seen;
            others.erase(others.begin() + i);
            const int threat = round.threat_to(i);
            const HillCue cue{round.lapped(i), threat >= 0 ? round.hold(threat) : 0.0, threat};
            const vehicle::DriverInput input = bots[n].update(track, car.chassis, car.body, others, state, aboard, cue, kStep);
            if (bots[n].direct()) {
                car.chassis.set_input(input);
            } else {
                car.control(input, kStep);
            }
            if (bots[n].stuck()) {
                ++stuck;
                const double along = clear_of_rig(track, track.coords(car.body.pose.origin).along, state);
                Pose at = track.pose_at(along, clearest_lane(track, along, others));
                at.origin += at.up * 0.72;
                car.place(at);
                bots[n].was_reset();
            }
        }
        rig.tick(driver.update(track, rig.truck.chassis, state, kStep));
        if (driver.needs_reset()) {
            ++resets;
            driver.was_reset();
            rig.put(rig_poses(track, track.coords(rig.truck.body.pose.origin).along, 0.0, 0.15));
        }
        round.update(track, rig.state(), seen);
        if (talk && std::fmod(time, 5.0) < kStep) {
            std::printf("%5.0f s truck %.1f m/s fold %.0f", time, state.truck_speed, hitch_angle(state.truck.pose, state.trailer.body.pose));
            for (int i = 0; i < kCars; ++i) {
                const Vec3 l = state.trailer.body.pose.to_local(seen[static_cast<std::size_t>(i)].pose.origin);
                std::printf(" | %s %.1f,%.1f %.0f%%%s", bots[static_cast<std::size_t>(i)].state(), l.x, l.z, round.hold(i) * 100.0, round.lapped(i) ? " lapped" : "");
            }
            std::printf("\n");
        }
    }
    std::printf("%-8s round: first aboard after %.0f s, %d boardings, car %d won after %.0f s; rig reset %d times, bots stuck %d times\n",
                name, boarded, boardings, round.winner(), time, resets, stuck);
    const std::string who = std::string("round on ") + name;
    check(boarded > 0.0 && boarded < 240.0, who + ": nobody gets onto the trailer");
    check(round.finished() && round.winner() >= 0, who + ": nobody wins");
    return {resets, stuck};
}

// One round says little, as the smallest difference has it go another way, so
// this goes by several with different trucks. Measured over 12 rounds each:
// up to 0.2 bots stuck a round and 0.4 resets.
void test_rounds(vehicle::Paving paving, const char* name, double rough = 0.0, bool raining = false) {
    constexpr int kRounds = 12;
    Mishaps all;
    for (int i = 1; i <= kRounds; ++i) {
        const Mishaps one = test_round(paving, name, rough, static_cast<std::uint32_t>(i * 7717), raining);
        all.resets += one.resets;
        all.stuck += one.stuck;
    }
    check(all.resets <= kRounds, std::string(name) + " rounds: the rig keeps folding up");
    check(all.stuck <= kRounds, std::string(name) + " rounds: bots get stuck");
}

}  // namespace

int main(int argc, char**) {
    talk = argc > 1;  // any argument: how the rounds go, every 5 s
    test_parked();
    test_breakdowns();
    test_rides(vehicle::Paving::Clay, "clay", false);
    test_rides(vehicle::Paving::Clay, "wet clay", true);
    test_rides(vehicle::Paving::Asphalt, "wet asph", true);
    test_tows(vehicle::Paving::Clay, "clay");
    test_tows(vehicle::Paving::Asphalt, "asphalt");
    test_tows(vehicle::Paving::Snow, "snow");
    test_tows(vehicle::Paving::Clay, "wet clay", true);
    test_tows(vehicle::Paving::Asphalt, "wet asph", true);
    test_rounds(vehicle::Paving::Clay, "clay");
    test_rounds(vehicle::Paving::Asphalt, "asphalt");
    test_rounds(vehicle::Paving::Snow, "snow");
    test_rounds(vehicle::Paving::Clay, "wet clay", 0.0, true);
    test_rounds(vehicle::Paving::Asphalt, "wet asph", 0.0, true);
    test_rounds(vehicle::Paving::Clay, "rough", 0.7);
    test_rounds(vehicle::Paving::Clay, "mean", 1.0);
    std::printf(failures == 0 ? "all hill checks passed\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
