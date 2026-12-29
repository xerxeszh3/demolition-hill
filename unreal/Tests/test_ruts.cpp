// SPDX-License-Identifier: GPL-3.0-or-later
// The ground gives way: how deep, what that does to whoever drives there, and
// that everybody in an online game drives on the same.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "test_body.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/ruts.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {
constexpr double kStep = 1.0 / 120.0;
constexpr double kQuarter = 4600.0;  // N
int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}
template <class... T>
std::string text(const char* how, T... of) {
    char line[240];
    std::snprintf(line, sizeof line, how, of...);
    return line;
}

const char* name_of(vehicle::Paving paving) { return paving == vehicle::Paving::Clay ? "clay" : paving == vehicle::Paving::Snow ? "snow" : "asphalt"; }
OvalTrack oval(vehicle::Paving paving, bool raining = false) {
    OvalTrack track;
    track.paving = paving;
    track.raining = raining;
    return track;
}

// Whoever takes the same line from `from` to `to` along the lap, so often.
void roll_along(Ruts& ruts, double lateral, double from, double to, int passes, double load = kQuarter, double slide = 0.0, double each = 0.1) {
    for (int pass = 0; pass < passes; ++pass) {
        for (double along = from; along < to; along += each) {
            ruts.press({along, lateral}, 0.0, 1.0, each, load, slide);
        }
    }
}
double mean_depth(const Ruts& ruts, double lateral, double from, double to) {
    double sum = 0.0;
    int spots = 0;
    for (double along = from; along < to; along += 0.25, ++spots) {
        sum += ruts.under({along, lateral}).depth;
    }
    return sum / spots;
}

void test_asphalt_any_load_stays_flat() {
    Ruts ruts(oval(vehicle::Paving::Asphalt));
    roll_along(ruts, 0.0, 10.0, 20.0, 5);
    check(!ruts.any() && ruts.under({15.0, 0.0}).depth == 0.0 && ruts.tell(1).empty(), "asphalt gives way");
}

void test_press_more_passes_go_deeper_but_ever_less() {
    // Arrange: the same line three times as often each time. Loose dirt by the wall.
    const Ruts fresh(oval(vehicle::Paving::Clay));
    double before = mean_depth(fresh, 7.5, 12.0, 28.0), gained = 1.0;
    Ruts ruts = fresh;
    int passes = 0;
    for (const int more : {1, 9, 90, 900}) {
        roll_along(ruts, 7.5, 5.0, 35.0, more);
        passes += more;
        const double now = mean_depth(ruts, 7.5, 12.0, 28.0);
        std::printf("loose dirt after %4d wheels: %.1f cm\n", passes, now * 100.0);
        check(now >= before && now <= give_of(0).most, text("%d wheels leave %.3f m after %.3f", passes, now, before));
        gained = (now - before) / more;
        before = now;
    }
    check(gained < 0.0002, "it never stops sinking");
    check(before > 0.06, "a line everybody takes stays shallow");
}

void test_press_heavier_or_sliding_goes_deeper() {
    const auto after = [](double load, double slide) {
        Ruts ruts(oval(vehicle::Paving::Snow));
        const double before = mean_depth(ruts, 7.0, 12.0, 28.0);
        roll_along(ruts, 7.0, 5.0, 35.0, 4, load, slide);
        return mean_depth(ruts, 7.0, 12.0, 28.0) - before;
    };
    const double light = after(kQuarter * 0.5, 0.0), usual = after(kQuarter, 0.0), heavy = after(kQuarter * 2.0, 0.0), sliding = after(kQuarter, 1.0);
    check(light < usual && usual < heavy && usual < sliding, text("snow: %.3f light, %.3f, %.3f heavy, %.3f sliding", light, usual, heavy, sliding));
}

void test_press_heaps_no_more_than_it_digs() {
    Ruts ruts(oval(vehicle::Paving::Clay));
    const auto total = [&](bool up) {
        double sum = 0.0;
        for (int row = 0; row < ruts.rows(); ++row) {
            for (int column = 0; column < ruts.columns(); ++column) {
                const double depth = ruts.depth(row, column);
                sum += up ? std::max(-depth, 0.0) : std::max(depth, 0.0);
            }
        }
        return sum;
    };
    const double dug = total(false);
    roll_along(ruts, 7.5, 5.0, 35.0, 20);
    const double heap = total(true), hole = total(false) - dug;
    check(heap > 0.05 * hole && heap < hole, text("%.2f heaped up out of %.2f", heap, hole));
}

