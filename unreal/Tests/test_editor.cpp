// SPDX-License-Identifier: GPL-3.0-or-later
// Tracks that players draw: what's wrong with the bad ones is said, and what
// isn't wrong can be raced, on any surface, with room for everything that
// stands round it.
//
//   editor_tests FILE [SEED]     also writes the drawings it tried, as an SVG
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "dh/port/arcade.hpp"
#include "dh/port/land.hpp"
#include "dh/port/line_driver.hpp"
#include "dh/port/own_track.hpp"
#include "dh/port/race.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/road.hpp"
#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 25) {
        std::printf("FAIL %s\n", what.c_str());
    }
}

OwnTrack of(std::vector<OwnTrack::Corner> corners, int width = 18, int start = 0) {
    OwnTrack it = OwnTrack::fresh("Test");
    it.corners = std::move(corners);
    it.width = width;
    it.start = start;
    return it;
}

bool says(const OwnTrack& track, const std::string& part) {
    const TrackLook look = look_over(track);
    return std::any_of(look.troubles.begin(), look.troubles.end(), [&](const TrackLook::Trouble& it) { return it.text.find(part) != std::string::npos; });
}

void test_troubles() {
    check(look_over(OwnTrack::fresh("New")).good(), "a new one can't be raced");
    check(says(of({}), "at least three"), "none at all");
    check(says(of({{0, 0, 30}, {100, 0, 30}}), "at least three"), "two corners");
    check(says(of({{0, 0, 30}, {100, 0, 30}, {200, 0, 30}}), "doubles back") || says(of({{0, 0, 30}, {100, 0, 30}, {200, 0, 30}}), "go round"), "all in a line");
    check(says(of({{0, 0, 30}, {0, 0, 30}, {0, 0, 30}}), "on top"), "all in one place");
    check(says(of({{100, 110, 45}, {100, 110, 45}, {100, -110, 45}, {-100, -110, 45}, {-100, 110, 45}}), "Corners 1 and 2"), "two in one place");
    check(says(of({{30, 30, 30}, {30, -30, 30}, {-30, -30, 30}, {-30, 30, 30}}), "too short"), "a tiny one");
    check(says(of({{40, 40, 30}, {40, -40, 30}, {-40, -40, 30}, {-40, 40, 30}}), "straight of 60 m"), "nowhere to start");
    check(says(of({{150, 100, 40}, {-150, -100, 40}, {150, -100, 40}, {-150, 100, 40}}), "too near"), "an eight");
    check(says(of({{150, 100, 20}, {150, -100, 20}, {-150, -100, 20}, {-150, 0, 20}, {90, 0, 20}, {90, 20, 20}, {-150, 20, 20}, {-150, 100, 20}}), "too near") ||
              says(of({{150, 100, 20}, {150, -100, 20}, {-150, -100, 20}, {-150, 0, 20}, {90, 0, 20}, {90, 20, 20}, {-150, 20, 20}, {-150, 100, 20}}), "no room"),
          "two stretches side by side");
    check(says(of({{150, 100, 40}, {150, -100, 40}, {140, -110, 40}, {-150, -100, 40}, {-150, 100, 40}}), "no room"), "a bend with no room");
    // There's a ring to show where.
    const TrackLook eight = look_over(of({{150, 100, 40}, {-150, -100, 40}, {150, -100, 40}, {-150, 100, 40}}));
    check(std::any_of(eight.troubles.begin(), eight.troubles.end(), [](const TrackLook::Trouble& it) { return it.somewhere && std::hypot(it.spot.x, it.spot.z) < 30.0; }), "it doesn't say where it crosses");
    check(build_road(of({{150, 100, 40}, {-150, -100, 40}, {150, -100, 40}, {-150, 100, 40}})) == nullptr, "a road that can't be built");
    check(!OvalTrack::own(of({})).made && OvalTrack::own(of({})).road, "without a track there's no track");
    // One on a straight line is no trouble, and does nothing.
    const OwnTrack square = OwnTrack::fresh("Square");
    OwnTrack more = square;
    more.corners.insert(more.corners.begin() + 1, {100, 20, 40});
    check(look_over(more).good() && std::abs(look_over(more).lap - look_over(square).lap) < 1e-9, "a corner on a straight");
    // From a file that somebody has been at.
    OwnTrack wild = of({{100000, -7, 9000}, {5, 6, -3}}, 900, 77);
    wild.banking = -4;
    wild.scenery = 11;
    wild.name = std::string(300, 'x') + "\n";
    wild.corners.resize(500);
    wild.tidy();
    check(wild.corners.size() == static_cast<std::size_t>(OwnTrack::kMostCorners) && wild.corners[0].x == OwnTrack::kReach && wild.corners[0].radius == OwnTrack::kMostRadius &&
              wild.corners[1].radius == OwnTrack::kLeastRadius && wild.width == OwnTrack::kMostWidth && wild.banking == 0 && wild.scenery == 2 && wild.start == 0 && wild.name.size() <= 40,
          "it isn't tidied");
    look_over(wild);
}

