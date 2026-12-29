// SPDX-License-Identifier: GPL-3.0-or-later
// Crashes: metal that folds over a moment, both sides pushed alike, every wall
// where it's drawn, and what it all does to a car.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "dh/port/crash.hpp"
#include "dh/port/debris.hpp"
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

// Somewhere on the derby's level ground, or any other track.
struct Scene {
    OvalTrack track;
    std::vector<TestCar> cars;
    CrashTest crashes;

    explicit Scene(const OvalTrack& on) : track(on), crashes(track) {}
    TestCar& add(BodyStyle style, const Pose& at, double speed) {
        TestCar& car = cars.emplace_back(style, 1);
        car.on_track(track);
        Pose place = at;
        place.origin += at.up * 0.72;
        car.place(place);
        car.body.linear_velocity = at.back * -speed;
        crashes.add(car.setup);
        return car;
    }
    void step(const vehicle::DriverInput& input = {}, std::size_t who = 0) {
        for (TestCar& car : cars) {
            car.find_ground();
            car.wheels(kStep);
        }
        crashes.press(cars, kStep);
        for (std::size_t i = 0; i < cars.size(); ++i) {
            cars[i].speed_up(kStep);
            cars[i].move(kStep);
            cars[i].control(i == who ? input : vehicle::DriverInput{}, kStep);
        }
    }
    Crumple& metal(std::size_t i) { return crashes.all.bodies[i].metal; }
};

Pose facing(const Vec3& at, const Vec3& ahead) {
    Pose pose;
    pose.origin = at;
    pose.back = -ahead.normalized();
    pose.up = {0.0, 1.0, 0.0};
    pose.right = pose.up.cross(pose.back).normalized();
    pose.up = pose.back.cross(pose.right);
    return pose;
}

void test_metal() {
    Crumple metal;
    check(metal.press(2, 0.01, 0.0) > 0.0 && metal.dent(2) == 0.0, "a gentle push dents it");
    metal.press(2, 0.4, 5.0);
    check(metal.press(2, 0.3, 0.0) == 0.0 && metal.press(2, 0.4, 0.0) > 0.0, "it doesn't stay where it was pushed");
    metal.reset();
    check(metal.press(2, 0.4, 5.0, false) > 0.0 && metal.dent(2) == 0.0, "what mayn't yield does");
    check(metal.press(0, std::numeric_limits<double>::quiet_NaN(), 1.0) == 0.0, "nonsense pushes");
    metal.ensure_crushed(Crumple::kRear, 0.5);
    metal.ensure_crushed(Crumple::kRear, 0.1);
    metal.ensure_crushed(9, 1.0);
    check(std::abs(metal.crushed(Crumple::kRear) - 0.5) < 1e-9 && metal.crushed(Crumple::kFront) == 0.0, "crushed by as much as it's told");
    const double before = enter_outline(Crumple(), 0.0, 4.0, 0.0, 1.0).fraction, after = enter_outline(metal, 0.0, 4.0, 0.0, 1.0).fraction;
    check(std::abs(after - before - 0.28 / 3.0) < 1e-9, "a dent isn't a dent in its outline");
    const OutlineHit side = enter_outline(Crumple(), 3.0, 0.5, 0.0, 0.5);
    check(side.hit && side.face == Crumple::kRight && std::abs(side.fraction - 2.0 / 3.0) < 1e-9, "the wrong side");
    check(!enter_outline(Crumple(), 0.0, 0.0, 3.0, 0.0).hit && !enter_outline(Crumple(), 3.0, 3.0, 3.0, -3.0).hit, "a line that starts inside or misses");
}

// Straight into the arena's wall: how long it takes, how hard and how deep.
void test_wall() {
    double last = 0.0;
    for (const double speed : {3.0, 6.0, 10.0, 14.0}) {
        Scene scene(OvalTrack::derby_arena());
        const double half = scene.track.track_width * 0.5;
        const Vec3 out = scene.track.pose_at(5.0).right, wall = scene.track.point_at(5.0, half);
        TestCar& car = scene.add(BodyStyle::Sedan, facing(wall - out * 3.2, out), speed);
        double hit = 0.0, peak = 0.0, closest = 9.0, back = 0.0;
        for (int i = 0; i < 90; ++i) {
            const Vec3 before = car.body.linear_velocity;
            scene.step();
            const double stop = (car.body.linear_velocity - before).length() / kStep / kGravity;
            hit += stop > 3.0 ? kStep : 0.0;
            peak = std::max(peak, stop);
            closest = std::min(closest, (wall - car.body.pose.origin).dot(out));
            back = std::max(back, -car.body.linear_velocity.dot(out));
        }
        const double dent = scene.metal(0).dent(2);
        std::printf("into a wall at %4.1f m/s: over %3.0f ms, %2.0f g at most, nose %.2f m shorter, comes back at %.2f m/s\n", speed, hit * 1000.0, peak, dent, back);
        check(dent > last && closest > 2.7 - 0.6, "a harder crash doesn't crush more, or goes right through");
        check(speed < 6.0 || (hit > 0.045 && hit < 0.15 && peak < 60.0), "the wall stops it dead");
        check(back < std::max(speed * 0.12, 1.0), "it bounces off");
        check(scene.metal(0).crushed(Crumple::kRear) == 0.0, "the tail suffers for the nose");
        last = dent;
    }
}