void test_press_steps_of_any_length_leave_the_same() {
    double depths[2];
    int n = 0;
    for (const double each : {0.05, 0.25}) {
        Ruts ruts(oval(vehicle::Paving::Clay));
        roll_along(ruts, 7.5, 5.0, 35.0, 10, kQuarter, 0.0, each);
        depths[n++] = mean_depth(ruts, 7.5, 12.0, 28.0);
    }
    check(std::abs(depths[0] - depths[1]) < 0.002, text("%.4f m in short steps, %.4f in long ones", depths[0], depths[1]));
}

TestCar parked(const OvalTrack& track, Ruts* ruts, double along, double lateral, BodyStyle style = BodyStyle::Sedan) {
    TestCar car(style, 1);
    car.on_track(track, std::shared_ptr<Ruts>(std::shared_ptr<Ruts>(), ruts));  // the caller's
    Pose at = track.pose_at(along, lateral);
    at.origin += at.up * 0.72;
    car.place(at);
    return car;
}

// Two grooves a car's track apart lead it along: rolling free a bit beside them it ends up nearer than it began.
void test_car_beside_a_groove_is_drawn_into_it() {
    for (const double side : {-1.0, 1.0}) {
        OvalTrack track = oval(vehicle::Paving::Snow);
        track.straight_length = 100.0;
        track.bank_angle = 0.0;
        double ends[2];
        for (const bool grooves : {false, true}) {
            Ruts ruts(track);
            TestCar car(BodyStyle::Sedan, 1);
            const double half = car.setup.params.track_width * 0.5;
            if (grooves) {
                for (const double wheel : {-half, half}) {
                    roll_along(ruts, 6.6 + wheel, 0.0, 95.0, 60);
                }
            }
            Ruts flat;
            car = parked(track, grooves ? &ruts : &flat, 5.0, 6.6 + side * 0.10);
            car.body.linear_velocity = car.body.pose.back * -12.0;
            for (int i = 0; i < 480; ++i) {
                car.tick({}, kStep);
            }
            ends[grooves ? 1 : 0] = side * (track.coords(car.body.pose.origin).lateral - 6.6);
        }
        std::printf("10 cm beside a groove, 4 s later: %.1f cm; on the flat %.1f\n", ends[1] * 100.0, ends[0] * 100.0);
        check(ends[1] < 0.07 && ends[1] > -0.12 && ends[1] < ends[0] - 0.02, text("the groove doesn't lead: %.3f m, %.3f without", ends[1], ends[0]));
    }
}

// Parked with its left wheels in a groove it leans that way by as much as they're
// lower, its springs share the weight out, and every tyre stands on the ground there is.
void test_suspension_one_side_in_a_groove_leans_and_carries_the_weight() {
    OvalTrack track = oval(vehicle::Paving::Snow);
    track.bank_angle = 0.0;
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        Ruts ruts(track);
        const double half = car_setup(static_cast<BodyStyle>(style)).params.track_width * 0.5;
        roll_along(ruts, 6.0 - half, 0.0, 60.0, 400);
        TestCar car = parked(track, &ruts, 30.0, 6.0, static_cast<BodyStyle>(style));
        for (int i = 0; i < 600; ++i) {
            car.tick({}, kStep);
        }
        double weight = 0.0, gap = 0.0;
        for (int w = 0; w < vehicle::kWheelCount; ++w) {
            weight += car.chassis.sim().wheels()[static_cast<std::size_t>(w)].suspension_force;
            const Vec3 center = car.body.pose.to_world(car.chassis.wheel_center(w));
            const TrackCoords at = track.coords(center);
            const double ground = track.point_at(at.along, at.lateral).y - ruts.under(at).depth;
            gap = std::max(gap, std::abs(center.y - car.setup.params.wheel_radius - ground));
        }
        // The left is lower: its own right points up.
        const double lean = car.body.pose.right.y - track.pose_at(30.0, 6.0).right.y;
        const double lower = (ruts.under({30.0, 6.0 - half}).depth - ruts.under({30.0, 6.0 + half}).depth) / (2.0 * half);
        check(lower > 0.02 && lean > lower * 0.8 && lean < lower * 2.0, text("%s leans %.3f where the ground does %.3f", car.setup.name, lean, lower));
        check(std::abs(weight / (car.setup.mass * kGravity) - 1.0) < 0.02, text("%s: its springs carry %.2f of its weight", car.setup.name, weight / (car.setup.mass * kGravity)));
        check(gap < 0.012, text("%s: a tyre is %.3f m off the ground", car.setup.name, gap));
    }
}