bool alike(const OvalTrack& a, const OvalTrack& b, double within) {
    if (std::abs(a.lap_length() - b.lap_length()) > within) {
        return false;
    }
    for (double along = 0.0; along < a.lap_length(); along += 7.0) {
        if ((a.point_at(along) - b.point_at(along)).length() > within) {
            return false;
        }
    }
    return true;
}

// All over the place, wherever there's room.
OwnTrack dressed(OwnTrack track, std::mt19937& dice, int count) {
    const auto roll = [&](double from, double to) { return from + (to - from) * (dice() / 4294967296.0); };
    TrackDrawing it(track);
    for (int tried = 0; static_cast<int>(it.track().props.size()) < count && tried < count * 20; ++tried) {
        const int at = it.add_prop(static_cast<int>(roll(0.0, static_cast<double>(PropIs::Count) - 0.01)), roll(-290.0, 290.0), roll(-290.0, 290.0));
        if (!it.look().good()) {
            it.remove_prop(at);
        }
    }
    return it.track();
}

void test_props() {
    const std::vector<PropKind>& kinds = props();
    check(kinds.size() == static_cast<std::size_t>(PropIs::Count) && std::string(kinds[3].key) == "tree" && std::string(kinds[12].key) == "tower", "the kinds of things");
    // Beside the road it's good, on it or in the wall it isn't, and which one it is gets said.
    OwnTrack plain = OwnTrack::examples()[1];
    plain.props.clear();
    {
        OwnTrack one = plain, other = plain;
        one.props = {{0, 1, 2, 3}, {6, 4, 5, 6}, {0, 1, 2, 4}};
        other.props = {{0, 1, 2, 4}, {0, 1, 2, 3}, {6, 4, 5, 6}};
        check(!(one == other) && one.same(other) && other.same(one) && !one.same(plain), "the same things in another order");
        other.props[1].turn = 4;
        check(!one.same(other), "not the same things");
    }
    TrackDrawing it(plain);
    const TrackLook look = it.look();
    for (int what = 0; what < static_cast<int>(PropIs::Count); ++what) {
        const PropKind& kind = kinds[static_cast<std::size_t>(what)];
        for (std::size_t i = 0; i + 1 < look.line.size(); i += 37) {
            const MapPoint a = look.line[i], b = look.line[i + 1];
            const double long_ = std::hypot(b.x - a.x, b.z - a.z);
            if (long_ < 0.1) {
                continue;
            }
            const MapPoint aside{-(b.z - a.z) / long_, (b.x - a.x) / long_};
            for (const double side : {-1.0, 1.0}) {
                const double wall = plain.width * 0.5 + 0.7;
                TrackDrawing one(plain);
                const int at = one.add_prop(what, a.x + aside.x * side * (wall + kind.room - 1.6), a.z + aside.z * side * (wall + kind.room - 1.6));
                check(at == 0 && !one.look().good() && one.look().troubles.size() == 1 && one.look().troubles[0].things == std::vector<int>{0}, std::string(kind.key) + " in the wall");
                check(!build_road(one.track()), "a road with something on it");
                one.move_prop(0, a.x + aside.x * side * (wall + kind.room + 1.6), a.z + aside.z * side * (wall + kind.room + 1.6));
                const double now = to_road(look, {static_cast<double>(one.track().props[0].x), static_cast<double>(one.track().props[0].z)});
                check(one.look().good() == (now >= wall + kind.room + 0.05), std::string(kind.key) + " beside the wall");
                // It looks at the road.
                const double turn = one.track().props[0].turn * kPi / 180.0;
                check(std::sin(turn) * aside.x * -side - std::cos(turn) * aside.z * -side > 0.9 || now > wall + 20.0 || kind.room > 6.0, std::string(kind.key) + " looks away from the road");
            }
        }
    }
    check(it.add_prop(0, 0.0, 0.0) == 0 && it.add_prop(4, 3.0, 1.0) == 1 && it.add_prop(99, 0.0, 0.0) == -1, "putting them down");
    check(it.prop_near(2.4, 1.0, 1.0) == 1 && it.prop_near(0.2, 0.1, 1.0) == 0 && it.prop_near(40.0, 0.0, 5.0) == -1, "the wrong one's near");
    it.remember();
    const int from = it.track().props[1].turn;
    it.turn_prop(1, 15);
    check(it.track().props[1].turn % 15 == 0 && std::abs(std::remainder(it.track().props[1].turn - from, 360.0)) <= 15.0 && it.track().props[1].turn != from, "a turn");
    for (int i = 0; i < 23; ++i) {
        it.turn_prop(1, 15);
    }
    const int round = it.track().props[1].turn;
    it.turn_prop(1, 15);
    it.turn_prop(1, -15);
    check(it.track().props[1].turn == round && round >= 0 && round < 360, "to and fro");
    check(it.undo() && it.track().props[1].turn == from, "undoing a turn");
    check(it.remove_prop(0) && it.track().props.size() == 1 && it.track().props[0].what == 4 && !it.remove_prop(5), "taking one away");
    while (it.add_prop(1, 0.0, 0.0) >= 0) {
    }
    check(it.track().props.size() == static_cast<std::size_t>(OwnTrack::kMostProps), "too many things");
    OwnTrack wild = plain;
    wild.props = {{-1, 0, 0, 0}, {13, 0, 0, 0}, {2, 9999, -9999, -30}, {2, 0, 0, 725}};
    wild.tidy();
    check(wild.props == std::vector<OwnTrack::Prop>{{2, 290, -290, 330}, {2, 0, 0, 5}}, "things aren't tidied");
    // From a file of the other game's, down to the centimetre: rounded, it still fits.
    std::mt19937 dice(3);
    const auto roll = [&](double low, double high) { return low + (high - low) * (dice() / 4294967296.0); };
    int fitted = 0;
    for (int i = 0; i < 3000; ++i) {
        const double x = roll(-250.0, 250.0), z = roll(-250.0, 250.0);
        const int what = static_cast<int>(roll(0.0, kTheirProps - 0.01));
        const double need = plain.width * 0.5 + 0.7 + kinds[static_cast<std::size_t>(what)].room, there = to_road(look, {x, z});
        if (there < need || there > need + 1.5) {
            continue;
        }
        ++fitted;
        const OwnTrack::Prop one = whole_prop(look, plain.width, what, x, z, -90.4);
        check(std::abs(one.x - x) <= 1.0 && std::abs(one.z - z) <= 1.0 && one.turn == 270, "a thing from a file is somewhere else");
        check(to_road(look, {static_cast<double>(one.x), static_cast<double>(one.z)}) >= need, "a thing from a file is in the wall");
    }
    check(fitted > 40, "hardly any tried");
    // The map and the world, there and back, and the same way round.
    for (const OwnTrack& each : OwnTrack::examples()) {
        const TrackLay lay(look_over(each));
        const MapPoint p{37.0, -121.0}, q = lay.to_map(lay.to_world(p));
        check(std::hypot(p.x - q.x, p.z - q.z) < 1e-9, "the map and back");
        const MapPoint a = lay.to_world(p), b = lay.to_world({47.0, -121.0});
        const double yaw = lay.yaw(90);  // looks to the right on the map
        check(std::abs(-std::sin(yaw) - (b.x - a.x) / 10.0) < 1e-9 && std::abs(-std::cos(yaw) - (b.z - a.z) / 10.0) < 1e-9, "it's turned in the world");
    }
    // They change nothing about the road, and the rest makes way.
    const OwnTrack full = dressed(plain, dice, 200);
    check(full.props.size() == 200 && alike(OvalTrack::own(plain), OvalTrack::own(full), 1e-12), "the road's another one with things beside it");
    const std::shared_ptr<const Road> road = build_road(full);
    check(road && road->placed().size() == 200 && road->clear(road->wheel().x, road->wheel().z, 19.0) && (!road->has_yard() || road->clear(road->yard().x, road->yard().z, 36.0)), "the wheel's in the way");
}