void test_cars() {
    Scene scene(OvalTrack::derby_arena());
    const Vec3 middle = scene.track.point_at(5.0, 0.0), ahead = -scene.track.pose_at(5.0).back;
    scene.cars.reserve(2);
    scene.add(BodyStyle::Sedan, facing(middle - ahead * 3.5, ahead), 9.0);
    scene.add(BodyStyle::Sedan, facing(middle + ahead * 3.5, -ahead), 9.0);
    for (int i = 0; i < 60; ++i) {
        scene.step();
    }
    const double one = scene.metal(0).dent(2), two = scene.metal(1).dent(2);
    std::printf("head on at 9 m/s each: noses %.2f and %.2f m shorter\n", one, two);
    check(one > 0.1 && std::abs(one - two) < 0.03, "one nose is softer than the other");
    check(scene.cars[0].body.linear_velocity.length() < 1.5, "they bounce");

    // Into the side: the one that's hit swings round, both get the same push,
    // and the tail that took it has no grip for a moment.
    Scene side(OvalTrack::derby_arena());
    side.cars.reserve(2);
    const Vec3 right = side.track.pose_at(5.0).right;
    TestCar& still = side.add(BodyStyle::Van, facing(middle, ahead), 0.0);
    TestCar& hits = side.add(BodyStyle::Hatch, facing(middle - ahead * 1.8 - right * 5.0, right), 11.0);
    double worst = 0.0, shaken = 0.0, front = 0.0;
    for (int i = 0; i < 90; ++i) {
        side.step();
        const Vec3 sum = side.crashes.all.bodies[0].force + side.crashes.all.bodies[1].force;
        worst = std::max(worst, sum.length());
        const Shaken& now = side.crashes.all.bodies[0].shaken;
        if (now.rear > shaken) {
            shaken = now.rear;
            front = now.front;
        }
    }
    std::printf("hatch into the van's side at 11 m/s: turns it at %.1f rad/s, %.0f%% shaken at the back, %.0f%% in front\n", still.body.angular_velocity.y, shaken * 100.0, front * 100.0);
    check(worst < 1e-6, "one is pushed harder than the other");
    check(std::abs(still.body.angular_velocity.y) > 0.4 && hits.body.linear_velocity.dot(right) < 6.0, "a car hit in the side just sits there");
    check(shaken > 0.5 && front < shaken * 0.6, "a hit at the back doesn't loosen the back");
    for (int i = 0; i < 120; ++i) {
        side.step();
    }
    check(side.crashes.all.bodies[0].shaken.rear < 0.1, "it never finds its grip again");

    // Leaning on somebody isn't a crash.
    Scene shove(OvalTrack::derby_arena());
    shove.cars.reserve(2);
    shove.add(BodyStyle::Sedan, facing(middle, ahead), 0.0);
    const TestCar& pushed = shove.add(BodyStyle::Sedan, facing(middle + ahead * 5.6, ahead), 0.0);
    for (int i = 0; i < 300; ++i) {
        shove.step({0.6, 0.0, 0.0, false});
    }
    const double far = (pushed.body.pose.origin - middle).dot(ahead) - 5.6;
    std::printf("shoved another %.1f m in 2.5 s, dent %.2f m, %.0f%% shaken\n", far, shove.metal(1).dent(Crumple::nodes_from(Crumple::kRear) + 2), shove.crashes.all.bodies[1].shaken.rear * 100.0);
    check(far > 2.0 && shove.metal(1).crushed(Crumple::kRear) < 0.1 && shove.crashes.all.bodies[1].shaken.rear < 0.2, "a shove is a crash");
}