// Holes one after another, `apart` m. How far wheels and body go up and down in
// time with them, and what a tyre presses with.
struct Shaken {
    double wheel = 0.0, body = 0.0, lightest = 1e9, heaviest = 0.0, strayed = 0.0;
};
constexpr double kLine = -2.2;  // packed snow, where holes get 4 cm deep
Shaken over_holes(double speed, double apart, bool holes) {
    // Arrange: a dug line, wide enough for a car that isn't quite on it.
    OvalTrack track = oval(vehicle::Paving::Snow);
    track.straight_length = 300.0;
    track.bank_angle = 0.0;
    Ruts ruts(track);
    TestCar car = parked(track, &ruts, 5.0, kLine);
    const double half = car.setup.params.track_width * 0.5;
    for (double along = 0.0; along < 290.0; along += apart) {
        for (double side = -half - 0.36; side < half + 0.37; side += 0.12) {
            roll_along(ruts, kLine + side, along, along + (holes ? apart * 0.5 : apart), 200);
        }
    }
    car.body.linear_velocity = car.body.pose.back * -speed;
    // Act
    Shaken out;
    double sums[2][2] = {};
    int steps = 0;
    vehicle::DriverInput input;
    for (int i = 0; i < static_cast<int>(240.0 / speed * 120.0); ++i) {
        const TrackCoords now = track.coords(car.body.pose.origin);
        const Vec3 aim = car.body.pose.to_local_direction(track.point_at(now.along + 6.0 + 0.5 * speed, kLine) - car.body.pose.origin);
        input.steer = std::clamp(std::atan2(aim.x, -aim.z) * 2.2, -1.0, 1.0);
        input.throttle = std::clamp((speed - car.chassis.ground_speed()) * 0.5, 0.0, 1.0);
        car.tick(input, kStep);
        if (now.along < 60.0) {
            continue;
        }
        const double beat = 2.0 * kPi * now.along / apart;
        const double high[] = {car.feels[0].height, car.body.pose.origin.y - track.pose_at(now.along, now.lateral).origin.y - 0.5};
        for (int k = 0; k < 2; ++k) {
            sums[k][0] += high[k] * std::cos(beat);
            sums[k][1] += high[k] * std::sin(beat);
        }
        const double presses = car.chassis.sim().wheels()[0].suspension_force * car.feels[0].load;
        out.lightest = std::min(out.lightest, presses);
        out.heaviest = std::max(out.heaviest, presses);
        out.strayed = std::max(out.strayed, std::abs(now.lateral - kLine));
        ++steps;
    }
    out.wheel = 4.0 * std::hypot(sums[0][0], sums[0][1]) / steps;
    out.body = 4.0 * std::hypot(sums[1][0], sums[1][1]) / steps;
    return out;
}
// At speed the wheels follow the ground and the body hardly does. At the pace that
// has the holes come as fast as the springs bounce, 1.4 a second, it goes further
// than they do.
void test_suspension_holes_shake_the_wheels_and_spare_the_body() {
    const double apart = car_setup(BodyStyle::Sedan).params.wheelbase;  // both axles at once
    const Shaken smooth = over_holes(20.0, apart, false), fast = over_holes(20.0, apart, true), bounces = over_holes(1.4 * apart, apart, true);
    for (const auto& [name, it] : {std::pair{"even line at 20 m/s", smooth}, {"holes at 20 m/s", fast}, {"holes at 1.4 a second", bounces}}) {
        std::printf("%-22s wheels go %.1f cm, the body %.1f; a front tyre presses %.0f to %.0f N\n", name, it.wheel * 100.0, it.body * 100.0, it.lightest, it.heaviest);
        check(it.strayed < 0.35, text("%s: %.2f m off its line", name, it.strayed));
    }
    check(fast.wheel > 0.01 && fast.body < 0.5 * fast.wheel, text("at speed the wheels go %.3f m and the body %.3f", fast.wheel, fast.body));
    check(bounces.body > bounces.wheel, text("at its springs' own pace the wheels go %.3f m and the body only %.3f", bounces.wheel, bounces.body));
    check(fast.heaviest - fast.lightest > 1.5 * (smooth.heaviest - smooth.lightest), "holes hardly change what the tyres press with");
}