// Everything that has to be right for a race, on any track the checks let through.
void test_shape(const OwnTrack& drawn, const std::string& name) {
    const TrackLook look = look_over(drawn);
    check(look.good(), name + ": " + (look.good() ? "" : look.troubles[0].text));
    if (!look.good()) {
        return;
    }
    const OvalTrack track = OvalTrack::own(drawn, vehicle::Paving::Asphalt);  // the steepest
    const Road& course = track.course();
    const double lap = track.lap_length(), half = track.track_width * 0.5, wall = half + track.wall_thickness * 0.5;
    check(track.made && std::abs(lap - look.lap) < 0.5, name + ": " + std::to_string(lap) + " m rather than " + std::to_string(look.lap));
    double turned = 0.0;
    for (double along = 0.0; along < lap; along += 0.5) {
        const std::string where = name + " at " + std::to_string(along);
        const Pose here = track.pose_at(along), next = track.pose_at(along + 0.5);
        check(std::abs((next.origin - here.origin).length() - 0.5) < 0.004, where + ": a jump of " + std::to_string((next.origin - here.origin).length()) + ", lap " + std::to_string(lap));
        check(here.right.dot(next.right) > 0.999 && here.up.dot(next.up) > 0.999, where + ": a kink");
        turned += here.back.cross(next.back).y;
        for (const double lateral : {-half - 0.5, 0.0, half + 0.5}) {
            const Vec3 at = track.point_at(along, lateral);
            const TrackCoords back = track.coords(at);
            check(std::abs(std::remainder(back.along - along, lap)) < 1e-5 && std::abs(back.lateral - lateral) < 1e-5, where + ": coords");
            const double bump = track.point_at(along + 2.0, lateral).y - 2.0 * track.point_at(along + 1.0, lateral).y + at.y;
            check(std::abs(lateral) > half || std::abs(bump) < 0.035, where + ": a bump of " + std::to_string(bump));
        }
        check(std::abs(course.line(along)) < half - 4.4, where + ": the racing line's up the wall");
        check(std::abs(course.line(along + 1.0) - course.line(along)) < 0.6, where + ": a jump in the racing line");
    }
    check(std::abs(turned - 2.0 * kPi) < 0.02, name + ": round the wrong way, or not once");
    check(std::abs(track.pose_at(0.0).back.x) < 1e-9 && track.pose_at(0.0).back.z > 0.0, name + ": the start isn't along z");
    // Eight cars have the straight to themselves. The last of sixteen may stand in the bend.
    for (int slot = 0; slot < 8; ++slot) {
        const TrackCoords at = grid_slot(track, slot, 8);
        check(std::abs(track.pose_at(at.along).back.x) < 1e-6, name + ": the grid's in a bend");
    }
    for (const double lateral : {wall, -wall}) {
        const std::vector<Outline> lines = outlines(track, lateral);
        check(lines.size() == 1, name + ": one wall on either side");
        const std::vector<double> stops = lines[0].stops();
        check((lines[0].at(stops.front()).origin - lines[0].at(stops.back()).origin).length() < 1e-3, name + ": a wall with a gap");
        for (std::size_t i = 1; i < stops.size(); ++i) {
            const Pose at = lines[0].at(stops[i]);
            check((at.origin - lines[0].at(stops[i - 1]).origin).length() < 3.0, name + ": a wall with a jump");
            check(std::abs(track.coords(at.origin).lateral) > wall - 1e-5, name + ": a wall on the track");
        }
    }
    const Outline inside = outlines(track, -track.crest() - 2.0)[0];
    std::vector<Vec3> ring;
    double area = 0.0, filled = 0.0;
    for (const double stop : inside.stops()) {
        ring.push_back(inside.at(stop).origin);
        ring.back().y = 0.0;
    }
    ring.pop_back();
    for (std::size_t i = 0; i < ring.size(); ++i) {
        area += ring[i].cross(ring[(i + 1) % ring.size()]).y * 0.5;
    }
    for (const std::array<int, 3>& it : fill(ring)) {
        const Vec3 &a = ring[static_cast<std::size_t>(it[0])], &b = ring[static_cast<std::size_t>(it[1])], &c = ring[static_cast<std::size_t>(it[2])];
        filled += std::abs((b - a).cross(c - a).y) * 0.5;
    }
    check(std::abs(filled - area) < 0.02, name + ": a hole in the infield");

    // What stands round it keeps off it, and off each other.
    std::vector<Vec3> middle;
    for (double along = 0.0; along < lap; along += 1.0) {
        middle.push_back(track.point_at(along));
    }
    const auto off = [&](const Vec3& at) {
        double least = 1e9;
        for (const Vec3& each : middle) {
            least = std::min(least, std::hypot(each.x - at.x, each.z - at.z));
        }
        return least - half - track.wall_thickness;
    };
    for (const OvalTrack::Stand& stand : track.stands()) {
        check(stand.length >= 20.0, name + ": a stand of " + std::to_string(stand.length) + " m");
        for (double at = -0.5; at <= 0.5; at += 0.125) {
            check(off(stand.at.to_world({half + 3.0, 0.0, at * stand.length})) > 2.0 && off(stand.at.to_world({half + 12.0, 0.0, at * stand.length})) > 9.0, name + ": the stand's on the track");
        }
    }
    for (int row = 0; row < Land::kParkingRows; ++row) {
        for (double z = Land::kParkingFrom; z <= Land::kParkingTo; z += 3.0) {
            check(off({Land::parking(track) + row * Land::kParkingRow, 0.0, z}) > 15.0, name + ": they've parked on the track");
        }
    }
    const Vec3 wheel = Land::wheel(track);
    for (const double x : {-17.0, 0.0, 17.0}) {
        check(off(wheel + Vec3{x, 0.0, 0.0}) > 4.0, name + ": the big wheel's on the track");
    }
    if (course.has_yard()) {
        check(off(course.yard()) > 44.0 && (course.yard() - wheel).length() > 60.0, name + ": the farm's on the track");
    }
    const Arcade game(track, 8, 1);
    check(game.crates().size() >= 5, name + ": no crates");
    for (double along = 0.0; along < lap; along += 2.0) {
        const double now = track.corner_speed_limit(along, course.line(along)), then = track.corner_speed_limit(along + 0.5, course.line(along + 0.5));
        check(now > 30.0 || (now > 9.0 && now * now - then * then < 30.0), name + ": too late to brake at " + std::to_string(along));
    }
}

