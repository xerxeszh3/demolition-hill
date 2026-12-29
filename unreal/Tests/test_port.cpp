// SPDX-License-Identifier: GPL-3.0-or-later
// Holds the port against recordings of the Godot game (record_reference.gd).
// A plain rigid body on flat ground stands in for the engine, so what's being
// compared is the port's own code and not Unreal's physics.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "dh/port/car_specs.hpp"
#include "dh/port/conditions.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/glass.hpp"
#include "dh/port/line_driver.hpp"
#include "dh/port/race.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/oval_track.hpp"
#include "dh/port/gear_lever.hpp"
#include "dh/port/road.hpp"
#include "dh/port/spray.hpp"
#include "dh/port/wreck.hpp"
#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        if (++failures <= 25) {
            std::printf("FAIL %s\n", what.c_str());
        }
    }
}

std::vector<std::vector<double>> read_csv(const std::string& name) {
    std::ifstream file(std::string(REFERENCE_DIR) + "/" + name);
    std::vector<std::vector<double>> rows;
    std::string line;
    std::getline(file, line);  // header
    while (std::getline(file, line)) {
        std::stringstream cells(line);
        std::string cell;
        rows.emplace_back();
        while (std::getline(cells, cell, ',')) {
            rows.back().push_back(std::stod(cell));
        }
    }
    check(!rows.empty(), name + " is missing or empty");
    return rows;
}

std::string text(const char* format, double a, double b, double c, double d = 0.0) {
    char buffer[256];
    std::snprintf(buffer, sizeof buffer, format, a, b, c, d);
    return buffer;
}

void test_track() {
    int other_surface = 0;
    const auto rows = read_csv("track.csv");
    std::map<int, TrackGround> grounds;
    for (const auto& r : rows) {
        OvalTrack track;
        track.paving = static_cast<vehicle::Paving>(static_cast<int>(r[0]));
        const auto [ground, fresh] = grounds.try_emplace(static_cast<int>(r[0]));
        if (fresh) {
            ground->second = track.ground();
        }
        const std::string where = text(" (paving %.0f, along %.2f, lateral %.1f)", r[0], r[1], r[2]);
        const Vec3 at = track.point_at(r[1], r[2]);
        check((at - Vec3{r[3], r[4], r[5]}).length() < 2e-3, "point_at" + where);
        const Pose pose = track.pose_at(r[1], r[2]);
        check((pose.right - Vec3{r[6], r[7], r[8]}).length() < 2e-3, "pose right" + where);
        check((pose.up - Vec3{r[9], r[10], r[11]}).length() < 2e-3, "pose up" + where);
        const TrackCoords back = track.coords(at);
        check(std::abs(back.along - r[1]) < 1e-6 && std::abs(back.lateral - r[2]) < 1e-6, "coords" + where);
        check(std::abs(track.distance_to_turn(r[1]) - r[12]) < 1e-3, "distance_to_turn" + where);
        check(std::abs(track.corner_speed_limit(r[1], r[2]) - r[13]) < 1e-3, "corner_speed_limit" + where);
        const vehicle::GroundSample under = ground->second.sample(at.x, at.z);
        check(std::abs(under.grip.mu - r[15]) < 3e-3, "grip" + where + text(" %.4f, was %.4f%.0s", under.grip.mu, r[15], 0));
        other_surface += under.surface != static_cast<int>(r[14]) ? 1 : 0;
    }
    // The damp map is rounded to 1/255, which can tip a spot on the border.
    check(other_surface <= 2, "surface names differ in " + std::to_string(other_surface) + " places");
}

void test_cars() {
    for (const auto& r : read_csv("cars.csv")) {
        const CarSetup car = car_setup(static_cast<BodyStyle>(static_cast<int>(r[0])));
        const std::string who = std::string(" of the ") + car.name;
        check(std::abs(car.mass - r[1]) < 0.01, "mass" + who);
        check(std::abs(car.center_of_mass.y - r[2]) < 1e-4 && std::abs(car.center_of_mass.z - r[3]) < 1e-4, "centre of mass" + who);
        check(std::abs(car.fragility - r[4]) < 1e-4, "fragility" + who);
        const double inertia[] = {car.inertia_xx, car.inertia_yy, car.inertia_zz, car.inertia_yz};
        for (int i = 0; i < 4; ++i) {
            check(std::abs(inertia[i] - r[5 + static_cast<std::size_t>(i)]) < 0.01 * r[7],
                  "inertia" + who + text(" axis %.0f: %.1f, was %.1f", i, inertia[i], r[5 + static_cast<std::size_t>(i)]));
        }
    }
}

void test_drive(const char* name, int surface) {
    constexpr double kKeys[][4] = {{4.0, 1.0, 0.0, 0.0},  {3.0, 1.0, 0.0, 1.0}, {2.0, 1.0, 0.0, -1.0},
                                   {1.5, 0.0, 0.0, -1.0}, {1.5, 1.0, 0.0, 0.0}, {3.0, 0.0, 1.0, 0.4}};
    constexpr double kStep = 1.0 / 120.0;
    std::map<int, std::vector<std::vector<double>>> recorded;
    for (auto& row : read_csv(std::string("drive_") + name + ".csv")) {
        recorded[static_cast<int>(row[0])].push_back(row);
    }
    for (const auto& [style, rows] : recorded) {
        TestCar car(godot_setup(static_cast<BodyStyle>(style)), surface);
        car.chassis.on_edges = true;
        for (int i = 0; i < 360; ++i) {
            car.tick({}, kStep);
        }
        const Vec3 start = car.body.pose.origin;
        double off_speed = 0.0, off_yaw = 0.0, off_place = 0.0;
        int gears = 0;
        std::size_t row = 0;
        int tick = 0;
        for (const auto& key : kKeys) {
            for (int i = 0; i < static_cast<int>(key[0] * 120.0); ++i, ++tick) {
                if (tick % 12 == 0 && row < rows.size()) {
                    const auto& r = rows[row++];
                    off_speed = std::max(off_speed, std::abs(car.body.linear_velocity.length() - r[5]));
                    off_yaw = std::max(off_yaw, std::abs(std::remainder(car.yaw() - r[6], 360.0)));
                    const Vec3 at = car.body.pose.origin - start;
                    off_place = std::max(off_place, std::hypot(at.x - (r[2] - rows[0][2]), at.z - (r[4] - rows[0][4])));
                    gears += car.chassis.sim().telemetry().gear != static_cast<int>(r[7]) ? 1 : 0;
                }
                car.tick({key[1], key[2], key[3], false}, kStep);
            }
        }
        std::printf("%-8s %-7s worst: %.2f m/s, %.1f deg, %.2f m over 15 s; other gear %d of %zu samples\n", name, car.setup.name,
                    off_speed, off_yaw, off_place, gears, rows.size());
        const std::string who = std::string(car.setup.name) + " on " + name;
        check(row == rows.size(), who + ": recording and keys don't match");
        check(off_speed < 0.25, who + text(": speed off by %.2f m/s%.0s%.0s", off_speed, 0, 0));
        check(off_yaw < 2.0, who + text(": heading off by %.1f degrees%.0s%.0s", off_yaw, 0, 0));
        check(off_place < 1.5, who + text(": ends up %.1f m away%.0s%.0s", off_place, 0, 0));
    }
}

// Round and round at one speed, turning harder and harder. Leans as far as its
// springs say: the turn's force times how high the weight sits over the ground,
// against springs half a track either side. Idea and formula are Jim Smith's.
void test_lean() {
    constexpr double kStep = 1.0 / 120.0;
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        for (const bool barred : {false, true}) {
            CarSetup setup = car_setup(static_cast<BodyStyle>(style));
            if (!barred) {
                setup.params.front_anti_roll = setup.params.rear_anti_roll = 0.0;
            }
            TestCar car(setup, static_cast<int>(vehicle::Surface::Asphalt));
            double lean = 0.0, pull = 0.0, push = 0.0;
            for (int i = 0; i < 120 * 20; ++i) {
                car.find_ground();
                const Vec3 before = car.body.linear_velocity;
                car.wheels(kStep);
                car.speed_up(kStep);
                car.move(kStep);
                vehicle::DriverInput in;
                push = std::clamp(push + (12.0 - before.length()) * kStep * 0.1, 0.0, 0.8);
                in.throttle = std::clamp((12.0 - before.length()) * 0.4 + push, 0.0, 1.0);
                in.steer = std::clamp(i * kStep - 8.0, 0.0, 1.0) * 0.2;
                car.chassis.set_input(in);
                if (i > 120 * 14) {
                    lean += std::abs(std::asin(car.body.pose.right.y));
                    pull += std::abs((car.body.linear_velocity - before).dot(car.body.pose.right)) / kStep / kGravity;
                }
            }
            const double weight = setup.mass * kGravity;
            const double high = (car.body.center_of_mass.y) * weight;
            const double half = setup.params.track_width * 0.5;
            const double springs = 4.0 * setup.params.suspension.spring_rate * half * half;
            const double expected = high / (springs - high);
            std::printf("%-7s %s: leans %.1f deg/g at %.2f g, %.1f by its springs alone\n", setup.name, barred ? "with bars" : "bare     ",
                        lean / pull * 180.0 / kPi, pull / (120 * 6), expected * 180.0 / kPi);
            const std::string who = std::string(setup.name) + (barred ? " with its bars" : " without bars");
            check(barred ? lean / pull * 180.0 / kPi > 3.0 && lean / pull * 180.0 / kPi < 5.5 : std::abs(lean / pull / expected - 1.0) < 0.15, who + ": doesn't lean as it should");
        }
    }
}