// What a tyre holds with there, against the same spot without ruts.
double grip_in(vehicle::Paving paving, double lateral, int passes, bool heap) {
    OvalTrack track = oval(paving);
    track.bank_angle = 0.0;
    Ruts ruts(track), untouched;
    roll_along(ruts, lateral, 0.0, 60.0, passes);
    // The highest there is, where it's dry.
    const TrackGround ground = track.ground();
    double along = 30.0, aside = 0.0, highest = 0.0;
    for (double x = 10.0; heap && x < 50.0; x += 0.5) {
        const Vec3 at = track.point_at(x, lateral);
        if (ground.sample(at.x, at.z).grip.mu < 0.71) {
            continue;
        }
        for (double y = -0.4; y <= 0.4; y += 0.05) {
            const double high = -ruts.under({x, lateral + y}).depth;
            if (high > highest) {
                highest = high;
                along = x;
                aside = y;
            }
        }
    }
    double mu[2];
    for (const bool dug : {false, true}) {
        TestCar car = parked(track, dug ? &ruts : &untouched, along - car_setup(BodyStyle::Sedan).params.wheelbase * 0.5, lateral + aside + car_setup(BodyStyle::Sedan).params.track_width * 0.5);
        car.find_ground();  // as it's put down: rolling would flatten a heap
        mu[dug] = car.hits[vehicle::kFrontLeft].ground.grip.mu;
    }
    return mu[1] / mu[0];
}
void test_grip_driven_line_changes_with_the_ground() {
    const double clay = grip_in(vehicle::Paving::Clay, 7.0, 150, false), heap = grip_in(vehicle::Paving::Clay, -2.2, 400, true), snow = grip_in(vehicle::Paving::Snow, -2.2, 400, false);
    std::printf("grip against untouched ground: %.2f in a line through loose clay, %.2f on the heap beside one in packed clay, %.2f in polished snow\n", clay, heap, snow);
    check(clay > 1.05, "a driven line through loose clay is no firmer");
    check(heap < 0.997, "a heap holds as well as packed clay");
    check(snow < 0.93, "a driven line in snow doesn't get slick");
}

// m a sedan needs to stop from 20 m/s, its wheels rolling, over holes or none.
double stops_over(bool holes) {
    OvalTrack track = oval(vehicle::Paving::Clay);
    track.straight_length = 300.0;
    track.bank_angle = 0.0;
    Ruts ruts(track);
    const double half = car_setup(BodyStyle::Sedan).params.track_width * 0.5;
    for (double along = 0.0; along < 200.0; along += 3.0) {
        for (double side = -half - 0.36; side < half + 0.37; side += 0.12) {
            roll_along(ruts, kLine + side, along, along + (holes ? 1.5 : 3.0), 200);
        }
    }
    TestCar car = parked(track, &ruts, 5.0, kLine);
    car.body.linear_velocity = car.body.pose.back * -20.0;
    vehicle::DriverInput input;
    for (int i = 0; i < 60; ++i) {
        car.tick(input, kStep);
    }
    const double from = track.coords(car.body.pose.origin).along, speed = car.chassis.ground_speed();
    input.brake = 1.0;
    for (int i = 0; i < 120 * 30 && car.chassis.ground_speed() > 1.0; ++i) {
        car.tick(input, kStep);
    }
    return (track.coords(car.body.pose.origin).along - from) * 400.0 / (speed * speed);
}
void test_grip_braking_over_holes_takes_longer() {
    // Packed clay: it's as firm in a line as beside it, so only the shaking counts.
    const double even = stops_over(false), rough = stops_over(true);
    std::printf("from 45 mph on clay: %.1f m on an even line, %.1f over holes\n", even, rough);
    check(rough > even * 1.01, text("holes cost no grip: %.1f m, %.1f on an even line", rough, even));
}

// m sideways after 2 s with the wheel turned `steer`, out of two deep grooves or off the flat.
double steered_out(double steer, bool grooves) {
    OvalTrack track = oval(vehicle::Paving::Snow);
    track.bank_angle = 0.0;
    Ruts ruts(track), flat;
    const double half = car_setup(BodyStyle::Sedan).params.track_width * 0.5;
    roll_along(ruts, 6.0 - half, 0.0, 95.0, 60);
    roll_along(ruts, 6.0 + half, 0.0, 95.0, 60);
    TestCar car = parked(track, grooves ? &ruts : &flat, 5.0, 6.0);
    car.body.linear_velocity = car.body.pose.back * -12.0;
    vehicle::DriverInput input;
    for (int i = 0; i < 240; ++i) {
        input.throttle = 0.3;
        input.steer = i < 60 ? 0.0 : -steer;  // left, away from the wall
        car.tick(input, kStep);
    }
    return 6.0 - track.coords(car.body.pose.origin).lateral;
}
void test_steering_groove_holds_a_light_hand_but_not_a_firm_one() {
    const double light[] = {steered_out(0.06, false), steered_out(0.06, true)}, firm[] = {steered_out(0.7, false), steered_out(0.7, true)};
    std::printf("the wheel turned a little for 1.5 s: %.2f m aside on the flat, %.2f in grooves; far: %.2f and %.2f\n", light[0], light[1], firm[0], firm[1]);
    check(light[0] > 0.25 && light[1] < 0.5 * light[0], "a groove doesn't hold a car whose wheel is hardly turned");
    check(firm[1] > 0.6 && firm[1] < firm[0], "nobody gets out of a groove, or it costs nothing");
}