// Anything goes, within reason: corners round a middle, some pulled in.
OwnTrack random_track(std::mt19937& dice) {
    const auto roll = [&](double from, double to) { return from + (to - from) * (dice() / 4294967296.0); };
    const int count = 3 + static_cast<int>(roll(0.0, 11.99));
    const double size = roll(70.0, 235.0);
    std::vector<OwnTrack::Corner> corners;
    double angle = roll(0.0, 6.28);
    for (int i = 0; i < count; ++i) {
        const double r = size * roll(0.4, 1.05);
        corners.push_back({static_cast<int>(r * std::cos(angle)), static_cast<int>(r * std::sin(angle)), static_cast<int>(roll(16.0, 90.0))});
        angle += 2.0 * kPi / count * roll(0.7, 1.3);
    }
    if (roll(0.0, 1.0) < 0.5) {
        std::reverse(corners.begin(), corners.end());
    }
    OwnTrack it = of(corners, static_cast<int>(roll(16.0, 26.99)), roll(0.0, 1.0) < 0.6 ? 0 : 1 + static_cast<int>(roll(0.0, count - 0.01)));
    it.banking = static_cast<int>(roll(0.0, 10.99));
    it.scenery = static_cast<int>(roll(0.0, 2.99));
    return it;
}

std::vector<OwnTrack> some_tracks(int wanted, std::uint32_t seed) {
    std::mt19937 dice(seed);
    std::vector<OwnTrack> all;
    int tried = 0;
    while (static_cast<int>(all.size()) < wanted && tried < wanted * 100) {
        ++tried;
        OwnTrack it = random_track(dice);
        if (look_over(it).good()) {
            it.name = "random " + std::to_string(all.size()) + " of " + std::to_string(tried);
            all.push_back(it);
        }
    }
    std::printf("%zu good tracks among %d random ones\n", all.size(), tried);
    check(static_cast<int>(all.size()) == wanted, "hardly any track can be raced");
    return all;
}