// The eight joins up with itself, crosses level and once, finds its way back
// from any point, and everything round it stays off it.
void test_eight() {
    const OvalTrack track = OvalTrack::figure_eight();
    const double lap = track.lap_length();
    check(std::abs(lap - OvalTrack().lap_length()) < 1e-9, "the eight's lap isn't as long as the oval's");
    double turned = 0.0;
    for (double along = 0.0; along < lap; along += 0.25) {
        const std::string where = text(" (eight, along %.2f%.0s%.0s)", along, 0, 0);
        const Pose here = track.pose_at(along), next = track.pose_at(along + 0.25);
        check(std::abs((next.origin - here.origin).length() - 0.25) < 0.002, "a jump" + where);
        check(here.right.dot(next.right) > 0.999 && here.up.dot(next.up) > 0.999, "a kink" + where);
        turned += here.back.cross(next.back).y;
        for (const double lateral : {-9.0, -4.0, 0.0, 6.0, 9.0}) {
            const Vec3 at = track.point_at(along, lateral);
            const TrackCoords back = track.coords(at, along);
            check(std::abs(std::remainder(back.along - along, lap)) < 1e-6 && std::abs(back.lateral - lateral) < 1e-6, "coords" + where);
            const TrackCoords faced = track.coords_facing(at, -here.back);
            check(std::abs(std::remainder(faced.along - along, lap)) < 1e-6, "coords by heading" + where);
            // Whichever road it's taken for, the ground is as high.
            check(std::abs(ground_under(track, at).point.y - at.y) < 1e-6, "two heights in one place" + where);
        }
        // Steeper towards the outside of its turn, whichever side that is.
        check(track.height_at(along, 8.0 * track.side(along)) >= track.height_at(along, -8.0 * track.side(along)), "banked the wrong way" + where);
    }
    check(std::abs(turned) < 0.01, "as much to the left as to the right");
    check((track.point_at(track.straight_length * 0.5) - track.point_at(track.straight_length * 0.5 + lap * 0.5)).length() < 1e-9 &&
              std::abs(std::abs(track.past_crossing(lap * 0.5)) - track.straight_length * 0.5) < 1e-9, "the crossing isn't where it should be");
    // Walls: closed, never on the road, and nothing across the crossing.
    for (const double lateral : {9.35, -9.35, 16.0}) {
        for (const Outline& line : outlines(track, lateral)) {
            const std::vector<double> stops = line.stops();
            check((line.at(stops.front()).origin - line.at(stops.back()).origin).length() < 1e-3, "a wall with a gap");
            for (std::size_t i = 0; i < stops.size(); ++i) {
                const Pose at = line.at(stops[i]);
                check(i == 0 || (at.origin - line.at(stops[i - 1]).origin).length() < 1.6, "a wall with a jump");
                check(std::abs(track.coords(at.origin).lateral) > 9.3 - 1e-6 || std::abs(lateral) > 10.0, "a wall on the track");
                check(at.right.cross(at.up).dot(at.back) > 0.999, "a wall inside out");
                const Vec3 out = at.origin + at.right * 0.5;
                const bool away = std::abs(track.coords(out).lateral) > std::abs(track.coords(at.origin).lateral);
                check(std::abs(lateral) > 10.0 || away == (lateral > 0.0) || !track.walled(track.coords(at.origin).along), "a wall facing the wrong way");
            }
        }
    }
    const Outline oval = outlines(OvalTrack(), 9.35)[0];
    check((oval.at(77.0).origin - OvalTrack().point_at(77.0, 9.35)).length() < 1e-9 && oval.length() == lap, "the oval's outline isn't the oval");
    // The ground: the same as the oval's at the same place, packed in the middle.
    const TrackGround eight = track.ground(), round = OvalTrack().ground();
    for (double along = 0.0; along < lap; along += 3.7) {
        if (std::abs(track.past_crossing(along)) > 25.0) {
            const Vec3 a = track.point_at(along, 5.0 * track.side(along)), b = OvalTrack().point_at(along, 5.0);
            check(std::abs(eight.sample(a.x, a.z).grip.mu - round.sample(b.x, b.z).grip.mu) < 1e-9, "other ground than the oval's");
        }
    }
    check(eight.sample(0.0, 0.0).surface != static_cast<int>(vehicle::Surface::LooseDirt), "loose dirt on the crossing");
    // Who leaves by the other road gets nothing for it, until they're back.
    LapClock clock;
    const double crossing = track.straight_length * 0.5;
    int laps = 0;
    for (double driven = 0.0; driven < lap * 2.0; driven += 0.1) {
        const double along = driven < lap + crossing ? driven : driven + lap * 0.5;
        laps += clock.update(std::fmod(along, lap), lap, 0.01) ? 1 : 0;
        const double since = driven - lap - crossing;
        check(clock.astray() == (since > 0.0 && since < lap * 0.5 - 20.0) || std::abs(since) < 0.3 || std::abs(since - lap * 0.5 + 20.0) < 0.3, "astray or not");
    }
    check(laps == 1, "half the eight counts as a lap");
}

enum class Shape { Oval, Eight, Road, County };

OvalTrack shaped(Shape shape, vehicle::Paving paving, bool raining = false) {
    OvalTrack track = shape == Shape::Eight ? OvalTrack::figure_eight(paving) : shape == Shape::Road ? OvalTrack::road_course(paving) : shape == Shape::County ? OvalTrack::county_loop(paving) : OvalTrack();
    track.paving = paving;
    track.raining = raining;
    return track;
}

const char* name_of(Shape shape) { return shape == Shape::Oval ? "oval" : shape == Shape::Eight ? "eight" : shape == Shape::Road ? "road" : "county loop"; }

// The road course joins up with itself, finds its way back from any point,
// leans the right way without a bump, and everything round it stays off it.
void test_road(bool county = false) {
    const OvalTrack track = county ? OvalTrack::county_loop() : OvalTrack::road_course();
    const Road& course = Road::course(track.circuit);
    const char* const name = county ? "county loop" : "road course";
    const double wall = (track.track_width + track.wall_thickness) * 0.5;
    const double lap = track.lap_length(), half = track.track_width * 0.5;
    double turned = 0.0, steepest = 0.0, sharpest = 0.0, jolt = 0.0;
    for (double along = 0.0; along < lap; along += 0.25) {
        const std::string where = text(" (road, along %.2f%.0s%.0s)", along, 0, 0);
        const Pose here = track.pose_at(along), next = track.pose_at(along + 0.25), after = track.pose_at(along + 0.5);
        check(std::abs((next.origin - here.origin).length() - 0.25) < 0.002, "a jump" + where);
        check(here.right.dot(next.right) > 0.999 && here.up.dot(next.up) > 0.999, "a kink" + where);
        turned += here.back.cross(next.back).y;
        for (const double lateral : {-half, -4.0, 0.0, 6.0, half}) {
            const Vec3 at = track.point_at(along, lateral);
            const TrackCoords back = track.coords(at);
            check(std::abs(std::remainder(back.along - along, lap)) < 1e-6 && std::abs(back.lateral - lateral) < 1e-6, "coords" + where);
            check(std::abs(ground_under(track, at).point.y - at.y) < 1e-6, "two heights in one place" + where);
            const double rise = track.point_at(along + 0.5, lateral).y - at.y;
            steepest = std::max(steepest, std::abs(rise) / 0.5);
            jolt = std::max(jolt, std::abs(track.point_at(along + 2.0, lateral).y - 2.0 * track.point_at(along + 1.0, lateral).y + at.y));
        }
        check(track.height_at(along, 8.0 * track.side(along)) >= track.height_at(along, -8.0 * track.side(along)), "banked the wrong way" + where);
        // The way it bends is the way it leans.
        if (track.distance_to_turn(along) == 0.0) {
            check(track.side(along) == track.turn_side(along) && std::abs((after.back.cross(here.back).y < 0.0 ? 1.0 : -1.0) - track.side(along)) < 1e-9, "outside on the wrong side" + where);
        }
        check(std::abs(track.lane_of({along, track.lane_at(along, OvalTrack::kGrooveLane)}) - OvalTrack::kGrooveLane) < 1e-9, "a lane isn't where it runs" + where);
        sharpest = std::max(sharpest, std::abs(course.bend(along)));
        check(std::abs(course.line(along)) < half - 3.5, "the racing line's up the wall" + where);
        check(std::abs(course.line(along + 1.0) - course.line(along)) < 0.35, "a jump in the racing line" + where);
    }
    // sin adds up to a little less than the angle itself
    check(std::abs(turned - 2.0 * kPi) < 0.01, "once round isn't once round");
    std::printf("%s: %.0f m, %zu bends, racing line no tighter than %.0f m, %.1f%% uphill, %.3f m a step at most\n", name, lap, course.turns().size(), 1.0 / sharpest, steepest * 100.0, jolt);
    check(county ? lap > 1450.0 && lap < 1560.0 && course.turns().size() == 12 : lap > 450.0 && lap < 550.0 && course.turns().size() == 7, "it's another road course");
    check(std::abs(track.pose_at(0.0).back.z - 1.0) < 1e-12, "the finishing straight isn't along z");
    check(1.0 / sharpest > 21.0, "the racing line is no better than the inside lane");
    check(steepest < 0.16 && jolt < 0.035, "the banking is a bump");
    check(track.height_at(0.0, half) < 0.1, "the start line isn't level");
    // Walls: closed, never on the road, facing the right way, whichever way it bends.
    for (const double lateral : {wall, -wall, 16.0, -16.0}) {
        const std::vector<Outline> lines = outlines(track, lateral);
        check(lines.size() == 1, "one wall on either side");
        const std::vector<double> stops = lines[0].stops();
        check((lines[0].at(stops.front()).origin - lines[0].at(stops.back()).origin).length() < 1e-3, "a wall with a gap");
        for (std::size_t i = 0; i < stops.size(); ++i) {
            const Pose at = lines[0].at(stops[i]);
            const double off = track.coords(at.origin).lateral;
            check(i == 0 || (at.origin - lines[0].at(stops[i - 1]).origin).length() < 1.9, "a wall with a jump");
            check(off * lateral > 0.0 && std::abs(off) > wall - 1e-6, "a wall on the track");
            check(at.right.cross(at.up).dot(at.back) > 0.999, "a wall inside out");
            check(track.coords(at.origin + at.right * 0.5).lateral > off, "a wall facing the wrong way");
        }
    }
    // The infield is filled once, and all of it.
    const Outline inside = outlines(track, -track.crest() - 2.0)[0];
    std::vector<Vec3> ring;
    double area = 0.0, filled = 0.0;
    for (const double stop : inside.stops()) {
        ring.push_back(inside.at(stop).origin);
        ring.back().y = 0.0;
    }
    ring.pop_back();  // the first again
    for (std::size_t i = 0; i < ring.size(); ++i) {
        area += ring[i].cross(ring[(i + 1) % ring.size()]).y * 0.5;
    }
    const std::vector<std::array<int, 3>> ground_there = fill(ring);
    for (const std::array<int, 3>& it : ground_there) {
        const Vec3 &a = ring[static_cast<std::size_t>(it[0])], &b = ring[static_cast<std::size_t>(it[1])], &c = ring[static_cast<std::size_t>(it[2])];
        const double each = (b - a).cross(c - a).y * 0.5;
        check(each > 0.0, "the infield folds over itself");
        filled += each;
    }
    check(ground_there.size() == ring.size() - 2 && std::abs(filled - area) < 0.01 && area > 3000.0, "a hole in the infield");
    // Packed along the racing line, and loose away from it on either side.
    const TrackGround ground = track.ground();
    const auto mu = [&](double along, double lateral) {
        const Vec3 at = track.point_at(along, lateral);
        return ground.sample(at.x, at.z).grip.mu;
    };
    double on = 0.0, off = 0.0;
    int spots = 0;
    for (double along = 0.0; along < lap; along += 3.7, ++spots) {
        const double line = course.line(along);
        on += mu(along, line);
        off += mu(along, line > 0.0 ? line - 8.0 : line + 8.0);
        check(mu(along, half + 0.5) > 0.0 && mu(along, -half - 0.5) > 0.0, "no ground by the wall");
    }
    std::printf("%s: grip of %.2f on the racing line, %.2f off it\n", name, on / spots, off / spots);
    check(on > off * 1.15, "the racing line isn't where the grip is");
    // The slower the bend ahead, the slower it says; and there's room to brake.
    double slowest = 99.0;
    for (double along = 0.0; along < lap; along += 0.5) {
        const double now = track.corner_speed_limit(along, course.line(along)), then = track.corner_speed_limit(along + 0.5, course.line(along + 0.5));
        check(now * now - then * then < 2.0 * 5.0 * 0.5 + 9.0, "too late to brake" + text(" at %.1f: %.1f, %.1f", along, now, then));
        slowest = std::min(slowest, now);
    }
    check(slowest > 10.0 && slowest < (county ? 24.0 : 18.0), "no such corner speeds");
    // Whoever stands along it isn't in the way of another piece of it.
    for (const OvalTrack::Stand& stand : track.stands()) {
        for (const double out : {wall + 2.65, 20.0}) {
            for (const double at : {-0.5, 0.0, 0.5}) {
                check(track.coords(stand.at.to_world({out, 0.0, at * stand.length})).lateral > 11.5, "a grandstand on the track");
            }
        }
    }
}