// The wettest 12 m of an oval in the rain, where all of it is mud.
struct MudHole {
    OvalTrack track = oval(vehicle::Paving::Clay, true);
    double along = 0.0, lateral = 0.0, wet = -1.0;
    MudHole() {
        const TrackGround ground = track.ground();
        for (double x = 10.0; x < track.lap_length() - 10.0; x += 1.0) {
            for (double y = -4.0; y <= 4.0; y += 0.5) {
                double least = 1.0;
                for (double by = -6.0; by <= 6.0; by += 2.0) {
                    least = std::min(least, ground.dampness(x + by, y));
                }
                if (least > wet) {
                    wet = least;
                    along = x;
                    lateral = y;
                }
            }
        }
    }
};
void test_mud_churned_is_slicker_heavy_and_holds_water() {
    const MudHole hole;
    Ruts fresh(hole.track), worn(hole.track);
    roll_along(worn, hole.lateral, hole.along - 6.0, hole.along + 6.0, 60);

    const Ruts::Under before = fresh.under({hole.along, hole.lateral}), after = worn.under({hole.along, hole.lateral});

    std::printf("mud, %.2f wet: %.1f cm deep, then %.1f; churned %.2f, then %.2f; %.1f cm of water in it\n", hole.wet, before.depth * 100.0, after.depth * 100.0, before.churned, after.churned, after.water * 100.0);
    check(after.churned > before.churned && after.churned > 0.5, "wheels don't churn mud");
    check(after.water > 0.01 && after.water < after.depth, "no rain stands in a rut in mud");
    check(after.packs < 0.05, "mud packs firm");
}
void test_mud_water_holds_back_the_more_the_faster() {
    const MudHole hole;
    Ruts ruts(hole.track);
    roll_along(ruts, hole.lateral, hole.along - 6.0, hole.along + 6.0, 60);
    double rolling[2];
    for (const bool fast : {false, true}) {
        const vehicle::VehicleParams& sizes = car_setup(BodyStyle::Sedan).params;
        TestCar car = parked(hole.track, &ruts, hole.along - sizes.wheelbase * 0.5, hole.lateral + sizes.track_width * 0.5);
        car.body.linear_velocity = car.body.pose.back * (fast ? -20.0 : -2.0);
        car.find_ground();
        car.wheels(kStep);
        car.find_ground();
        rolling[fast] = car.hits[vehicle::kFrontLeft].ground.grip.rolling_resistance;
    }
    std::printf("rolling in a wet rut: %.3f at walking pace, %.3f at 45 mph\n", rolling[0], rolling[1]);
    check(rolling[1] > rolling[0] + 0.02 && rolling[1] < 0.5, text("water in a rut: %.3f slow, %.3f fast", rolling[0], rolling[1]));
}
void test_settle_mud_slides_back_and_clay_stands() {
    const MudHole hole;
    Ruts mud(hole.track);
    Ruts clay(oval(vehicle::Paving::Clay));
    roll_along(mud, hole.lateral, hole.along - 6.0, hole.along + 6.0, 100);
    roll_along(clay, -2.2, 60.0, 72.0, 100);
    const auto total = [](const Ruts& ruts) {
        double all = 0.0;
        for (int row = 0; row < ruts.rows(); ++row) {
            for (int column = 0; column < ruts.columns(); ++column) {
                all += ruts.depth(row, column);
            }
        }
        return all;
    };
    const double deep = mud.under({hole.along, hole.lateral}).depth, soil = total(mud), firm = clay.under({66.0, -2.2}).depth;

    for (int i = 0; i < 120 * 180; ++i) {
        mud.settle(kStep);
        clay.settle(kStep);
    }

    const double left = mud.under({hole.along, hole.lateral}).depth, still = clay.under({66.0, -2.2}).depth;
    std::printf("3 minutes later: a rut in mud %.1f cm deep, was %.1f; in clay %.1f, was %.1f\n", left * 100.0, deep * 100.0, still * 100.0, firm * 100.0);
    check(left < deep * 0.92 && left > deep * 0.3, "mud stands like clay, or runs like water");
    check(std::abs(still - firm) < 0.003, "clay runs");
    check(std::abs(total(mud) - soil) < 0.01 * std::abs(soil), "mud comes from nowhere, or goes there");
}