// Whatever wall there is, a car driven at it is stopped by it, and only there.
void test_all_walls() {
    for (const int which : {0, 1, 2, 3, 4}) {
        const OvalTrack track = which == 0 ? OvalTrack() : which == 1 ? OvalTrack::figure_eight() : which == 2 ? OvalTrack::derby_arena() : which == 3 ? OvalTrack::road_course() : OvalTrack::county_loop();
        const char* name = which == 0 ? "oval" : which == 1 ? "eight" : which == 2 ? "arena" : which == 3 ? "road" : "county loop";
        const double half = track.track_width * 0.5;
        int tried = 0, through = 0, early = 0, late = 0;
        for (const double lateral : {half, -half}) {
            for (const Outline& line : outlines(track, lateral)) {
                for (double s = 1.0; s < line.length(); s += 5.3) {
                    // The road is on the inside of the outer wall and on the outside of the inner.
                    const Pose at = line.at(s);
                    const Vec3 to = lateral > 0.0 ? at.right : -at.right;
                    Scene scene(track);
                    Pose start = facing(at.origin - to * 3.6, to);
                    TestCar& car = scene.add(BodyStyle::Sedan, start, 8.0);
                    double touched = 99.0, closest = 99.0;
                    for (int i = 0; i < 80; ++i) {
                        scene.step();
                        const double gap = (at.origin - car.body.pose.origin).dot(to);
                        touched = scene.crashes.all.bodies[0].force.length() > 1.0 ? std::min(touched, std::max(gap, touched == 99.0 ? gap : 0.0)) : touched;
                        closest = std::min(closest, gap);
                    }
                    ++tried;
                    through += closest < 1.9;
                    early += touched < 99.0 && closest > 2.75;
                    late += closest < 2.2;
                }
            }
        }
        std::printf("%s: %d spots of its walls driven at, %d let one through, %d stopped one too early\n", name, tried, through, early);
        check(tried > 25 && through == 0 && early <= tried / 50 && late <= tried / 25, std::string("walls of the ") + name);
    }
    // And there's none where the eight crosses.
    const OvalTrack eight = OvalTrack::figure_eight();
    for (const double from : {0.0, 0.5}) {
        Scene scene(eight);
        const Pose start = eight.pose_at(from * eight.lap_length() + eight.straight_length * 0.5 - 25.0, 6.0);
        TestCar& car = scene.add(BodyStyle::Sedan, start, 20.0);
        double felt = 0.0;
        for (int i = 0; i < 240; ++i) {
            scene.step({0.5, 0.0, 0.0, false});
            felt = std::max(felt, scene.crashes.all.bodies[0].force.length());
        }
        check(felt == 0.0 && car.chassis.ground_speed() > 15.0, "something stands on the crossing");
    }
}

// The truck and the trailer don't fold, and are pushed as hard as they push.
void test_rig() {
    const OvalTrack track;
    const RigPoses at = rig_poses(track, 60.0, 0.0, 0.0);
    const CarSetup truck = truck_setup(vehicle::Paving::Clay), trailer = trailer_setup();
    const auto drive = [&](const Pose& start, double speed, bool aboard) {
        Crashes crashes(track);
        crashes.bodies = {CrashBody::car(car_setup(BodyStyle::Sedan)), CrashBody::solid(truck, truck_boxes(truck)), CrashBody::solid(trailer, trailer_boxes())};
        crashes.bodies[2].drives = false;
        TestCar car(BodyStyle::Sedan, 1);
        car.place(start);
        car.body.linear_velocity = start.back * -speed;
        const auto still = [](CrashBody& body, const Pose& pose) {
            body.state.pose = pose;
            body.state.center_of_mass = pose.to_world(body.setup.center_of_mass);
            body.there = true;
        };
        still(crashes.bodies[1], at.truck);
        still(crashes.bodies[2], at.trailer);
        double force = 0.0, off = 0.0;
        for (int i = 0; i < 60; ++i) {
            crashes.bodies[0].state = car.body;
            crashes.bodies[0].there = true;
            crashes.step(kStep);
            force = std::max(force, crashes.bodies[0].force.length());
            off = std::max(off, (crashes.bodies[0].force + crashes.bodies[1].force + crashes.bodies[2].force).length());
            car.force = crashes.bodies[0].force;
            car.torque = crashes.bodies[0].torque;
            car.speed_up(kStep);
            car.move(kStep);
        }
        check(off < 1e-6, "the rig isn't pushed as hard as it pushes");
        check(aboard || force > 1.0, "drives through the rig");
        return std::pair{force, car.body.linear_velocity.dot(-start.back)};
    };
    // Into the truck's side and nose, the deck's side, the headboard from the deck.
    const Vec3 right = at.truck.right, ahead = -at.truck.back;
    const auto from = [&](const Vec3& spot, const Vec3& way, double off) { return facing(spot - way * off, way); };
    const auto down = [&](Vec3 spot) {
        spot.y = 0.72 + track.height_at(track.coords(spot).along, track.coords(spot).lateral);
        return spot;
    };
    check(drive(from(down(at.truck.origin), -right, 4.5), 9.0, false).second < 2.0, "through the truck's side");
    check(drive(from(down(at.truck.origin), -ahead, 6.5), 9.0, false).second < 2.0, "through the truck's nose");
    check(drive(from(down(at.trailer.origin), right, 4.8), 9.0, false).second < 2.0, "through the deck");
    check(drive(from(at.trailer.to_world({0.0, 0.8, -3.0}), ahead, 0.6), 5.0, false).second < 1.0, "through the headboard");
    // Beside its nose the headboard isn't in the way, and the deck itself never is.
    check(drive(from(at.trailer.to_world({0.0, 0.8, 1.0}), ahead, 0.0), 2.0, true).first == 0.0, "something's in the way on the deck");
}