// The same shape is the same track, whichever way round and up it's drawn.
void test_turned() {
    OwnTrack one = OwnTrack::examples()[0];
    one.start = 0;
    const OvalTrack as_it_is = OvalTrack::own(one);
    OwnTrack turned = one, backwards = one;
    for (OwnTrack::Corner& it : turned.corners) {
        it = {-it.z, it.x, it.radius};
    }
    for (OwnTrack::Prop& it : turned.props) {
        it = {it.what, -it.z, it.x, (it.turn + 90) % 360};
    }
    std::reverse(backwards.corners.begin(), backwards.corners.end());
    const OvalTrack other = OvalTrack::own(turned);
    check(alike(as_it_is, other, 1e-6), "a quarter turn makes another track");
    for (std::size_t i = 0; i < one.props.size(); ++i) {
        const Road::Placed &a = as_it_is.made->placed()[i], &b = other.made->placed()[i];
        check((a.at - b.at).length() < 1e-6 && std::abs(std::remainder(a.yaw - b.yaw, 2.0 * kPi)) < 1e-6, "a quarter turn puts things elsewhere");
    }
    check(look_over(backwards).turned_round != look_over(one).turned_round, "it doesn't say which way round");
    // The other way its start may be on the other of two equal straights, but it's as long.
    check(std::abs(OvalTrack::own(backwards).lap_length() - as_it_is.lap_length()) < 1e-6, "backwards is another track");
    for (int start = 1; start <= static_cast<int>(one.corners.size()); ++start) {
        one.start = start;
        const TrackLook look = look_over(one);
        check(look.straight == start - 1, "the start isn't where it was put");
        if (look.good()) {
            test_shape(one, "horseshoe from " + std::to_string(start));
        }
    }
}

struct Lap {
    bool round = false;
    double time = 0.0, strayed = 0.0, where = 0.0, speed = 0.0;
};