// Untouched deep snow holds a car back; where others have been it rolls on.
void test_rolling_fresh_snow_holds_back_more_than_a_driven_line() {
    double lost[2];
    for (const bool driven : {false, true}) {
        const OvalTrack track = oval(vehicle::Paving::Snow);
        Ruts ruts(track);
        TestCar car = parked(track, &ruts, 5.0, 6.8);
        const double half = car.setup.params.track_width * 0.5;
        if (driven) {
            roll_along(ruts, 6.8 - half, 0.0, 95.0, 100);
            roll_along(ruts, 6.8 + half, 0.0, 95.0, 100);
        }
        car.body.linear_velocity = car.body.pose.back * -12.0;
        for (int i = 0; i < 240; ++i) {
            car.tick({}, kStep);
        }
        lost[driven] = 12.0 - car.chassis.ground_speed();
    }
    std::printf("rolling 2 s from 12 m/s: loses %.2f m/s in fresh snow, %.2f in a driven line\n", lost[0], lost[1]);
    check(lost[0] > lost[1] * 1.3, "a driven line rolls no easier");
}

// Spinning its wheels for ten seconds digs in, but it always gets away.
void test_wheelspin_digs_but_never_traps() {
    for (const vehicle::Paving paving : {vehicle::Paving::Clay, vehicle::Paving::Snow}) {
        for (const bool raining : {false, true}) {
            if (raining && paving == vehicle::Paving::Snow) {
                continue;
            }
            const OvalTrack track = oval(paving, raining);
            for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
                for (const double lateral : {-2.2, 6.8}) {
                    Ruts ruts(track);
                    TestCar car = parked(track, &ruts, 12.0, lateral, static_cast<BodyStyle>(style));
                    vehicle::DriverInput input;
                    // Held where it is by whatever, with the pedal down.
                    for (int i = 0; i < 1200; ++i) {
                        input.throttle = 1.0;
                        car.tick(input, kStep);
                        car.body.linear_velocity = car.body.linear_velocity - car.body.pose.back * car.body.linear_velocity.dot(car.body.pose.back);
                    }
                    const double from = track.coords(car.body.pose.origin).along;
                    for (int i = 0; i < 720; ++i) {
                        car.tick(input, kStep);
                    }
                    const double went = track.coords(car.body.pose.origin).along - from;
                    check(went > 5.0, text("%s on %s%s at %.1f: dug in, only %.1f m in 6 s", car.setup.name, name_of(paving), raining ? " in the rain" : "", lateral, went));
                }
            }
        }
    }
}