void test_laps(vehicle::Paving paving, const char* name, double fastest, double slowest, Shape shape = Shape::Oval, bool raining = false) {
    constexpr double kStep = 1.0 / 120.0;
    const OvalTrack track = shaped(shape, paving, raining);
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        TestCar car(static_cast<BodyStyle>(style), 1);
        car.track = &track;
        car.track_ground = track.ground();
        car.body.pose = track.pose_at(20.0, -2.16);
        car.body.pose.origin += car.body.pose.up * 0.72;
        car.body.center_of_mass = car.body.pose.to_world(car.setup.center_of_mass);
        LineDriver driver;
        LapClock clock = {};
        double strayed = 0.0;
        double sideways = 0.0;
        double lean = 0.0;
        for (int i = 0; i < 120 * (shape == Shape::County ? 400 : 150) && clock.laps() < 3; ++i) {
            car.tick(driver.update(track, car.chassis, car.body), kStep);
            const TrackCoords at = track.coords(car.body.pose.origin, clock.along());
            clock.update(at.along, track.lap_length(), kStep);
            strayed = std::max(strayed, std::abs(at.lateral));
            lean = std::max(lean, std::abs(car.body.pose.right.y));
            if (car.chassis.ground_speed() > 5.0) {
                sideways = std::max(sideways, std::abs(std::atan2(car.body.linear_velocity.dot(car.body.pose.right), car.chassis.ground_speed())));
            }
        }
        std::printf("%-8s %-7s lap %.1f s, %.1f m off the centreline, %.0f deg sideways, %.1f deg lean at most\n", name, car.setup.name,
                    clock.last_lap(), strayed, sideways * 180.0 / kPi, std::asin(lean) * 180.0 / kPi);
        const std::string who = std::string(car.setup.name) + " round the " + name + " " + name_of(shape);
        check(clock.laps() == 3, who + ": didn't finish");
        check(clock.last_lap() > fastest && clock.last_lap() < slowest, who + text(": lap of %.1f s%.0s%.0s", clock.last_lap(), 0, 0));
        check(strayed < track.track_width * 0.5 - 1.0, who + ": into the wall");
        check(sideways < 0.6, who + ": spun");
    }
}

TestCar standing(const OvalTrack& track, BodyStyle style) {
    TestCar car(style, 1);
    car.track = &track;
    car.track_ground = track.ground();
    car.body.pose = track.pose_at(20.0, -2.16);
    car.body.pose.origin += car.body.pose.up * 0.72;
    car.body.center_of_mass = car.body.pose.to_world(car.setup.center_of_mass);
    return car;
}

// The manual: a lap shifted well is about as quick as with the automatic, one
// in the wrong gear isn't, and it never does what it wasn't asked to.
void test_gears() {
    constexpr double kStep = 1.0 / 120.0;
    const char* pavings[] = {"clay", "asphalt", "snow"};
    for (const Shape shape : {Shape::Oval, Shape::Road}) {
        for (int p = 0; p < 3; ++p) {
            const OvalTrack track = shaped(shape, static_cast<vehicle::Paving>(p), false);
            double laps[3] = {};
            int shifts = 0;
            for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
                for (int how = 0; how < 3; ++how) {  // automatic, shifted, all of it in first
                    TestCar car = standing(track, static_cast<BodyStyle>(style));
                    LineDriver driver;
                    RevShifter shifter;
                    LapClock clock = {};
                    for (int i = 0; i < 120 * 150 && clock.laps() < 2; ++i) {
                        vehicle::DriverInput keys = driver.update(track, car.chassis, car.body);
                        if (how == 1) {
                            keys = shifter.update(keys, car.chassis, kStep);
                        } else if (how == 2) {
                            keys.gear = 1;
                        }
                        car.tick(keys, kStep);
                        clock.update(track.coords(car.body.pose.origin, clock.along()).along, track.lap_length(), kStep);
                    }
                    check(clock.laps() == 2, text("a %.0f%.0f%.0f doesn't get round", how, p, style));
                    laps[how] += clock.last_lap() / static_cast<int>(BodyStyle::Count);
                    shifts += how == 1 ? shifter.shifts() : 0;
                }
            }
            const double each = shifts / 2.0 / static_cast<int>(BodyStyle::Count);
            std::printf("gears on %-7s %-4s: automatic %.2f s, shifted %.2f s with %.1f shifts a lap, all in first %.2f s\n", pavings[p], name_of(shape), laps[0], laps[1], each, laps[2]);
            const std::string where = std::string("on ") + pavings[p] + " " + name_of(shape);
            check(std::abs(laps[1] / laps[0] - 1.0) < 0.03, "the manual isn't a match for the automatic " + where);
            check(p == 2 || (each >= 0.9 && each < 12.0), "it's shifted too little or too much " + where);
            check(p == 2 || laps[2] > laps[1] * 1.03, "nobody needs more than first " + where);
        }
    }

    const OvalTrack track;
    const auto to_speed = [&](int gear) {  // s from a standstill to 28 mph
        TestCar car = standing(track, BodyStyle::Sedan);
        vehicle::DriverInput keys;
        keys.throttle = 1.0;
        keys.gear = gear;
        double t = 0.0;
        for (; t < 20.0 && car.chassis.ground_speed() < 12.5; t += kStep) {
            car.tick(keys, kStep);
        }
        return t;
    };
    const double automatic = to_speed(vehicle::kAutomatic), first = to_speed(1), fourth = to_speed(4);
    std::printf("to 28 mph: automatic %.1f s, first %.1f s, fourth %.1f s\n", automatic, first, fourth);
    check(first < automatic * 1.1 && fourth > first * 1.25, "it doesn't matter which gear you start in");

    TestCar car = standing(track, BodyStyle::Sedan);
    GearLever lever;
    vehicle::DriverInput keys;
    const auto drive = [&](double seconds) {
        for (double t = 0.0; t < seconds; t += kStep) {
            keys.gear = lever.gear();
            car.tick(keys, kStep);
        }
    };
    drive(1.0);
    keys.brake = 1.0;
    drive(2.0);
    check(std::abs(car.chassis.ground_speed()) < 0.3 && car.chassis.sim().telemetry().gear == 1, "the brake selects reverse in a manual");
    keys.brake = 0.0;
    keys.throttle = 1.0;
    check(lever.move(-1, car.chassis) && lever.gear() == 0, "no neutral");
    drive(1.0);
    check(std::abs(car.chassis.ground_speed()) < 0.3 && car.chassis.sim().telemetry().engine_rpm > 4000.0, "in neutral it goes, or doesn't rev");
    check(lever.move(-1, car.chassis) && !lever.move(-1, car.chassis) && lever.gear() == -1, "no reverse, or something below it");
    drive(1.5);
    check(car.chassis.ground_speed() < -2.0, text("reverse doesn't go backwards: %.1f m/s%.0s%.0s", car.chassis.ground_speed(), 0, 0));
    keys.throttle = 0.0;
    keys.brake = 1.0;
    drive(2.0);
    lever.reset();
    keys.brake = 0.0;
    car.body.linear_velocity = car.body.pose.back * -19.0;
    lever.take_over(car.chassis);
    drive(0.1);
    lever.take_over(car.chassis);
    check(lever.gear() == 2 || lever.gear() == 3, text("%.0f isn't a gear for 42 mph%.0s%.0s", lever.gear(), 0, 0));
    while (lever.gear() > 2) {
        lever.move(-1, car.chassis);
    }
    check(!lever.move(-1, car.chassis) && lever.gear() == 2, "first goes in at 42 mph");
    drive(0.3);
    check(car.chassis.sim().telemetry().engine_rpm < 5000.0 && car.chassis.sim().telemetry().gear == 2, "the engine is over-revved");

    // Somebody who only knows an automatic backs up by holding the brake.
    RevShifter shifter;
    TestCar other = standing(track, BodyStyle::Van);
    vehicle::DriverInput pedals;
    double lowest = 0.0;
    for (int i = 0; i < 120 * 8; ++i) {
        pedals.brake = i < 120 * 4 ? 1.0 : 0.0;
        pedals.throttle = i < 120 * 4 ? 0.0 : 1.0;
        other.tick(shifter.update(pedals, other.chassis, kStep), kStep);
        lowest = std::min(lowest, other.chassis.ground_speed());
    }
    check(lowest < -2.0 && other.chassis.ground_speed() > 3.0, "it doesn't back up and drive on");
}