Lap drive(const OvalTrack& track, BodyStyle style) {
    constexpr double kStep = 1.0 / 120.0;
    TestCar car(style, 1);
    car.track = &track;
    car.track_ground = track.ground();
    car.body.pose = track.pose_at(20.0, -2.16);
    car.body.pose.origin += car.body.pose.up * 0.72;
    car.body.center_of_mass = car.body.pose.to_world(car.setup.center_of_mass);
    LineDriver driver;
    LapClock clock = {};
    Lap it;
    for (int i = 0; i < 120 * 400 && clock.laps() < 2; ++i) {
        car.tick(driver.update(track, car.chassis, car.body), kStep);
        const TrackCoords at = track.coords(car.body.pose.origin, clock.along());
        clock.update(at.along, track.lap_length(), kStep);
        if (std::abs(at.lateral) > it.strayed && it.strayed < track.track_width * 0.5 - 0.9) {
            it.where = at.along;
            it.speed = car.chassis.ground_speed();
        }
        it.strayed = std::max(it.strayed, std::abs(at.lateral));
    }
    it.round = clock.laps() == 2;
    it.time = clock.last_lap();
    return it;
}

void test_driving(const std::vector<OwnTrack>& tracks) {
    const char* names[] = {"clay", "asphalt", "snow", "wet clay"};
    const BodyStyle cars[] = {BodyStyle::Sedan, BodyStyle::Van, BodyStyle::Muscle};
    int each = 0, wide = 0;
    for (int p = 0; p < 4; ++p) {
        double quickest = 1e9, slowest = 0.0;
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            OvalTrack track = OvalTrack::own(tracks[i], static_cast<vehicle::Paving>(p % 3));
            track.raining = p == 3;
            const Lap it = drive(track, cars[each++ % 3]);
            const double speed = track.lap_length() / std::max(it.time, 1.0);
            check(it.round, tracks[i].name + " on " + names[p] + ": didn't get round");
            if (it.strayed > track.track_width * 0.5 - 0.9) {
                ++wide;
                std::printf("%s on %s: %.1f m off at %.0f, with %.0f mph\n", tracks[i].name.c_str(), names[p], it.strayed, it.where, it.speed * 2.23694);
            }
            quickest = std::min(quickest, 1.0 / speed);
            slowest = std::max(slowest, 1.0 / speed);
        }
        std::printf("%-8s: %.0f to %.0f mph on average over a lap\n", names[p], 2.23694 / slowest, 2.23694 / quickest);
    }
    // There are no walls here to catch them. One of these may be a track that nobody would race on.
    check(wide <= 2, std::to_string(wide) + " of them went into the wall");
}

void test_stand_makes_way() {
    // Something where the stand would be: then there's none.
    for (const OwnTrack& each : OwnTrack::examples()) {
        const OvalTrack before = OvalTrack::own(each);
        const std::vector<OvalTrack::Stand> stands = before.stands();
        if (stands.empty() || stands[0].length <= 0.0) {
            check(false, each.name + " has no stand");
            continue;
        }
        const TrackLay lay(look_over(each));
        const Vec3 in = stands[0].at.to_world({before.track_width * 0.5 + 9.0, 0.0, 4.0}), behind = stands[0].at.to_world({before.track_width * 0.5 + 24.0, 0.0, 4.0});
        TrackDrawing it(each);
        const MapPoint on = lay.to_map({in.x, in.z}), off = lay.to_map({behind.x, behind.z});
        it.add_prop(2, on.x, on.z);
        check(it.look().good() && OvalTrack::own(it.track()).made->stand_length() == 0.0, each.name + ": a booth in the stand");
        it.move_prop(static_cast<int>(it.track().props.size()) - 1, off.x, off.z);
        check(it.look().good() && OvalTrack::own(it.track()).made->stand_length() == before.made->stand_length(), each.name + ": a booth behind it");
    }
}