void test_feel() {
    Shaken shaken;
    shaken.hit(2.4, 2.0);
    vehicle::HandlingModifiers now = shaken.on({});
    check(now.grip[2] < 0.65 && now.grip[0] > 0.9 && now.grip[2] == now.grip[3], "a hit at the back takes the back's grip");
    shaken.hit(0.0, 100.0);
    now = shaken.on({});
    check(now.grip[0] >= 0.4 - 1e-9 && now.grip[2] >= 0.4 - 1e-9, "a hit takes all the grip there is");
    for (int i = 0; i < 120; ++i) {
        shaken.settle(kStep);
    }
    check(shaken.on({}).grip[2] == 1.0, "it doesn't come back");

    // One crash is one hit, from its first moment, whatever the metal takes.
    const Vec3 nose{0.0, 0.0, -2.7}, back{0.0, 0.0, 1.0};
    std::vector<std::pair<int, double>> hurt;
    const auto run = [&](std::vector<double> pushes, double expected, bool core, double frame) {
        Wreck wreck(car_setup(BodyStyle::Sedan), BodyStyle::Sedan, 3);
        hurt.clear();
        for (int i = 0; i < 60; ++i) {
            if (i < static_cast<int>(pushes.size())) {
                wreck.crash(7, nose, back, pushes[static_cast<std::size_t>(i)], i == 0 ? expected : 0.0);
                if (core && i == 3) {
                    wreck.touch(7, nose, back, 5000.0);
                }
            }
            wreck.step(frame, Pose{}, {}, 0.0, -0.72);
            for (const Impact& impact : wreck.impacts()) {
                hurt.push_back({i, impact.impulse});
                check((impact.point - nose).length() < 1e-9 && impact.push.dot(back) > 0.999, "hurts somewhere else");
            }
        }
    };
    const std::vector<double> crash(8, 2400.0);
    for (const double frame : {1.0 / 120.0, 1.0 / 60.0, 1.0 / 25.0}) {
        run(crash, 20000.0, false, frame);
        check(hurt.size() == 1 && hurt[0].first == 0 && hurt[0].second == 20000.0, "a crash isn't one hit at once");
    }
    run(crash, 20000.0, true, kStep);
    check(hurt.size() == 2 && std::abs(hurt[1].second - 4200.0) < 1e-6, "one that turns out harder doesn't cost the rest");
    run({100.0, 100.0, 100.0}, 500.0, false, kStep);
    check(hurt.empty(), "a nudge hurts");
}

// Two sedans head on that only catch each other by `overlap` metres of their
// corners: how much of its speed the first one keeps, and what it's told to
// expect against what comes.
struct Clip {
    double kept = 0.0, expected = 0.0, came = 0.0;
};
Clip clip(double speed, double overlap) {
    Scene scene(OvalTrack::derby_arena());
    scene.cars.reserve(2);
    const Vec3 middle = scene.track.point_at(5.0, 0.0), ahead = -scene.track.pose_at(5.0).back;
    const Vec3 aside = scene.track.pose_at(5.0).right * ((kLowerBox.size.x - overlap) * 0.5);
    scene.add(BodyStyle::Sedan, facing(middle - ahead * 2.9 - aside, ahead), speed);
    scene.add(BodyStyle::Sedan, facing(middle + ahead * 2.9 + aside, -ahead), speed);
    Clip out;
    for (int i = 0; i < 90; ++i) {
        scene.step();
        for (const Press& press : scene.crashes.all.bodies[0].presses) {
            out.expected = out.expected == 0.0 ? press.expected : out.expected;
            out.came += press.impulse;
        }
        scene.crashes.all.bodies[0].presses.clear();
    }
    out.kept = scene.cars[0].body.linear_velocity.dot(ahead) / speed;
    return out;
}