// The engines are the published ones, each with its own redline, and both
// gearboxes turn the same axle.
void test_engines() {
    const struct {
        BodyStyle style;
        double torque, at, power, power_at, redline;  // lb-ft, 1/min, hp, 1/min, 1/min
    } kRated[] = {{BodyStyle::Sedan, 364.0, 3000.0, 246.0, 4500.0, 5000.0}, {BodyStyle::Muscle, 410.0, 3200.0, 325.0, 4800.0, 5300.0},
                  {BodyStyle::Hatch, 364.0 * 0.8, 3000.0, 89.0 * 364.0 / 120.0 * 0.8, 4800.0, 5300.0}};
    for (const auto& it : kRated) {
        const CarSetup car = car_setup(it.style);
        const vehicle::EngineParams& engine = car.params.engine;
        double most = 0.0, least = 1e9;
        for (double revs = engine.idle_rpm; revs <= engine.redline_rpm; revs += 10.0) {
            const double now = vehicle::engine_torque(engine, revs) / 1.3558179;
            most = std::max(most, now);
            least = std::min(least, now);
        }
        const double power = vehicle::engine_torque(engine, it.power_at) / 1.3558179 * it.power_at / 5252.0;
        std::printf("%-7s %.0f lb-ft at %.0f, %.0f hp at %.0f, redline %.0f\n", car.name, most, it.at, power, it.power_at, engine.redline_rpm);
        check(std::abs(most / it.torque - 1.0) < 0.005 && std::abs(vehicle::engine_torque(engine, it.at) / 1.3558179 / it.torque - 1.0) < 0.005, std::string(car.name) + ": not the torque it's rated at");
        check(std::abs(power / it.power - 1.0) < 0.01, std::string(car.name) + ": not the power it's rated at");
        check(least > it.torque * 0.54 && engine.redline_rpm == it.redline, std::string(car.name) + ": the ends of its curve");
    }
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        const CarSetup car = car_setup(static_cast<BodyStyle>(style)), then = godot_setup(static_cast<BodyStyle>(style));
        const vehicle::GearboxParams& box = car.params.gearbox;
        check(box.final_drive == box.manual_final_drive && box.manual_ratios.size() == 4 && box.forward_ratios.size() == 3, "the gearboxes");
        check(box.upshift_rpm < car.params.engine.redline_rpm && box.light_throttle_upshift_rpm * box.forward_ratios[1] / box.forward_ratios[0] > box.downshift_rpm, "a light foot has it hunt between two gears");
        check(then.params.engine.redline_rpm == 5000.0 && then.params.gearbox.manual_ratios.empty() && then.params.gearbox.final_drive == 2.73, "the Godot game's car has changed");
    }
}

// The pedal opens a throttle plate: more of it is always more torque, all of it
// is everything, and half of it does more at low revs than at high ones.
void test_throttle() {
    for (double revs = 0.0; revs <= 1.1; revs += 0.05) {
        double before = 0.0;
        check(DrivingAids::torque_share(0.0, revs) == 0.0 && std::abs(DrivingAids::torque_share(1.0, revs) - 1.0) < 1e-9, "no pedal is something, or all of it isn't everything");
        for (double open = 0.01; open <= 1.0; open += 0.01) {
            const double now = DrivingAids::torque_share(open, revs);
            check(now >= before && now <= 1.0 + 1e-9, "more pedal gives less");
            before = now;
        }
    }
    const double slow = DrivingAids::torque_share(0.5, 0.4), fast = DrivingAids::torque_share(0.5, 0.95);
    std::printf("half the throttle: %.2f of the torque at 0.4 of the redline, %.2f near it\n", slow, fast);
    check(std::abs(slow - 0.85) < 0.02 && std::abs(fast - 0.53) < 0.02, "a plate that's half open");  // worked out by hand
}

// What a foot that rests on the other pedal, somebody pushing, and the lever in
// a gear that can't go in yet come to.
void test_directions() {
    constexpr double kStep = 1.0 / 120.0;
    constexpr int kClay = 1;
    vehicle::DriverInput keys;
    for (const double resting : {0.0, 0.06, 0.15}) {
        for (const double push : {0.0, -1.5}) {  // m/s^2, backwards
            TestCar car(BodyStyle::Van, kClay);
            const auto drive = [&](double seconds, double by) {
                for (double t = 0.0; t < seconds; t += kStep) {
                    car.force += car.body.pose.back * (-by * car.setup.mass);
                    car.tick(keys, kStep);
                }
            };
            drive(1.0, 0.0);
            keys.throttle = 0.0;
            keys.brake = 1.0;
            drive(3.0, 0.0);
            check(car.chassis.sim().telemetry().gear == -1 && car.chassis.ground_speed() < -3.0, "holding the brake doesn't back up");
            keys.throttle = 1.0;
            keys.brake = resting;
            drive(6.0, push);
            check(car.chassis.sim().telemetry().gear > 0 && car.chassis.ground_speed() > (push < 0.0 ? 0.0 : 5.0), text("the automatic stays in reverse with the brake at %.2f, pushed at %.1f: %.1f m/s", resting, push, car.chassis.ground_speed()));
            keys = {};
        }
        // Resting on the brake at a standstill isn't asking for reverse.
        TestCar still(BodyStyle::Van, kClay);
        keys.brake = resting;
        for (int i = 0; i < 240; ++i) {
            still.tick(keys, kStep);
        }
        check(still.chassis.sim().telemetry().gear == 1, "a foot resting on the brake selects reverse");
        keys = {};
    }

    TestCar car(BodyStyle::Muscle, kClay);
    GearLever lever;
    const auto drive = [&](double seconds) {
        for (double t = 0.0; t < seconds; t += kStep) {
            keys.gear = lever.gear();
            car.tick(keys, kStep);
        }
    };
    const auto gear = [&] { return car.chassis.sim().telemetry().gear; };
    drive(1.0);
    // Far too fast backwards for the lever of old: up twice at once and off.
    check(lever.move(-1, car.chassis) && lever.move(-1, car.chassis), "no reverse at a standstill");
    keys.throttle = 1.0;
    drive(4.0);
    check(gear() == -1 && car.chassis.ground_speed() < -6.0, "it doesn't back up");
    check(lever.move(1, car.chassis) && lever.move(1, car.chassis) && lever.gear() == 1, "first is refused while it rolls backwards");
    drive(0.5);
    check(gear() == 1 && lever.waiting(car.chassis) == kNotWaiting, "first doesn't go in");
    drive(6.0);
    check(car.chassis.ground_speed() > 5.0, "first doesn't pull it round");
    // Reverse on the move is remembered...
    while (lever.gear() > -1) {
        check(lever.move(-1, car.chassis), "the lever doesn't go to reverse");
    }
    drive(0.5);
    check(gear() == 0 && lever.gear() == -1 && lever.waiting(car.chassis) == -1, "reverse isn't waited for");
    // ... or not, if the lever goes elsewhere.
    lever.move(1, car.chassis);
    drive(0.3);
    check(gear() == 0 && lever.waiting(car.chassis) == kNotWaiting, "it still waits for reverse");
    check(lever.move(1, car.chassis) && lever.gear() >= 1, "no way out of neutral at speed");
    drive(0.5);
    check(gear() == lever.gear() && car.chassis.sim().telemetry().engine_rpm < car.setup.params.engine.redline_rpm, "out of neutral it over-revs");
    while (lever.gear() > -1) {
        lever.move(-1, car.chassis);
    }
    keys.throttle = 0.0;
    keys.brake = 1.0;
    drive(5.0);
    check(gear() == -1 && lever.waiting(car.chassis) == kNotWaiting, "reverse never goes in");
    keys.brake = 0.0;
    keys.throttle = 1.0;
    drive(2.0);
    check(car.chassis.ground_speed() < -2.0, "and it doesn't back up then");
    // An engine turned the wrong way round holds the car back, and doesn't push it.
    lever.reset();
    keys = {};
    car.body.linear_velocity = car.body.pose.back * 5.0;
    drive(2.0);
    check(car.chassis.ground_speed() > -4.6, text("in first it runs away backwards: %.1f m/s%.0s%.0s", car.chassis.ground_speed(), 0, 0));
}

// Hurt, but running: slower, not crawling.
void test_battered() {
    constexpr double kStep = 1.0 / 120.0;
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        Wreck wreck;
        Wear wear;
        wear.health.fill(1);
        wreck.wear(wear);
        const vehicle::HandlingModifiers now = wreck.handling();
        check(wreck.alive() && now.engine_power > 0.59 && now.engine_power < 0.65 && now.grip[2] >= 0.8, "what's left at the end");
        for (const bool clay : {false, true}) {
            TestCar car(static_cast<BodyStyle>(style), static_cast<int>(clay ? vehicle::Surface::PackedDirt : vehicle::Surface::Asphalt));
            car.chassis.sim().set_modifiers(now);
            vehicle::DriverInput keys;
            keys.throttle = 1.0;
            for (int i = 0; i < 120 * 25; ++i) {
                car.tick(keys, kStep);
            }
            const double mph = car.chassis.ground_speed() * 2.23694;
            check(mph > (clay ? 45.0 : 60.0), text("a battered car does %.0f mph%.0s%.0s", mph, 0, 0));
        }
    }
}

// Whether two cars' outlines overlap, seen from above.
bool touching(const Pose& a, const Pose& b) {
    constexpr double kHalfLength = 2.3, kHalfWidth = 0.9;
    const Vec3 apart = b.origin - a.origin;
    for (const Vec3& axis : {a.right, a.back, b.right, b.back}) {
        const double reach = kHalfWidth * (std::abs(axis.dot(a.right)) + std::abs(axis.dot(b.right))) +
                             kHalfLength * (std::abs(axis.dot(a.back)) + std::abs(axis.dot(b.back)));
        if (std::abs(axis.dot(apart)) > reach) {
            return false;
        }
    }
    return true;
}