// A field of eight for many laps: the line wears in, they get round it all the
// same, and nobody is thrown about.
struct Long {
    double first = 0.0, last = 0.0, deepest = 0.0, mean = 0.0, strayed = 0.0, hardest = 0.0, sideways = 0.0;
    int laps = 0;
};
Long long_run(const OvalTrack& track) {
    constexpr int kCars = 8;
    Ruts ruts(track);
    std::vector<TestCar> cars;
    std::vector<RaceDriver> drivers(kCars);
    std::vector<LapClock> clocks(kCars);
    for (int i = 0; i < kCars; ++i) {
        const TrackCoords slot = grid_slot(track, i, kCars);
        cars.push_back(parked(track, &ruts, slot.along, slot.lateral, static_cast<BodyStyle>(i % static_cast<int>(BodyStyle::Count))));
        drivers[static_cast<std::size_t>(i)].pace = 0.9 + 0.05 * i / (kCars - 1);
    }
    Long out;
    std::vector<int> laps(kCars, 0);
    for (int tick = 0; tick < 120 * 420; ++tick) {
        std::vector<SeenCar> all;
        for (const TestCar& car : cars) {
            all.push_back({car.body.pose, car.body.linear_velocity, static_cast<int>(all.size())});
        }
        for (std::size_t i = 0; i < cars.size(); ++i) {
            std::vector<SeenCar> others = all;
            others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
            TestCar& car = cars[i];
            const Vec3 before = car.body.linear_velocity;
            car.tick(drivers[i].update(track, car.chassis, car.body, others, kStep), kStep);
            const TrackCoords at = track.coords(car.body.pose.origin, clocks[i].along());
            out.strayed = std::max(out.strayed, std::abs(at.lateral));
            if (tick > 240) {
                out.hardest = std::max(out.hardest, std::abs((car.body.linear_velocity - before).dot(car.body.pose.up)) / kStep / kGravity);
                const Vec3 v = car.body.pose.to_local_direction(car.body.linear_velocity);
                out.sideways = std::max(out.sideways, car.chassis.ground_speed() > 5.0 ? std::abs(std::atan2(v.x, -v.z)) * 57.3 : 0.0);
            }
            if (clocks[i].update(at.along, track.lap_length(), kStep)) {
                const int lap = ++laps[i];
                out.first += lap == 2 ? clocks[i].last_lap() / kCars : 0.0;
                out.last = lap >= 3 ? (out.last == 0.0 ? clocks[i].last_lap() : 0.9 * out.last + 0.1 * clocks[i].last_lap()) : 0.0;
            }
            check(!drivers[i].stuck(), std::string("stuck on ") + name_of(track.paving));
        }
    }
    out.laps = *std::min_element(laps.begin(), laps.end());
    double sum = 0.0;
    int cells = 0;
    for (int row = 0; row < ruts.rows(); ++row) {
        double worst = 0.0;
        for (int column = 0; column < ruts.columns(); ++column) {
            worst = std::max(worst, ruts.depth(row, column));
        }
        out.deepest = std::max(out.deepest, worst);
        sum += worst;
        ++cells;
    }
    out.mean = sum / cells;
    return out;
}
void test_race_long_line_wears_in_and_stays_drivable() {
    std::vector<OvalTrack> tracks = {oval(vehicle::Paving::Clay), oval(vehicle::Paving::Clay, true), oval(vehicle::Paving::Snow), OvalTrack::figure_eight(vehicle::Paving::Clay),
                                     OvalTrack::figure_eight(vehicle::Paving::Snow), OvalTrack::road_course(vehicle::Paving::Clay), OvalTrack::road_course(vehicle::Paving::Snow), OvalTrack::county_loop(vehicle::Paving::Clay)};
    std::vector<Long> all(tracks.size());
    std::vector<std::thread> crew;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        crew.emplace_back([&, i] { all[i] = long_run(tracks[i]); });
    }
    for (std::thread& each : crew) {
        each.join();
    }
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const Long& it = all[i];
        const std::string where = std::string(name_of(tracks[i].paving)) + (tracks[i].raining ? " rain" : "") + (tracks[i].eight ? " eight" : tracks[i].road ? " road" : " oval");
        std::printf("%-12s 7 min: %2d laps, %.1f s early, %.1f s late; deepest line %.1f cm, %.1f on average; %.1f m off the middle, jolts of %.1f g, %.0f deg sideways\n", where.c_str(), it.laps, it.first, it.last, it.deepest * 100.0, it.mean * 100.0,
                    it.strayed, it.hardest, it.sideways);
        check(it.laps >= 5, where + ": they don't get round");
        check(it.deepest > 0.02 && it.deepest <= 0.13, where + ": no ruts, or canyons");
        check(it.last < it.first * 1.12, where + ": the ruts stop them");
        check(it.strayed < tracks[i].track_width * 0.5 - 0.9, where + ": into the wall");
        check(it.hardest < 4.0, where + ": they're thrown about");
    }
}

void test_tell_every_guest_ends_up_with_the_same_ground() {
    for (const bool arena : {false, true}) {
        const OvalTrack track = arena ? OvalTrack::derby_arena() : oval(vehicle::Paving::Clay);
        Ruts host(track), guest(track);
        std::size_t bytes = 0, most = 0;
        int messages = 0;
        for (int pass = 0; pass < 12; ++pass) {
            for (double along = 2.0; along < 40.0; along += 0.2) {
                host.press({along, 1.3 + 0.2 * pass}, 0.0, 1.0, 0.2, kQuarter, 0.3);
            }
            for (int i = 0; i < 5; ++i) {
                const Bytes news = host.tell(7);
                if (!news.empty()) {
                    check(is_ruts(news) && guest.hear(news, 7), "a guest doesn't understand its host");
                    bytes += news.size();
                    most = std::max(most, news.size());
                    ++messages;
                }
            }
        }
        for (Bytes news = host.tell(7); !news.empty(); news = host.tell(7)) {
            check(guest.hear(news, 7), "a guest doesn't understand its host");
            ++messages;
            if (messages > 5000) {
                check(false, "the host never stops telling");
                break;
            }
        }
        double off = 0.0;
        for (int row = 0; row < host.rows(); ++row) {
            for (int column = 0; column < host.columns(); ++column) {
                off = std::max(off, std::abs(host.depth(row, column) - guest.depth(row, column)));
            }
        }
        std::printf("%s: %d messages of %.0f bytes, %zu at most; at worst %.1f mm apart\n", arena ? "arena" : "oval", messages, bytes / std::max(messages, 1) * 1.0, most, off * 1000.0);
        check(off < 0.0026 && most <= kMessageMost, "the ground isn't the same for everybody");
    }
}