void test_corner_clip_narrow_overlap_cars_get_past() {
    const Clip narrow = clip(9.0, 0.1), wide = clip(9.0, 1.0);
    std::printf("head on by 0.1 m of a corner at 9 m/s each: keeps %.0f%% of its speed, %.0f N s expected and %.0f felt; by 1 m: %.0f%%\n", narrow.kept * 100.0, narrow.expected, narrow.came, wide.kept * 100.0);
    check(narrow.kept > 0.5, "ten centimetres of a corner stop two cars dead");
    check(wide.kept < 0.1, "two cars half in each other's way get past");
}

void test_corner_clip_wider_overlap_costs_more_speed() {
    double last = 1.0;
    for (const double overlap : {0.05, 0.1, 0.2, 0.3}) {
        const double kept = clip(16.0, overlap).kept;
        check(kept < last, "a deeper clip costs less");
        last = kept;
    }
}

void test_corner_clip_narrow_overlap_expects_what_comes() {
    for (const double speed : {9.0, 16.0}) {
        const Clip it = clip(speed, 0.2);
        check(it.expected > it.came * 0.6 && it.expected < it.came * 1.6, "a clip is counted as a crash it wasn't");
    }
}

void test_corner_beside_truck_clear_of_it_feels_nothing() {
    const CarSetup sedan = car_setup(BodyStyle::Sedan), truck = truck_setup(vehicle::Paving::Clay);
    const double clear = 0.05;
    for (const double side : {-1.0, 1.0}) {
        // Its nose level with the truck's tail, going by.
        for (double along = 6.0; along > -6.0; along -= 0.1) {
            Crashes crashes{OvalTrack()};
            crashes.bodies = {CrashBody::car(sedan), CrashBody::solid(truck, truck_boxes(truck))};
            crashes.bodies[0].state.pose.origin = {side * ((sedan.lower.size.x + truck.lower.size.x) * 0.5 + clear), 0.0, along};
            crashes.bodies[0].state.linear_velocity = {0.0, 0.0, -10.0};
            crashes.bodies[0].there = crashes.bodies[1].there = true;
            crashes.step(kStep);
            check(crashes.bodies[0].force.length() == 0.0, "touches a truck that's 5 cm away");
        }
    }
}

void test_debris_driven_into_flies_ahead() {
    const CarSetup car = car_setup(BodyStyle::Sedan);
    const Pose pose;
    for (const double speed : {5.0, 15.0, 45.0}) {
        for (const double dt : {1.0 / 120.0, 1.0 / 30.0}) {
            // Somewhere in the last frame's way.
            const Vec3 piece{0.6, -0.6, -2.85 + speed * dt * 0.5};
            const Kick kick = kicked(car, pose, {0.0, 0.0, -speed}, piece, {}, dt);
            check(kick.hit && kick.velocity.z < -speed, "a car drives over a piece");
            check(kick.velocity.x > 0.0 && kick.velocity.y > 0.0 && kick.velocity.y <= 3.0, "it stays in the way, or goes into orbit");
        }
    }
}

void test_debris_out_of_the_way_is_left_alone() {
    const CarSetup car = car_setup(BodyStyle::Sedan);
    const Vec3 going{0.0, 0.0, -15.0};
    check(!kicked(car, Pose{}, going, {0.0, 0.0, -2.0}, going, kStep).hit, "a car kicks the bumper that just came off it");
    check(!kicked(car, Pose{}, going, {1.4, -0.6, -2.8}, {}, kStep).hit, "kicks what lies beside its way");
    check(!kicked(car, Pose{}, going, {0.0, 1.5, -2.8}, {}, kStep).hit, "kicks what flies over it");
    check(!kicked(car, Pose{}, going, {0.0, -0.6, -2.8}, {0.0, 0.0, -20.0}, kStep).hit, "kicks what's faster");
}

}  // namespace

int main() {
    test_metal();
    test_wall();
    test_cars();
    test_all_walls();
    test_rig();
    test_feel();
    test_corner_clip_narrow_overlap_cars_get_past();
    test_corner_clip_wider_overlap_costs_more_speed();
    test_corner_clip_narrow_overlap_expects_what_comes();
    test_corner_beside_truck_clear_of_it_feels_nothing();
    test_debris_driven_into_flies_ahead();
    test_debris_out_of_the_way_is_left_alone();
    std::printf(failures == 0 ? "all crash checks passed\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