// Cars that go round at a steady speed, to see who's given which place.
void test_race_rules() {
    constexpr double kLap = 240.0, kStep = 1.0 / 120.0;
    struct Runner {
        double from, speed;     // m, m/s
        double breaks = 1e9;    // s after the start
        double pause = 0.0;     // s it stands still
        LapClock clock = {};
    };
    const auto run = [&](std::vector<Runner> cars, int laps, double until, auto&& look) {
        RaceRound race;
        race.start(static_cast<int>(cars.size()), laps, kLap);
        for (int tick = 0; tick * kStep < until + 3.0; ++tick) {
            const double time = tick * kStep - 3.0;  // on the grid until 0
            for (std::size_t i = 0; i < cars.size(); ++i) {
                Runner& car = cars[i];
                const double driven = std::clamp(time + kStep - car.pause, 0.0, car.breaks) * car.speed;
                const double dt = time >= 0.0 ? kStep : 0.0;
                car.clock.update(std::fmod(car.from + driven, kLap), kLap, dt);
                race.update(static_cast<int>(i), car.clock, time < car.breaks, dt);
            }
            look(race, time);
        }
        return race;
    };
    const auto places = [](const RaceRound& race) {
        std::string out;
        for (const Standing& each : race.standings()) {
            out += static_cast<char>('0' + each.car);
        }
        return out;
    };
    double flag = 0.0, over = 0.0;
    // 0 wins; 1 is close; 2 is lapped, and crosses the line just after the
    // flag while 1 is still on its way; 3 breaks down in the lead.
    const RaceRound race = run({{40.0, 20.0}, {48.0, 18.0}, {60.0, 11.7}, {30.0, 24.0, 20.0}}, 3, 80.0, [&](const RaceRound& now, double time) {
        check(time >= 0.0 || (now.standings()[0].time == 0.0 && !now.flagged() && !now.finished()), "the race starts before the start");
        flag = flag == 0.0 && now.flagged() ? time : flag;
        over = over == 0.0 && now.finished() ? time : over;
        if (time > 19.0 && time < 19.9) {
            check(places(now) == "3012" && now.place(3) == 1 && now.place(2) == 4, "the places are wrong on the way");
        }
        if (time > 21.0 && time < 30.0) {
            check(places(now) == "0123" && now.standings()[3].out, "a car that broke down keeps its place");
        }
        if (now.home(2) && !now.home(1)) {
            check(places(now) == "0123", "a lapped car that's home is ahead of one that's about to be");
        }
    });
    const std::vector<Standing> end = race.standings();
    check(race.winner() == 0 && places(race) == "0123" && race.place(1) == 2, "the wrong car wins");
    check(std::abs(end[0].time - (720.0 - 40.0) / 20.0) < 1e-6 && std::abs(flag - 34.0) < 0.02, "the winner's time is wrong");
    check(std::abs(end[1].time - (720.0 - 48.0) / 18.0) < 1e-6 && end[1].laps == 3, "the second's time is wrong");
    check(end[2].home && end[2].laps == 2 && end[2].time > 34.0 && end[2].time < end[1].time, "a lapped car isn't home at its next crossing");
    check(std::abs(end[0].best - 12.0) < 0.02 && std::abs(end[2].best - 240.0 / 11.7) < 0.02, "the best laps are wrong");
    check(end[3].out && !end[3].home && over > flag && std::abs(over - std::max(end[1].time, end[2].time)) < 0.02, "it isn't over once everyone's home");
    std::printf("race rules: %.2f s, %.2f s, %.2f s a lap down, over after %.1f s\n", end[0].time, end[1].time, end[2].time, over);

    // Both in the same step: by who crossed first, not by number.
    const RaceRound tight = run({{40.0, 20.0}, {40.05, 20.0}}, 1, 12.0, [](const RaceRound&, double) {});
    check(tight.winner() == 1 && tight.standings()[1].time - tight.standings()[0].time < 0.003, "a photo finish goes the wrong way");
    // Nobody left.
    const RaceRound wrecks = run({{40.0, 20.0, 5.0}, {48.0, 18.0, 8.0}}, 3, 9.0, [](const RaceRound&, double) {});
    check(wrecks.finished() && wrecks.winner() < 0 && !wrecks.flagged(), "with everyone out it isn't over, or somebody wins");
    // One that never moves doesn't hold it up for ever.
    const RaceRound waits = run({{40.0, 20.0}, {48.0, 18.0, 1e9, 1e6}}, 2, 100.0, [](const RaceRound&, double) {});
    check(waits.finished() && !waits.standings()[1].home, "it waits for ever for the last one");
    RaceRound none;
    none.update(0, LapClock(), true, kStep);
    check(!none.finished() && none.winner() < 0 && none.laps() == 0, "there's a race where there is none");
}

// Eight cars of all kinds and paces race together, the quickest from the
// back. Nothing here stops them driving through each other, so it counts how
// often they would have bumped.
// Returns how often they bump and mean to. `rough`: how they drive.
int test_race(vehicle::Paving paving, const char* name, Shape shape = Shape::Oval, double rough = 0.0, bool raining = false) {
    constexpr double kStep = 1.0 / 120.0;
    constexpr int kCars = 8;
    const OvalTrack track = shaped(shape, paving, raining);
    std::vector<TestCar> cars;
    std::vector<RaceDriver> drivers(kCars);
    std::vector<LapClock> clocks(kCars);
    RaceRound race;
    race.start(kCars, 4, track.lap_length());
    const auto ruts = std::make_shared<Ruts>(track);
    for (int i = 0; i < kCars; ++i) {
        TestCar& car = cars.emplace_back(static_cast<BodyStyle>(i % static_cast<int>(BodyStyle::Count)), 1);
        car.on_track(track, ruts);
        const TrackCoords slot = grid_slot(track, i, kCars);
        car.body.pose = track.pose_at(slot.along, slot.lateral);
        car.body.pose.origin += car.body.pose.up * 0.72;
        car.body.center_of_mass = car.body.pose.to_world(car.setup.center_of_mass);
        drivers[static_cast<std::size_t>(i)].pace = 0.8 + 0.15 * i / (kCars - 1);
        drivers[static_cast<std::size_t>(i)].rough = rough;
    }
    double strayed = 0.0, raced = 0.0;
    int stuck = 0, passes = 0, bumps = 0, shoves = 0;
    std::map<std::pair<std::size_t, std::size_t>, double> last_touch;
    std::vector<SeenCar> others;
    std::vector<double> before(kCars, 0.0);
    for (int tick = 0; tick < 120 * 260 && !race.finished(); ++tick) {
        std::vector<SeenCar> all;
        for (const TestCar& car : cars) {
            all.push_back({car.body.pose, car.body.linear_velocity, static_cast<int>(all.size())});
        }
        std::vector<double> progress(kCars);
        for (std::size_t i = 0; i < cars.size(); ++i) {
            others = all;
            others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
            TestCar& car = cars[i];
            drivers[i].top_speed = race.home(static_cast<int>(i)) ? kCoolDownSpeed : std::numeric_limits<double>::infinity();
            const int after = drivers[i].victim();
            car.tick(drivers[i].update(track, car.chassis, car.body, others, kStep), kStep);
            shoves += drivers[i].victim() >= 0 && drivers[i].victim() != after ? 1 : 0;
            const TrackCoords at = track.coords(car.body.pose.origin, clocks[i].along());
            clocks[i].update(at.along, track.lap_length(), kStep);
            race.update(static_cast<int>(i), clocks[i], true, kStep);
            progress[i] = clocks[i].progress(track.lap_length());
            strayed = std::max(strayed, std::abs(at.lateral));
            if (drivers[i].stuck()) {
                ++stuck;
                drivers[i].was_reset();
            }
            for (std::size_t j = 0; j < i; ++j) {
                if (touching(cars[i].body.pose, cars[j].body.pose)) {
                    const auto met = last_touch.find({i, j});
                    bumps += met == last_touch.end() || raced - met->second > 1.0 ? 1 : 0;
                    last_touch[{i, j}] = raced;
                }
                passes += tick > 0 && !race.home(static_cast<int>(i)) && !race.home(static_cast<int>(j)) && (progress[i] > progress[j]) != (before[i] > before[j]) ? 1 : 0;
            }
        }
        raced += kStep;
        before = progress;
    }
    int fewest = 99;
    for (const LapClock& clock : clocks) {
        fewest = std::min(fewest, clock.laps());
    }
    const std::vector<Standing> end = race.standings();
    std::printf("%-8s race of %d: won in %.1f s from place %d, the last %.1f s behind with %d laps, %d passes, %d bumps, %d shoves, %.1f m off the centreline, stuck %d times\n",
                name, kCars, end.front().time, end.front().car + 1, end.back().time - end.front().time, end.back().laps, passes, bumps, shoves, strayed, stuck);
    const std::string who = std::string("race on ") + name;
    check(fewest >= 2, who + ": someone got left behind");
    check(race.finished() && race.winner() >= 0, who + ": it doesn't finish");
    for (const Standing& each : end) {
        check(each.home && each.best > 15.0 && each.best < (shape == Shape::Road ? 60.0 : 45.0), who + ": someone doesn't come home");
    }
    check(passes >= 3, who + ": nobody passes anybody");
    check(rough > 0.0 || bumps <= 12, who + ": they keep running into each other");
    check((rough > 0.0) == (shoves > 0), who + ": the polite ones shove, or the rough ones don't");
    check(strayed < track.track_width * 0.5 - 0.9, who + ": into the wall");
    check(stuck == 0, who + ": someone got stuck");
    return bumps + shoves;
}

// How hard a car stops, as a share of g: from 16 m/s with the pedal down, all
// the way across the track and at several places along it.
double stops_with(const OvalTrack& track) {
    constexpr double kStep = 1.0 / 120.0;
    double sum = 0.0;
    int runs = 0;
    for (double along = 4.0; along < track.straight_length - 30.0; along += 9.0) {
        for (double lateral = -6.0; lateral < 7.0; lateral += 3.0, ++runs) {
            TestCar car(BodyStyle::Sedan, 1);
            car.track = &track;
            car.track_ground = track.ground();
            car.body.pose = track.pose_at(along, lateral);
            car.body.pose.origin += car.body.pose.up * 0.72;
            car.body.center_of_mass = car.body.pose.to_world(car.setup.center_of_mass);
            car.body.linear_velocity = car.body.pose.back * -16.0;
            vehicle::DriverInput input;
            for (int i = 0; i < 24; ++i) {
                car.tick(input, kStep);
            }
            const double from = car.chassis.ground_speed();
            int steps = 0;
            for (input.brake = 0.75; steps < 120 * 8 && car.chassis.ground_speed() > 4.0; ++steps) {
                car.tick(input, kStep);
            }
            sum += (from - car.chassis.ground_speed()) / (steps * kStep) / 9.81;
        }
    }
    return sum / runs;
}