void test_tell_anew_a_late_guest_catches_up() {
    const OvalTrack track = oval(vehicle::Paving::Clay);
    Ruts host(track), late(track);
    roll_along(host, 2.0, 5.0, 45.0, 30);
    while (!host.tell(7).empty()) {
        // Still loading, the guest hears none of it.
    }

    host.tell_anew();
    for (Bytes news = host.tell(7); !news.empty(); news = host.tell(7)) {
        check(late.hear(news, 7), "a late guest doesn't understand the host");
    }

    double worst = 0.0;
    for (int row = 0; row < host.rows(); ++row) {
        for (int column = 0; column < host.columns(); ++column) {
            worst = std::max(worst, std::abs(host.depth(row, column) - late.depth(row, column)));
        }
    }
    check(worst <= 0.0021, text("a late guest's ground is %.1f mm off, over %.1f", worst * 1000.0, 2.1));
}

void test_hear_broken_news_changes_nothing() {
    const OvalTrack track = oval(vehicle::Paving::Clay);
    Ruts host(track), guest(track);
    const Ruts before = guest;
    roll_along(host, 2.0, 5.0, 15.0, 10);
    const Bytes good = host.tell(3);
    check(!guest.hear(good, 4), "it takes another round's");
    Bytes cut = good;
    cut.pop_back();
    check(!guest.hear(cut, 3) && !guest.hear({}, 3) && !guest.hear({3}, 3), "it takes half a message");
    Bytes far = good;
    far[2] = far[3] = 0xff;
    check(!guest.hear(far, 3), "it takes what's off the map");
    std::uint32_t dice = 99;
    for (int i = 0; i < 3000; ++i) {
        Bytes noise = {3, kRutNews, 1, 0};
        for (int k = 0; k < i % 300; ++k) {
            dice = dice * 1664525u + 1013904223u;
            noise.push_back(static_cast<std::uint8_t>(dice >> 24));
        }
        Ruts victim = before;
        victim.hear(noise, 3);
        for (int column = 0; i % 100 == 0 && column < victim.columns(); ++column) {
            check(std::abs(victim.depth(8, column)) <= 0.13, "noise digs a hole");
        }
    }
    for (int column = 0; column < guest.columns(); ++column) {
        check(guest.depth(20, column) == before.depth(20, column), "broken news changed the ground");
    }
}
}  // namespace

int main() {
    test_asphalt_any_load_stays_flat();
    test_press_more_passes_go_deeper_but_ever_less();
    test_press_heavier_or_sliding_goes_deeper();
    test_press_heaps_no_more_than_it_digs();
    test_press_steps_of_any_length_leave_the_same();
    test_car_beside_a_groove_is_drawn_into_it();
    test_suspension_one_side_in_a_groove_leans_and_carries_the_weight();
    test_suspension_holes_shake_the_wheels_and_spare_the_body();
    test_grip_driven_line_changes_with_the_ground();
    test_grip_braking_over_holes_takes_longer();
    test_steering_groove_holds_a_light_hand_but_not_a_firm_one();
    test_mud_churned_is_slicker_heavy_and_holds_water();
    test_mud_water_holds_back_the_more_the_faster();
    test_settle_mud_slides_back_and_clay_stands();
    test_rolling_fresh_snow_holds_back_more_than_a_driven_line();
    test_wheelspin_digs_but_never_traps();
    test_tell_every_guest_ends_up_with_the_same_ground();
    test_tell_anew_a_late_guest_catches_up();
    test_hear_broken_news_changes_nothing();
    test_race_long_line_wears_in_and_stays_drivable();
    std::printf(failures == 0 ? "all rut checks passed\n" : "%d rut checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