void test_drawing() {
    TrackDrawing it;
    const OwnTrack first = it.track();
    check(it.look().good() && !it.undo() && !it.redo(), "a new drawing");
    // A corner goes into the side it's nearest to.
    it.remember();
    const int added = it.add(140.0, 3.4);
    check(added == 1 && it.track().corners.size() == 5 && it.track().corners[1].x == 140 && it.track().corners[1].z == 3, "a new corner in the wrong place");
    check(it.corner_near(138.0, 1.0, 5.0) == 1 && it.corner_near(0.0, 0.0, 50.0) == -1, "the wrong corner's near");
    check(it.undo() && it.track() == first && it.redo() && it.track().corners.size() == 5 && it.undo(), "undo and redo");
    // A drag is one step.
    for (int i = 0; i < 20; ++i) {
        it.remember("move");
        it.move(0, 100.0 + i, 110.0);
    }
    check(it.track().corners[0].x == 119 && it.undo() && it.track() == first, "a drag is many steps");
    it.remember("move");
    it.move(0, 105.0, 110.0);
    it.settle();
    it.remember("move");
    it.move(0, 125.0, 110.0);
    check(it.undo() && it.track().corners[0].x == 105 && it.undo() && it.track() == first, "two drags are one step");
    it.remember();
    it.move(0, 9999.0, -9999.0);
    check(it.track().corners[0].x == OwnTrack::kReach && it.track().corners[0].z == -OwnTrack::kReach, "a corner off the map");
    it.take_back();
    check(it.track() == first && !it.undo(), "a change that came to nothing");
    // The line stays on its straight.
    it.start_near(-100.0, 0.0);
    check(it.track().start == 3 && it.look().straight == 2, "the line on another straight");
    it.add(0.0, 130.0);  // in the last side
    check(it.track().start == 3, "a corner after it moves the line");
    it.add(130.0, 0.0);
    check(it.track().start == 4 && it.look().straight == 3, "a corner before it moves the line");
    it.remove(1);
    check(it.track().start == 3, "the line isn't back");
    it.remove(2);
    check(it.track().start == 0, "the line's on a straight that's gone");
    while (it.remove(0)) {
    }
    check(it.track().corners.size() == static_cast<std::size_t>(OwnTrack::kLeastCorners), "too few corners");
    // Radii count from what there's room for.
    TrackDrawing wide;
    wide.widen_bend(0, 500);
    const double fitted = wide.look().radii[0];
    check(wide.track().corners[0].radius == OwnTrack::kMostRadius && fitted < 200.0, "no limit to a radius");
    wide.widen_bend(0, -5);
    check(wide.look().radii[0] < fitted - 1.0, "a press that shows nothing");
    for (int i = 0; i < 100; ++i) {
        wide.widen_bend(0, -5);
    }
    check(std::abs(wide.look().radii[0] - wide.look().narrow) < 0.51, "tighter than it may be");
    while (wide.add(-100.0, 0.0) >= 0) {
    }
    check(wide.track().corners.size() == static_cast<std::size_t>(OwnTrack::kMostCorners), "too many corners");
    wide.set("Name", 99, 99, 99);
    check(wide.track().width == OwnTrack::kMostWidth && wide.track().banking == OwnTrack::kMostBanking && wide.track().scenery == 2, "no limits");
}

// No hand at the mouse may bring it down: anything that can be done, in any order.
void test_hands() {
    std::mt19937 dice(5);
    const auto roll = [&](double from, double to) { return from + (to - from) * (dice() / 4294967296.0); };
    TrackDrawing it;
    int good = 0;
    const auto from = std::chrono::steady_clock::now();
    for (int i = 0; i < 4000; ++i) {
        const int corner = static_cast<int>(roll(0.0, static_cast<double>(it.track().corners.size()) - 0.01));
        it.remember(i % 3 ? "x" : "");
        const int thing = static_cast<int>(roll(0.0, static_cast<double>(it.track().props.size()) + 0.99));
        switch (dice() % 12U) {
            case 8: it.add_prop(static_cast<int>(roll(-1.0, 14.0)), roll(-400.0, 400.0), roll(-400.0, 400.0)); break;
            case 9: it.move_prop(thing, roll(-400.0, 400.0), roll(-400.0, 400.0)); break;
            case 10: it.turn_prop(thing, static_cast<int>(roll(-20.0, 20.0))); break;
            case 11: it.remove_prop(thing); break;
            case 0: it.add(roll(-300.0, 300.0), roll(-300.0, 300.0)); break;
            case 1: it.remove(corner); break;
            case 2: it.widen_bend(corner, static_cast<int>(roll(-20.0, 20.0))); break;
            case 3: it.start_near(roll(-300.0, 300.0), roll(-300.0, 300.0)); break;
            case 4: it.undo(); break;
            case 5: it.redo(); break;
            default: it.move(corner, roll(-300.0, 300.0), roll(-300.0, 300.0)); break;
        }
        OwnTrack tidy = it.track();
        tidy.tidy();
        check(tidy == it.track(), "a drawing beyond its limits");
        for (const MapPoint& each : it.look().line) {
            check(std::isfinite(each.x) && std::isfinite(each.z) && std::abs(each.x) < 2000.0 && std::abs(each.z) < 2000.0, "a line to nowhere");
        }
        good += it.look().good();
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
    std::printf("4000 strokes in any order: %d good on the way, %.2f ms each\n", good, took / 4.0);
    check(took < 20.0, "it's too slow to draw with");
}

void draw(const std::vector<OwnTrack>& tracks, const std::string& name) {
    std::ofstream out(name);
    const int across = 8;
    out << "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 " << across * 560 << " " << (tracks.size() + across - 1) / across * 560 << "'>\n";
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const TrackLook look = look_over(tracks[i]);
        out << "<g transform='translate(" << i % across * 560 + 280 << " " << i / across * 560 + 280 << ")'><polygon fill='none' stroke='#765' stroke-width='" << tracks[i].width << "' points='";
        for (const MapPoint& p : look.line) {
            out << p.x << "," << p.z << " ";
        }
        out << "'/><circle cx='" << look.line_at.x << "' cy='" << look.line_at.z << "' r='9' fill='red'/><path stroke='red' stroke-width='5' d='M" << look.line_at.x << " " << look.line_at.z << "l"
            << look.ahead.x * 30.0 << " " << look.ahead.z * 30.0 << "'/>";
        for (const OwnTrack::Prop& p : tracks[i].props) {
            const PropKind& kind = props()[static_cast<std::size_t>(p.what)];
            out << "<rect fill='#36c' x='" << -kind.wide * 0.5 << "' y='" << -kind.deep * 0.5 << "' width='" << kind.wide << "' height='" << kind.deep << "' transform='translate(" << p.x << " " << p.z << ") rotate(" << p.turn << ")'/>";
        }
        out << "</g>\n";
    }
    out << "</svg>\n";
}

}  // namespace