void test_rain() {
    check(!rains(Weather::Fog, vehicle::Paving::Clay) && rains(Weather::Rain, vehicle::Paving::Asphalt) && !rains(Weather::Rain, vehicle::Paving::Snow), "it rains in the wrong places");
    check(headlights_on(Daytime::Night, Weather::Clear) && !headlights_on(Daytime::Afternoon, Weather::Clear) && !headlights_on(Daytime::Morning, Weather::Clear) &&
              headlights_on(Daytime::Afternoon, Weather::Rain) && headlights_on(Daytime::Morning, Weather::Fog) && lamplight(Daytime::Sunset, Weather::Clear) < 1.0,
          "the lights are on at the wrong time");
    check(headlamps_left(100.0, true) == Headlamps{1.0, 1.0} && headlamps_left(30.0, true) == Headlamps{0.0, 1.0} && headlamps_left(5.0, true) == Headlamps{0.0, 0.0} &&
              headlamps_left(100.0, false) == Headlamps{0.0, 0.0} && tail_lamps_left(30.0, true) == Headlamps{0.0, 1.0},
          "headlamps don't break in turn");

    for (const vehicle::Paving paving : {vehicle::Paving::Clay, vehicle::Paving::Asphalt}) {
        const bool clay = paving == vehicle::Paving::Clay;
        const char* names[] = {"oval", "eight", "arena", "road"};
        for (int shape = 0; shape < 4; ++shape) {
            OvalTrack dry = shape == 0 ? OvalTrack() : shape == 1 ? OvalTrack::figure_eight(paving) : shape == 2 ? OvalTrack::derby_arena(paving) : OvalTrack::road_course(paving);
            dry.paving = paving;
            OvalTrack wet = dry;
            wet.raining = true;
            const TrackGround before = dry.ground(), after = wet.ground();
            double lost = 0.0, deepest = 0.0, least = 1.0, step = 0.0;
            int spots = 0, puddles = 0;
            const double half = dry.track_width * 0.5 - 0.3;
            for (double along = 0.0; along < dry.lap_length(); along += 0.5) {
                for (double lateral = -half; lateral <= half; lateral += 0.5, ++spots) {
                    const Vec3 at = dry.point_at(along, lateral), next = dry.point_at(along + 0.1, lateral);
                    const double water = after.water(at.x, at.z);
                    lost += after.sample(at.x, at.z).grip.mu / before.sample(at.x, at.z).grip.mu;
                    check(after.sample(at.x, at.z).grip.mu <= before.sample(at.x, at.z).grip.mu + 0.02 && before.water(at.x, at.z) == 0.0, "rain makes it grippier" + text(" by %.3f at %.1f, %.1f", after.sample(at.x, at.z).grip.mu - before.sample(at.x, at.z).grip.mu, along, lateral));
                    deepest = std::max(deepest, water);
                    least = std::min(least, water);
                    puddles += water > 0.8 ? 1 : 0;
                    step = std::max(step, std::abs(after.water(next.x, next.z) - water));
                }
            }
            const double share = static_cast<double>(puddles) / spots;
            std::printf("rain on %s, %-5s: %.2f of the grip left, puddles on %.0f%% of it\n", clay ? "clay   " : "asphalt", names[shape], lost / spots, share * 100.0);
            check(deepest > 0.9 && least >= 0.5 && share > 0.06 && share < 0.4 && step < 0.35, std::string("no proper puddles on the ") + names[shape]);
        }
        OvalTrack track;
        track.paving = paving;
        const double dry = stops_with(track);
        track.raining = true;
        const double wet = stops_with(track);
        std::printf("stopping on %s: %.2f g dry, %.2f g wet, %.2f of it\n", clay ? "clay" : "asphalt", dry, wet, wet / dry);
        check(std::abs(wet / dry - track.weather_grip()) < 0.06, "drivers expect something else of the rain than there is");
    }
}

// Facing the wrong way after a spin: turns round and carries on.
void test_turns_round() {
    constexpr double kStep = 1.0 / 120.0;
    OvalTrack track;
    TestCar car(BodyStyle::Sedan, 1);
    car.track = &track;
    car.track_ground = track.ground();
    car.body.pose = track.pose_at(30.0, 4.0);
    car.body.pose.right = -car.body.pose.right;
    car.body.pose.back = -car.body.pose.back;
    car.body.pose.origin += car.body.pose.up * 0.72;
    car.body.center_of_mass = car.body.pose.to_world(car.setup.center_of_mass);
    RaceDriver driver;
    double strayed = 0.0;
    for (int i = 0; i < 120 * 12; ++i) {
        car.tick(driver.update(track, car.chassis, car.body, {}, kStep), kStep);
        strayed = std::max(strayed, std::abs(track.coords(car.body.pose.origin).lateral));
    }
    const double along = track.coords(car.body.pose.origin).along;
    std::printf("spun round at 30 m: at %.0f m after 12 s, %.1f m off the centreline at most\n", along, strayed);
    check(car.chassis.ground_speed() > 5.0 && along > 45.0, "a car facing the wrong way doesn't turn round");
}

// The rougher they are, the more they touch and mean to; how the menu's three choices do
// is what the game has them do.
void test_rough() {
    // One race says little: whoever's shoved out of the way at the start meets
    // nobody for the rest of it.
    int all_rough = 0, all_mean = 0;
    for (const Shape shape : {Shape::Oval, Shape::Eight, Shape::Road}) {
        const char* where = shape == Shape::Eight ? "8" : name_of(shape);
        const int polite = test_race(vehicle::Paving::Clay, (std::string("polite ") + where).c_str(), shape);
        const int rough = test_race(vehicle::Paving::Clay, (std::string("rough ") + where).c_str(), shape, 0.7);
        const int mean = test_race(vehicle::Paving::Clay, (std::string("mean ") + where).c_str(), shape, 1.0);
        check(rough > polite * 3 && mean > polite * 3, std::string("being rough makes no difference on the ") + where);
        all_rough += rough;
        all_mean += mean;
    }
    check(all_mean > all_rough, "mean ones are no rougher than rough ones");
    test_race(vehicle::Paving::Asphalt, "mean asphalt 8", Shape::Eight, 1.0);
    test_race(vehicle::Paving::Snow, "mean snow 8", Shape::Eight, 1.0);
    test_race(vehicle::Paving::Asphalt, "mean wet asph 8", Shape::Eight, 1.0, true);
    test_race(vehicle::Paving::Asphalt, "mean asphalt road", Shape::Road, 1.0);
    test_race(vehicle::Paving::Snow, "mean snow road", Shape::Road, 1.0);
    test_race(vehicle::Paving::Asphalt, "mean wet asph road", Shape::Road, 1.0, true);
}

// Windows: a windscreen, a side window on each side and one in the back.
void test_glass() {
    namespace damage = dh::damage;
    std::vector<damage::Float3> points, normals;
    std::vector<int> triangles;
    const auto pane = [&](const Vec3& from, const Vec3& across, const Vec3& up) {
        constexpr int kGrid = 6;
        const int start = static_cast<int>(points.size());
        const Vec3 n = across.cross(up).normalized();
        for (int i = 0; i <= kGrid; ++i) {
            for (int j = 0; j <= kGrid; ++j) {
                const Vec3 p = from + across * (double(i) / kGrid) + up * (double(j) / kGrid);
                points.push_back({float(p.x), float(p.y), float(p.z)});
                normals.push_back({float(n.x), float(n.y), float(n.z)});
                if (i < kGrid && j < kGrid) {
                    const int a = start + i * (kGrid + 1) + j, b = a + kGrid + 1;
                    triangles.insert(triangles.end(), {a, b, b + 1, a, b + 1, a + 1});
                }
            }
        }
    };
    pane({0.7, 0.35, -0.9}, {-1.4, 0.0, 0.0}, {0.0, 0.4, 0.5});   // the windscreen
    pane({-0.85, 0.35, -0.6}, {0.0, 0.0, 1.0}, {0.1, 0.4, 0.0});  // left
    pane({0.85, 0.35, 0.4}, {0.0, 0.0, -1.0}, {-0.1, 0.4, 0.0});  // right
    pane({-0.7, 0.35, 1.5}, {1.4, 0.0, 0.0}, {0.0, 0.4, -0.5});   // the back
    const SheetShape shape(points, normals, triangles);
    using State = Glazing::State;
    Glazing glass(shape, 5);
    check(glass.panes().size() == 4 && glass.panes()[0].screen && !glass.panes()[1].screen && !glass.panes()[2].screen && !glass.panes()[3].screen,
          "the windscreen isn't the one in front");
    const auto states = [&] {
        std::string out;
        for (const Glazing::Pane& each : glass.panes()) {
            out += each.state == State::Whole ? 'w' : each.state == State::Cracked ? 'c' : 'g';
        }
        return out;
    };
    check(glass.nearest({-0.8, 0.5, 0.0}) == 1 && glass.nearest({0.0, 0.5, -0.9}) != 0 && Glazing().nearest({}) == -1, "the wrong window is the driver's");
    const Vec3 door{1.0, 0.0, 0.0}, nose{0.0, 0.0, -2.7};
    check(glass.hit({door, {-1.0, 0.0, 0.0}, 2000.0, 0.0}).empty() && glass.hit({door, {-1.0, 0.0, 0.0}, 4000.0, 2.0}).empty() && states() == "wwww", "a nudge breaks glass");
    check(glass.hit({door, {-1.0, 0.0, 0.0}, 20000.0, 40.0}).size() >= 1 && glass.panes()[2].state == State::Gone && glass.panes()[1].state == State::Whole,
          "a hit in the side breaks the wrong window");
    check(glass.panes()[0].state != State::Gone, "a windscreen falls out at the first hit");
    glass.repair();
    check(states() == "wwww", "mended glass is still broken");
    int hits = 0, cracked = 0;
    double last = 0.0;
    for (; glass.panes()[0].state != State::Gone && hits < 40; ++hits) {
        glass.hit({nose, {0.0, 0.0, 1.0}, 25000.0, 50.0});
        cracked += glass.panes()[0].state == State::Cracked ? 1 : 0;
        check(glass.panes()[0].state != State::Cracked || glass.cracked(0) >= last, "cracks heal");
        last = glass.cracked(0);
    }
    check(cracked >= 2 && hits > 3 && hits < 20, "running into things does nothing to the windscreen, or too much");
    check(glass.panes()[3].state == State::Whole, "running into things breaks the rear window");
    const std::array<double, 2> off = glass.from_crack(0);
    const Vec3 d = Vec3{points[0].x, points[0].y, points[0].z} - glass.panes()[0].crack_at;
    check(std::abs(std::hypot(off[0], off[1]) - d.length()) < 0.02, "cracks are drawn out of proportion");
    const std::size_t left = static_cast<std::size_t>(std::count_if(glass.panes().begin(), glass.panes().end(), [](const Glazing::Pane& p) { return p.state != State::Gone; }));
    check(left > 0 && glass.smash().size() == left && glass.smash().empty() && states() == "gggg", "smashing leaves some");
    // The same for everybody.
    Glazing one(shape, 9), other(shape, 9);
    for (int i = 0; i < 12; ++i) {
        const Impact impact{{i % 2 ? 1.0 : -1.0, 0.1, 0.2 * i - 1.0}, {1.0, 0.0, 0.0}, 9000.0, 6.0 + i};
        check(one.hit(impact) == other.hit(impact), "two games break different windows");
    }
    Spray spray;
    Spray crate;
    crate.burst(Muck::Wood, {0.0, 1.0, 0.0}, {0.0, 0.0, -20.0}, 6.0, 0.08, 50);
    crate.cloud(Muck::Soot, {0.0, 1.0, 0.0}, 4.0, 0.8, 2.0, 0.7, 12);
    check(crate.clods().size() == 50 && crate.puffs().size() == 12, "a crate flies apart");
    spray.shatter({{0.0, 1.0, 0.0}, {1.0, 1.0, 0.0}, {1.0, 1.5, 0.0}}, {0.0, 0.0, -10.0});
    check(spray.clods().size() > 30 && spray.clods()[0].muck == Muck::Glass, "a window leaves no crumbs");
    OvalTrack track;
    for (int i = 0; i < 60 * 3; ++i) {
        spray.step(track, {}, 1.0 / 60.0);
    }
    check(!spray.clods().empty() && std::all_of(spray.clods().begin(), spray.clods().end(), [](const Clod& c) { return c.lying; }), "glass never comes to rest");
    std::printf("glass: a windscreen takes %d hard hits, cracked for %d of them\n", hits, cracked);
}