int main(int count, char** words) {
    for (const OwnTrack& each : OwnTrack::examples()) {
        OwnTrack tidy = each;
        tidy.tidy();
        check(tidy == each, each.name + " isn't within the limits");
        test_shape(each, each.name);
        const auto from = std::chrono::steady_clock::now();
        const std::shared_ptr<const Road> road = build_road(each);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        for (const TrackLook::Trouble& trouble : look_over(each).troubles) {
            for (const int i : trouble.things) {
                const OwnTrack::Prop& it = each.props[static_cast<std::size_t>(i)];
                check(false, each.name + ": on the track, the " + props()[static_cast<std::size_t>(it.what)].key + " at " + std::to_string(it.x) + ", " + std::to_string(it.z));
            }
        }
        if (!road) {
            continue;
        }
        for (std::size_t i = 0; i < each.props.size(); ++i) {
            const OwnTrack::Prop& it = each.props[i];
            for (std::size_t j = 0; j < i; ++j) {
                const OwnTrack::Prop& other = each.props[j];
                const auto half = [](const OwnTrack::Prop& p) { return std::min(props()[static_cast<std::size_t>(p.what)].wide, props()[static_cast<std::size_t>(p.what)].deep) * 0.5; };
                check(std::hypot(it.x - other.x, it.z - other.z) >= half(it) + half(other), each.name + ": two things in one place, at " + std::to_string(it.x) + ", " + std::to_string(it.z));
            }
        }
        std::printf("%s: a lap of %.0f m, %zu bends, %zu things beside it, built in %.0f ms\n", each.name.c_str(), look_over(each).lap, road->turns().size(), each.props.size(), took * 1000.0);
    }
    if (failures > 0) {
        std::printf("the tracks that come with the game aren't right: the rest builds on them\n");
        return 1;
    }
    test_troubles();
    test_drawing();
    test_hands();
    test_props();
    test_stand_makes_way();
    std::mt19937 dice(17);
    for (const OwnTrack& each : OwnTrack::examples()) {
        test_shape(dressed(each, dice, 60), each.name + " with things beside it");
    }
    test_turned();
    const std::vector<OwnTrack> many = some_tracks(150, count > 2 ? static_cast<std::uint32_t>(std::stoul(words[2])) : 11U);
    int stands = 0, wheels = 0, yards = 0;
    for (const OwnTrack& each : many) {
        test_shape(each, each.name);
        const Road& road = *OvalTrack::own(each).made;
        stands += road.stand_length() > 0.0;
        wheels += road.wheel().z > -road.reach_ahead();
        yards += road.has_yard();
    }
    std::printf("of %zu, %d have a stand, %d the big wheel inside and %d a farm there\n", many.size(), stands, wheels, yards);
    check(stands > 120, "hardly anybody comes to watch");
    std::vector<OwnTrack> driven = OwnTrack::examples();
    driven.insert(driven.end(), many.begin(), many.begin() + 40);
    test_driving(driven);
    if (count > 1) {
        driven.insert(driven.end(), many.begin() + 40, many.begin() + 61);
        draw(driven, words[1]);
    }
    std::printf(failures ? "%d checks failed\n" : "passed\n", failures);
    return failures ? 1 : 0;
}