// What the wheels throw up and leave behind, following a car with another one
// close behind it.
void test_spray() {
    using vehicle::Surface;
    const auto on = [](Surface s, double speed, double spin, double skid) { return thrown_up(static_cast<int>(s), speed, spin, skid); };
    check(on(Surface::Asphalt, 20.0, 0.02, 0.03).smoke == 0.0, "rolling on asphalt smokes");
    check(on(Surface::Asphalt, 20.0, 0.0, 0.6).smoke > 0.9, "sliding on asphalt doesn't smoke");
    check(std::abs(on(Surface::PackedDirt, 11.0, 0.0, 0.0).mud - 0.425) < 1e-9, "packed clay throws something else than in Godot");
    check(on(Surface::DeepSnow, 11.0, 0.3, 0.2).dust > 0.3 && on(Surface::Concrete, 11.0, 1.0, 1.0).mud == 0.0, "wrong surfaces throw dust");
    WheelTrace wheel{true, {}, static_cast<int>(Surface::Asphalt), 0.02, 0.02};
    check(mark_left(wheel).cover == 0.0, "rolling on asphalt leaves a mark");
    wheel.slip_angle = 0.6;
    check(mark_left(wheel).cover > 0.3 && mark_left(wheel).half_width > 0.15, "sliding on asphalt leaves no skid mark");
    wheel.water = 0.7;
    check(mark_left(wheel).cover < 0.2, "it leaves as much of one in the wet");
    const auto in_rain = [](Surface s, double speed) { return thrown_up(static_cast<int>(s), speed, 0.05, 0.6, 0.6); };
    check(in_rain(Surface::Asphalt, 20.0).water > 0.5 && in_rain(Surface::Asphalt, 20.0).smoke < 0.4 && in_rain(Surface::Asphalt, 2.0).water < 0.05, "wet asphalt throws up the wrong things");
    check(in_rain(Surface::LooseDirt, 20.0).dust == 0.0 && in_rain(Surface::LooseDirt, 20.0).mud > 0.3 && in_rain(Surface::LooseDirt, 20.0).water > 0.1, "wet clay is dusty");
    wheel = {true, {}, static_cast<int>(Surface::DeepSnow), 0.02, 0.02};
    check(mark_left(wheel).depth > 0.9, "no track in deep snow");

    constexpr double kStep = 1.0 / 120.0;
    OvalTrack track;
    track.paving = vehicle::Paving::Clay;
    Spray spray;
    std::vector<SprayCar> cars(2);
    std::size_t most = 0, puffs = 0, lying = 0;
    double highest = 0.0, deepest = 0.0, low = 0.0, front = 0.0, lead_front = 0.0;
    for (int tick = 0; tick < 120 * 10; ++tick) {
        for (int i = 0; i < 2; ++i) {
            SprayCar& car = cars[static_cast<std::size_t>(i)];
            const double along = 20.0 + 16.0 * tick * kStep - 7.0 * i;
            car.pose = track.pose_at(along, 0.0);
            car.velocity = car.pose.back * -16.0;
            car.speed = 16.0;
            for (int w = 0; w < 4; ++w) {
                car.wheels[static_cast<std::size_t>(w)] = {true, car.pose.to_world({w % 2 ? 0.8 : -0.8, 0.0, w < 2 ? -1.5 : 1.5}), static_cast<int>(Surface::Mud), 0.15, 0.1};
            }
            car.pose.origin += car.pose.up * 0.72;
        }
        spray.step(track, cars, kStep);
        most = std::max(most, spray.clods().size());
        puffs = std::max(puffs, spray.puffs().size());
        for (const Clod& c : spray.clods()) {
            const TrackCoords at = track.coords(c.at);
            const double above = c.at.y - track.height_at(at.along, at.lateral);
            highest = std::max(highest, above);
            deepest = std::min(deepest, above);
            lying += c.lying ? 1 : 0;
        }
        lead_front += spray.take_grime(0).front;
        const Grime grime = spray.take_grime(1);
        low += grime.low;
        front += grime.front;
    }
    std::printf("spray: up to %zu lumps and %zu puffs, %.1f m high; 7 m behind for 10 s: %.2f dirty from ahead, %.2f from itself\n",
                most, puffs, highest, front, low);
    check(most > 500 && most < Spray::kMostClods && puffs > 10 && lying > 0, "the wheels hardly throw anything up");
    check(highest < 5.0 && deepest > -0.05, "mud in the sky or under the ground");
    check(front > 0.05 && front < 1.0 && lead_front < front * 0.1, "following close doesn't make a car dirty, or leading does");
    check(low > 0.05 && low < 0.3, "a car doesn't get dirty from its own wheels");
}

// Knocks, and what they do to a car and its metal.
void test_wreck() {
    namespace damage = dh::damage;
    using State = Wreck::State;
    constexpr double kStep = 1.0 / 120.0;
    const Vec3 nose{0.0, 0.0, -2.7}, back{0.0, 0.0, 1.0};
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        check(pieces_of(static_cast<BodyStyle>(style)).size() >= 9, "a car without loose pieces");
    }
    Wreck wreck(car_setup(BodyStyle::Sedan), BodyStyle::Sedan, 3);
    const auto state = [&](const char* name) {
        for (const Wreck::Piece& piece : wreck.pieces()) {
            if (std::string(piece.spec.name) == name) {
                return piece.state;
            }
        }
        return State::Gone;
    };
    std::vector<Impact> seen;
    std::size_t broken = 0, drags = 0;
    double most_angle = 0.0;
    const auto run = [&](double seconds, double speed) {
        for (int i = 0; i < seconds / kStep; ++i) {
            wreck.step(kStep, Pose{}, {0.0, 0.0, -speed}, speed, -0.72);
            seen.insert(seen.end(), wreck.impacts().begin(), wreck.impacts().end());
            broken += wreck.broken_off().size();
            drags += wreck.dragging().size();
            for (const Wreck::Piece& piece : wreck.pieces()) {
                most_angle = std::max(most_angle, std::abs(piece.angle));
            }
        }
    };
    const auto hit = [&](double impulse, const Vec3& at, const Vec3& push) {
        for (int i = 0; i < 6; ++i) {
            wreck.touch(7, at, push, impulse / 6.0);
            wreck.step(kStep, Pose{}, {}, 0.0, -0.72);
        }
    };
    hit(2000.0, {1.0, 0.0, 0.0}, {-1.0, 0.0, 0.0});
    run(0.5, 15.0);
    check(seen.size() == 1 && std::abs(seen[0].impulse - 2000.0) < 1e-6 && seen[0].damage == 0.0, "a nudge isn't one harmless knock");
    Dent dent;
    check(dent_from(seen[0], dent) && !dent.bends, "a nudge should scratch and not bend");
    hit(20000.0, nose, back);
    run(3.0, 15.0);
    check(seen.size() == 2 && seen[1].damage > 50.0, "running into something does no damage");
    check(state("FrontBumper") == State::Dangling && state("HoodPanel") == State::Dangling, "the nose stays in one piece");
    check(state("RearBumper") == State::Attached && broken <= 2, "the tail suffers from a hit on the nose");
    check(drags > 5 && most_angle < 1.5, "a hanging bumper doesn't scrape along");
    check(wreck.alive() && wreck.handling().engine_power > 0.5, "one hit kills the car");
    hit(40000.0, nose, back);
    run(0.5, 0.0);
    check(state("FrontBumper") == State::Gone && state("WingFL") == State::Gone && state("WingFR") == State::Gone, "nothing comes off a flattened nose");
    for (int i = 0; i < 4; ++i) {
        hit(40000.0, nose, back);
        run(0.2, 0.0);
    }
    check(!wreck.alive() && wreck.handling().engine_power == 0.0, "the engine survives anything");
    Wreck tow = wreck;
    tow.patch();
    check(tow.alive() && tow.health(damage::kEngine) >= 49.0, "a car that's patched up doesn't run");
    check(tow.health(damage::kFront) == wreck.health(damage::kFront) && tow.pieces()[0].state == wreck.pieces()[0].state, "patching it up mends the bodywork");
    wreck.repair();
    run(0.1, 0.0);
    check(wreck.alive() && state("FrontBumper") == State::Attached, "repairing doesn't");

    // A box of sheet metal the size of a car, every face a grid with its own corners.
    std::vector<damage::Float3> points, normals;
    std::vector<int> triangles;
    constexpr int kGrid = 24;
    for (int face = 0; face < 6; ++face) {
        const int axis = face / 2;
        const float side = face % 2 ? 1.0f : -1.0f;
        const float half[3] = {1.0f, 0.35f, 2.7f};
        const int start = static_cast<int>(points.size());
        for (int i = 0; i <= kGrid; ++i) {
            for (int k = 0; k <= kGrid; ++k) {
                float p[3], n[3] = {};
                p[axis] = side * half[axis];
                n[axis] = side;
                p[(axis + 1) % 3] = (2.0f * i / kGrid - 1.0f) * half[(axis + 1) % 3];
                p[(axis + 2) % 3] = (2.0f * k / kGrid - 1.0f) * half[(axis + 2) % 3];
                points.push_back({p[0], p[1], p[2]});
                normals.push_back({n[0], n[1], n[2]});
                if (i < kGrid && k < kGrid) {
                    const int a = start + i * (kGrid + 1) + k, b = a + 1, c = a + kGrid + 1, d = c + 1;
                    for (const int corner : {a, side > 0 ? c : b, side > 0 ? b : c, b, side > 0 ? c : d, side > 0 ? d : c}) {
                        triangles.push_back(corner);
                    }
                }
            }
        }
    }
    const auto shape = std::make_shared<const SheetShape>(points, normals, triangles);
    Sheet sheet(shape);
    check(!sheet.take({}), "metal bends by itself");
    check(dent_from(seen[1], dent) && dent.bends && sheet.take({dent}), "a crash leaves no dent");
    double nose_in = 0.0, tail_moved = 0.0, apart = 0.0;
    int bent = 0, folded = 0, unsound = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const damage::Float3 &was = points[i], &now = sheet.points()[i], &n = sheet.normals()[i];
        const double moved = std::hypot(now.x - was.x, now.y - was.y, now.z - was.z);
        nose_in = std::max(nose_in, was.z < -2.69f ? double(now.z) - was.z : 0.0);
        tail_moved = std::max(tail_moved, was.z > 1.5f ? moved : 0.0);
        const damage::Float3& twin = sheet.points()[static_cast<std::size_t>(shape->first[i])];
        apart = std::max(apart, std::hypot(double(now.x) - twin.x, double(now.y) - twin.y, double(now.z) - twin.z));
        bent += sheet.mask()[i * 4] > 60 ? 1 : 0;
        unsound += std::abs(std::hypot(n.x, n.y, n.z) - 1.0f) > 0.01f ? 1 : 0;
        // A crumple zone folds up, so some of it does face the other way.
        folded += n.x * normals[i].x + n.y * normals[i].y + n.z * normals[i].z < -0.3f ? 1 : 0;
    }
    std::printf("crash: nose pushed in %.2f m, tail moved %.3f m, %d of %zu corners bent, %d folded over, seams %.6f m\n", nose_in, tail_moved, bent, points.size(), folded, apart);
    check(nose_in > 0.25 && nose_in < 0.8 && tail_moved < 0.03, "the wrong end crumples, or not enough");
    check(bent > 100 && apart < 1e-5 && unsound == 0 && folded < static_cast<int>(points.size()) / 20, "the skin tears open or shades wrong");

    double stretched = 0.0;
    int over = 0, sharp = 0, far_folds = 0;
    for (const SheetShape::Edge& edge : shape->edges) {
        const damage::Float3 &a = sheet.points()[static_cast<std::size_t>(edge.a)], &b = sheet.points()[static_cast<std::size_t>(edge.b)];
        const double times = std::hypot(double(a.x) - b.x, double(a.y) - b.y, double(a.z) - b.z) / edge.length;
        stretched = std::max(stretched, times);
        over += times > 1.3 ? 1 : 0;
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        sharp += sheet.mask()[i * 4 + 2] > 60 ? 1 : 0;
        far_folds = std::max(far_folds, points[i].z > 1.5f ? int(sheet.mask()[i * 4 + 2]) : 0);
    }
    std::printf("crash: metal %.2f times as long at most, %d of %zu edges over 1.3, %d corners in a fold, %d/255 at the tail\n", stretched, over, shape->edges.size(), sharp, far_folds);
    check(far_folds < 10, "metal that nothing touched is folded");
    check(over * 50 < static_cast<int>(shape->edges.size()) && sharp > 10, "the metal stretches like rubber, or doesn't fold");

    Spray spray;
    OvalTrack track;
    spray.crash(track.pose_at(10.0, 0.0).origin, {0.0, 0.0, 1.0}, {}, 30000.0, 50.0);
    const std::size_t burst = spray.clods().size();
    for (int i = 0; i < 360; ++i) {
        spray.step(track, {}, kStep);
    }
    check(burst > 80 && spray.clods().size() > 30 && spray.clods().size() < burst, "sparks should die and splinters lie");
}

}  // namespace

// Two meshes that share an edge, and what refining them must keep.
void test_refine() {
    using namespace dh;
    const auto area = [](const std::vector<damage::Float3>& points, const std::vector<int>& triangles, bool& turned) {
        double sum = 0.0;
        for (std::size_t t = 0; t < triangles.size(); t += 3) {
            const auto at = [&](std::size_t k) { const damage::Float3& p = points[static_cast<std::size_t>(triangles[t + k])]; return Vec3{p.x, p.y, p.z}; };
            const Vec3 across = (at(1) - at(0)).cross(at(2) - at(0));
            turned = turned || across.x <= 0.0;
            sum += across.length() * 0.5;
        }
        return sum;
    };
    struct Mesh {
        std::vector<damage::Float3> points, normals;
        std::vector<int> triangles{0, 1, 2};
    };
    Mesh one{{{0.0f, 0.0f, -2.0f}, {0.0f, 0.31f, -1.2f}, {0.0f, 0.6f, -2.0f}}, std::vector<damage::Float3>(3, {1.0f, 0.0f, 0.0f})};
    Mesh other{{{0.0f, 0.31f, -1.2f}, {0.0f, 0.0f, -2.0f}, {0.0f, -0.05f, 0.4f}}, std::vector<damage::Float3>(3, {1.0f, 0.0f, 0.0f})};
    std::swap(other.triangles[1], other.triangles[2]);
    std::swap(one.triangles[1], one.triangles[2]);
    bool turned = false, before = false;
    const double was = area(one.points, one.triangles, before) + area(other.points, other.triangles, before);
    const std::size_t had = one.points.size();
    const std::vector<Midway> added = refine(one.points, one.normals, one.triangles);
    refine(other.points, other.normals, other.triangles);
    check(!before && one.points.size() == had + added.size() && one.points.size() == one.normals.size() && added.size() > 20, "refining adds no corners, or loses count");
    const double now = area(one.points, one.triangles, turned) + area(other.points, other.triangles, turned);
    check(std::abs(now - was) < 1e-4 && !turned, "refining changes the shape, or turns triangles over");
    // Along the edge they share, both have the same corners.
    const auto shared = [](const Mesh& mesh) {
        std::vector<float> out;
        for (const damage::Float3& p : mesh.points) {
            const double t = (p.z + 2.0) / 0.8;
            if (t > -1e-4 && t < 1.0 + 1e-4 && std::abs(p.y - 0.31 * t) < 1e-5) {
                out.push_back(p.z);
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    check(shared(one).size() > 5 && shared(one) == shared(other), "a gap opens between two meshes");
    std::vector<damage::Float3> points{{0.0f, 0.0f, 0.0f}, {0.0f, 0.05f, 0.0f}, {0.0f, 0.0f, 0.05f}}, normals = points;
    std::vector<int> triangles{0, 1, 2};
    check(refine(points, normals, triangles).empty() && triangles == std::vector<int>({0, 1, 2}), "small triangles are split as well");
}

void test_brake_lights() {
    vehicle::DriverInput pedals;
    check(!braking(pedals, 1), "brake lights with no foot on the brake");
    pedals.throttle = 1.0;
    check(!braking(pedals, 2) && braking(pedals, -1), "an automatic in reverse stops with the throttle");
    pedals.gear = -1;
    check(!braking(pedals, -1), "with the manual the pedals are what they are");
    pedals = {};
    pedals.brake = 0.4;
    check(braking(pedals, 3) && !braking(pedals, -1), "no brake lights for a braking car, or for one that backs up");
    pedals.gear = -1;
    check(braking(pedals, -1), "no brake lights for a manual that brakes in reverse");
}

int main() {
    test_refine();
    test_brake_lights();
    test_gears();
    test_track();
    test_cars();
    test_drive("clay", 1);
    test_drive("asphalt", 7);
    test_drive("snow", 8);
    test_lean();
    test_laps(vehicle::Paving::Clay, "clay", 22.0, 32.0);
    test_laps(vehicle::Paving::Asphalt, "asphalt", 20.0, 30.0);
    test_laps(vehicle::Paving::Snow, "snow", 28.0, 42.0);
    test_eight();
    test_laps(vehicle::Paving::Clay, "clay 8", 22.0, 34.0, Shape::Eight);
    test_laps(vehicle::Paving::Asphalt, "asphalt 8", 20.0, 32.0, Shape::Eight);
    test_laps(vehicle::Paving::Snow, "snow 8", 28.0, 44.0, Shape::Eight);
    test_road();
    test_road(true);
    test_laps(vehicle::Paving::Clay, "clay", 60.0, 125.0, Shape::County);
    test_laps(vehicle::Paving::Asphalt, "asphalt", 60.0, 125.0, Shape::County);
    test_laps(vehicle::Paving::Snow, "snow", 60.0, 150.0, Shape::County);
    test_laps(vehicle::Paving::Clay, "clay", 28.0, 46.0, Shape::Road);
    test_laps(vehicle::Paving::Asphalt, "asphalt", 26.0, 44.0, Shape::Road);
    test_laps(vehicle::Paving::Snow, "snow", 34.0, 58.0, Shape::Road);
    test_rain();
    test_laps(vehicle::Paving::Clay, "wet clay", 23.0, 36.0, Shape::Oval, true);
    test_laps(vehicle::Paving::Asphalt, "wet asph", 22.0, 35.0, Shape::Oval, true);
    test_laps(vehicle::Paving::Clay, "wet clay 8", 23.0, 38.0, Shape::Eight, true);
    test_laps(vehicle::Paving::Asphalt, "wet asph 8", 22.0, 37.0, Shape::Eight, true);
    test_laps(vehicle::Paving::Clay, "wet clay", 28.0, 50.0, Shape::Road, true);
    test_laps(vehicle::Paving::Asphalt, "wet asph", 27.0, 48.0, Shape::Road, true);
    test_engines();
    test_throttle();
    test_directions();
    test_battered();
    test_race_rules();
    test_race(vehicle::Paving::Clay, "wet clay", Shape::Oval, 0.0, true);
    test_race(vehicle::Paving::Asphalt, "wet asph", Shape::Oval, 0.0, true);
    test_race(vehicle::Paving::Clay, "clay");
    test_race(vehicle::Paving::Asphalt, "asphalt");
    test_race(vehicle::Paving::Snow, "snow");
    test_race(vehicle::Paving::Clay, "clay 8", Shape::Eight);
    test_race(vehicle::Paving::Asphalt, "asphalt 8", Shape::Eight);
    test_race(vehicle::Paving::Snow, "snow 8", Shape::Eight);
    test_race(vehicle::Paving::Clay, "clay road", Shape::Road);
    test_race(vehicle::Paving::Asphalt, "asphalt road", Shape::Road);
    test_race(vehicle::Paving::Snow, "snow road", Shape::Road);
    test_race(vehicle::Paving::Clay, "wet clay road", Shape::Road, 0.0, true);
    test_race(vehicle::Paving::Asphalt, "wet asph road", Shape::Road, 0.0, true);
    test_rough();
    test_glass();
    test_turns_round();
    test_spray();
    test_wreck();
    std::printf(failures == 0 ? "all port checks passed\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
