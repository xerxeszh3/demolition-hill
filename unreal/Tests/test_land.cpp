// SPDX-License-Identifier: GPL-3.0-or-later
// The landscapes round the tracks: that nothing stands where the race or the
// fair is, that everything has its feet on the ground, that the sun isn't
// hidden, and that everybody gets the same.
//
//   land_tests FOLDER     also draws a map of each
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "dh/port/land.hpp"
#include "dh/port/own_track.hpp"
#include "dh/port/road.hpp"

using namespace dh::port;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 25) {
        std::printf("FAIL %s\n", what.c_str());
    }
}

// With one of everything, right by the wall and further off, inside and out.
OvalTrack dressed(int which) {
    TrackDrawing it(OwnTrack::examples()[static_cast<std::size_t>(which)]);
    const std::vector<MapPoint> line = it.look().line;
    const double wall = it.track().width * 0.5 + 0.7;
    for (int what = 0; what < static_cast<int>(PropIs::Count); ++what) {
        for (int k = 0; k < 4; ++k) {
            for (std::size_t i = static_cast<std::size_t>(what * 7 + k * 60); i + 1 < line.size(); i += 5) {
                const MapPoint a = line[i], b = line[i + 1];
                const double long_ = std::hypot(b.x - a.x, b.z - a.z), away = (wall + props()[static_cast<std::size_t>(what)].room + (k < 2 ? 0.8 : 9.0)) * (k % 2 ? 1.0 : -1.0);
                if (long_ < 0.1) {
                    continue;
                }
                const int at = it.add_prop(what, a.x - (b.z - a.z) / long_ * away, a.z + (b.x - a.x) / long_ * away);
                if (it.look().good()) {
                    break;
                }
                it.remove_prop(at);
            }
        }
    }
    check(it.track().props.size() > 45, "there's hardly room for anything");
    return OvalTrack::own(it.track(), dh::vehicle::Paving::Clay);
}

struct Layout {
    const char* name;
    OvalTrack track;
    std::vector<Thing> has;
};

// The largest and the smallest anybody can draw, in every landscape.
OvalTrack drawn(int which, bool large) {
    OwnTrack it = OwnTrack::fresh("Square");
    if (large) {
        it.corners = {{250, 250, 60}, {250, -250, 60}, {-250, -250, 60}, {-250, 250, 60}};
        it.width = OwnTrack::kMostWidth;
        it.start = 0;
    } else {
        it.corners = {{50, 60, 25}, {50, -60, 25}, {-50, -60, 25}, {-50, 60, 25}};
    }
    it.scenery = which;
    return OvalTrack::own(it);
}

std::vector<Layout> layouts() {
    const std::vector<Thing> farmland{Thing::Broadleaf, Thing::Shrub, Thing::Corn, Thing::Barn, Thing::Silo, Thing::House, Thing::Windpump, Thing::WaterTower, Thing::Pole};
    const std::vector<Thing> desert{Thing::Wreck, Thing::Container, Thing::YardCrane, Thing::Shack, Thing::Cactus, Thing::Shrub, Thing::Boulder, Thing::WaterTower, Thing::Pole};
    const std::vector<Thing> mountains{Thing::Spruce, Thing::Boulder, Thing::Cabin, Thing::Shrub, Thing::Pole};
    return {{"horseshoe", OvalTrack::own(OwnTrack::examples()[0]), farmland},
            {"rattlesnake", OvalTrack::own(OwnTrack::examples()[1]), desert},
            {"timberline", OvalTrack::own(OwnTrack::examples()[2]), mountains},
            {"horseshoe, dressed", dressed(0), farmland},
            {"rattlesnake, dressed", dressed(1), desert},
            {"timberline, dressed", dressed(2), mountains},
            {"small in farmland", drawn(0, false), farmland},
            {"small in the desert", drawn(1, false), desert},
            {"small in the mountains", drawn(2, false), mountains},
            {"large in farmland", drawn(0, true), farmland},
            {"large in the desert", drawn(1, true), desert},
            {"large in the mountains", drawn(2, true), mountains},
            {"oval", OvalTrack(), {Thing::Broadleaf, Thing::Shrub, Thing::Corn, Thing::Bale, Thing::Barn, Thing::Silo, Thing::House, Thing::Windpump, Thing::WaterTower, Thing::Pole}},
            {"eight", OvalTrack::figure_eight(), {Thing::Wreck, Thing::Container, Thing::YardCrane, Thing::Shack, Thing::Cactus, Thing::Shrub, Thing::Boulder, Thing::WaterTower, Thing::Pole}},
            {"road", OvalTrack::road_course(), {Thing::Spruce, Thing::Boulder, Thing::Cabin, Thing::Shrub, Thing::Pole}},
            {"county", OvalTrack::county_loop(), {Thing::Broadleaf, Thing::Shrub, Thing::Corn, Thing::Bale, Thing::Barn, Thing::Silo, Thing::House, Thing::Windpump, Thing::WaterTower, Thing::Pole}},
            {"arena", OvalTrack::derby_arena(), {Thing::Block, Thing::StreetLamp, Thing::QuayCrane, Thing::Ship, Thing::Container, Thing::Tank, Thing::Chimney, Thing::Broadleaf}}};
}

// How far whatever it is reaches from its middle, where that matters.
double reach(const Item& it) {
    switch (it.what) {
        case Thing::Broadleaf: return 4.0 * it.size.x;
        case Thing::Spruce: return 2.5 * it.size.x;
        case Thing::Wreck: return 2.6;
        case Thing::YardCrane: return 3.0;
        case Thing::Shrub: case Thing::Cactus: case Thing::Boulder: case Thing::Corn: return 0.8 * it.size.x;
        default: return 0.5 * std::hypot(it.size.x, it.size.z);
    }
}

void test(const Layout& layout) {
    const std::string name = layout.name;
    const auto from = std::chrono::steady_clock::now();
    const Land land(layout.track);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
    check(took < 4.0, name + ": takes " + std::to_string(took) + " s to lay out");

    // Level where the race is, and never a step further out than one could call a cliff.
    double highest = 0.0;
    for (double z = -Land::kReach; z <= Land::kReach; z += 35.0) {
        for (double x = -Land::kReach; x <= Land::kReach; x += 35.0) {
            const double y = land.height(x, z);
            check(std::isfinite(y) && y > -12.0 && y < 1600.0, name + ": height " + std::to_string(y));
            check(std::hypot(x, z) > land.level() || y == 0.0, name + ": not level by the track");
            highest = std::max(highest, y);
            const Cover on = land.cover(x, z);
            check(std::min({on.r, on.g, on.b, on.bare}) >= 0.0 && std::max({on.r, on.g, on.b, on.bare}) <= 1.0, name + ": no colour");
        }
    }
    for (double turn = 0.0; turn < 2.0 * kPi; turn += 0.01) {
        const double r = land.level() + 0.5;
        check(std::abs(land.height(std::sin(turn) * r, std::cos(turn) * r)) < 0.15, name + ": a step where the level ground ends");
    }

    std::vector<Vec3> middle;
    for (double along = 0.0; along < layout.track.lap_length(); along += 1.0) {
        middle.push_back(layout.track.point_at(along));
    }
    std::vector<int> count(static_cast<std::size_t>(Thing::Count), 0);
    double nearest = 1e9;
    int by_hand = 0;
    for (const Item& it : land.items()) {
        ++count[static_cast<std::size_t>(it.what)];
        const std::string what = name + ": thing " + std::to_string(static_cast<int>(it.what)) + " at " + std::to_string(it.at.x) + ", " + std::to_string(it.at.z);
        // Measured from the track itself, not by asking the land.
        double off = 1e9;
        for (const Vec3& at : middle) {
            off = std::min(off, std::hypot(it.at.x - at.x, it.at.z - at.z));
        }
        off -= layout.track.track_width * 0.5 + layout.track.wall_thickness;
        const double room = off - reach(it);
        if (it.by_hand) {
            ++by_hand;
            // It may be on the slope behind the wall, and a lamp hangs over the road.
            check(room > (it.what == Thing::Wreck || it.what == Thing::Container ? 0.0 : it.what == Thing::StreetLamp ? -1.0 : 0.05), what + " by hand is over the wall by " + std::to_string(room));
            check(it.at.y >= 0.0 && it.at.y < 6.0 && it.at.y < layout.track.point_at(layout.track.coords(it.at).along, layout.track.track_width * 0.5).y + 1.2, what + " by hand hangs in the air");
            check(it.kind >= 0 && it.kind < 6 && it.shade >= 0.0 && it.shade <= 1.0, what + " by hand looks wrong");
            continue;
        }
        if (layout.track.made && it.what != Thing::Pole && it.what != Thing::Bale) {
            check(layout.track.made->clear(it.at.x, it.at.z, 0.9 * std::min(reach(it), 3.0)), what + " doesn't make way");
        }
        nearest = std::min(nearest, room);
        check(room > 0.5, what + " is on the track");
        check(land.room(it.at.x, it.at.z) > 0.9 * reach(it), what + " is in the fair's way");
        const double ground = land.height(it.at.x, it.at.z);
        if (it.what == Thing::Ship) {
            check(ground < Land::kWater, what + " is aground");
        } else if (it.what == Thing::Wreck || it.what == Thing::Container) {
            check(it.at.y >= ground - 0.01, what + " is in the ground");
        } else {
            check(std::abs(it.at.y - ground) < 0.01, what + " isn't on the ground");
        }
        if (it.what != Thing::Ship && it.what != Thing::Boulder) {
            check(ground > Land::kWater, what + " is in the water");
        }
        check(it.size.x > 0.0 && it.size.y > 0.0 && it.size.z > 0.0 && it.shade >= 0.0 && it.shade <= 1.0 && it.kind >= 0 && it.kind < 6, what + " looks wrong");
    }
    std::printf("%s: level to %.0f m, up to %.0f m high, %zu things in %.2f s, nearest %.1f m off the track:", layout.name, land.level(), highest, land.items().size(), took, nearest);
    for (std::size_t i = 0; i < count.size(); ++i) {
        if (count[i]) {
            std::printf(" %zu:%d", i, count[i]);
        }
    }
    std::printf(" and %d by hand\n", by_hand);
    for (const Thing what : layout.has) {
        check(count[static_cast<std::size_t>(what)] > 0, name + ": lacks thing " + std::to_string(static_cast<int>(what)));
    }
    check(land.items().size() < 45000, name + ": too much to draw");
    const auto of = [&](Thing what) { return count[static_cast<std::size_t>(what)]; };
    if (land.scenery() == Scenery::Harbour || land.scenery() == Scenery::Desert) {
        check(of(Thing::Tent) + of(Thing::Camper) + of(Thing::Toilets) == 0, name + ": camps in a scrapyard or in town");
    } else {
        check(of(Thing::Tent) > 0 && of(Thing::Camper) > 0, name + ": nobody camps here");
        // Nothing grows through a tent.
        for (const Item& tent : land.items()) {
            if (tent.what != Thing::Tent) {
                continue;
            }
            for (const Item& it : land.items()) {
                check(it.what > Thing::Corn || it.by_hand || std::hypot(it.at.x - tent.at.x, it.at.z - tent.at.z) > 0.4 * tent.size.x, name + ": something grows through a tent");
            }
        }
    }

    // Grass close by: not in the way of a wheel on either side of a wall, nor where anything of the fair's stands.
    const auto sow = std::chrono::steady_clock::now();
    const std::vector<Tuft> lawn = land.lawn();
    const double sown = std::chrono::duration<double>(std::chrono::steady_clock::now() - sow).count();
    const bool green = (land.scenery() == Scenery::Farmland || land.scenery() == Scenery::Mountains) && !layout.track.arena;
    check(green ? lawn.size() > 2000 : lawn.empty(), name + ": " + std::to_string(lawn.size()) + " patches of grass");
    check(lawn.size() < 160000 && sown < 2.0, name + ": " + std::to_string(lawn.size()) + " patches of grass take " + std::to_string(sown) + " s");
    int inside = 0;
    for (std::size_t i = 0; i < lawn.size(); i += 7) {
        const Tuft& it = lawn[i];
        double off = 1e9;
        for (const Vec3& at : middle) {
            off = std::min(off, std::hypot(it.at.x - at.x, it.at.z - at.z));
        }
        off -= layout.track.track_width * 0.5 + layout.track.wall_thickness;
        const std::string what = name + ": grass at " + std::to_string(it.at.x) + ", " + std::to_string(it.at.z);
        check(off > 0.4, what + " grows on the road");
        check(land.room(it.at.x, it.at.z) > 0.5, what + " grows through the fair");
        check(it.at.y >= 0.0 && it.at.y < 6.0, what + " hangs in the air");
        check(it.high > 0.3 && it.high < 2.0 && it.kind >= 0 && it.kind < Land::kTurfs && it.shade >= 0.0 && it.shade <= 1.0, what + " looks wrong");
        inside += it.infield;
    }
    check(!green || inside > 100, name + ": hardly any grass in the infield");
    std::printf("  %zu patches of grass in %.2f s\n", lawn.size(), sown);

    // The sun as it sets (5 degrees up) and rises (9), the moon (17), and the afternoon's in snow (16):
    // the bearings and heights of DHSky.cpp.
    struct Light {
        const char* name;
        double bearing, up;
    };
    for (const Light& light : {Light{"the setting sun", -17.0, 5.0}, Light{"the rising sun", 142.0, 9.0}, Light{"the moon", -144.4, 17.3}, Light{"the sun", -30.0, 16.0}}) {
        const double x = std::sin(light.bearing * kPi / 180.0), z = -std::cos(light.bearing * kPi / 180.0);
        double most = 0.0;
        for (double r = land.level(); r < Land::kReach; r += 10.0) {
            most = std::max(most, std::atan2(land.height(x * r, z * r) - 2.0, r) * 180.0 / kPi);
        }
        check(most < light.up - 1.0, name + ": " + light.name + " is behind a hill " + std::to_string(most) + " degrees high");
    }

    // The same for everybody.
    const Land again(layout.track);
    bool same = again.items().size() == land.items().size();
    for (std::size_t i = 0; same && i < land.items().size(); ++i) {
        const Item &a = land.items()[i], &b = again.items()[i];
        same = a.what == b.what && a.at.x == b.at.x && a.at.y == b.at.y && a.at.z == b.at.z && a.yaw == b.yaw && a.kind == b.kind && a.shade == b.shade;
    }
    check(same, name + ": not the same the second time");
}

void draw(const Layout& layout, const std::string& folder) {
    const Land land(layout.track);
    constexpr int kSize = 1000;
    for (const double wide : {500.0, 2500.0, 9800.0}) {
        std::vector<unsigned char> pixels(kSize * kSize * 3);
        const double step = wide / kSize;
        for (int j = 0; j < kSize; ++j) {
            for (int i = 0; i < kSize; ++i) {
                const double x = (i - kSize / 2) * step, z = (j - kSize / 2) * step;
                const Cover on = land.cover(x, z);
                const double light = std::clamp(0.75 - 0.9 * (land.height(x + step, z) - land.height(x, z)) / step + 0.6 * (land.height(x, z + step) - land.height(x, z)) / step, 0.15, 1.8);
                double colour[] = {on.r, on.g, on.b};
                if (land.height(x, z) < Land::kWater) {
                    colour[0] = 0.02, colour[1] = 0.06, colour[2] = 0.1;
                } else if (land.height(x, z) > 0.0 && std::fmod(land.height(x, z), 50.0) < 1.0) {
                    colour[0] *= 0.6, colour[1] *= 0.6, colour[2] *= 0.6;
                }
                for (int c = 0; c < 3; ++c) {
                    pixels[(j * kSize + i) * 3 + c] = static_cast<unsigned char>(255.0 * std::sqrt(std::clamp(colour[c] * light * 1.8, 0.0, 1.0)));
                }
            }
        }
        for (const Item& it : land.items()) {
            const int half = std::max(0, static_cast<int>(reach(it) * 0.6 / step));
            const int ci = static_cast<int>(it.at.x / step) + kSize / 2, cj = static_cast<int>(it.at.z / step) + kSize / 2;
            const unsigned char colours[][3] = {{20, 70, 15}, {10, 50, 30}, {80, 110, 40}, {40, 160, 60}, {120, 120, 120}, {90, 160, 20}, {230, 190, 80}, {190, 40, 30}, {220, 220, 230}, {240, 240, 240}, {60, 60, 200}, {60, 60, 220},
                                                {150, 60, 30}, {230, 120, 30}, {250, 220, 0}, {120, 120, 160}, {140, 80, 40}, {190, 180, 170}, {240, 60, 60}, {230, 230, 240}, {250, 220, 0}, {200, 40, 40}, {255, 255, 160}, {0, 0, 0}, {250, 250, 250}, {200, 200, 255}, {30, 90, 200}};
            for (int j = std::max(cj - half, 0); j <= std::min(cj + half, kSize - 1); ++j) {
                for (int i = std::max(ci - half, 0); i <= std::min(ci + half, kSize - 1); ++i) {
                    std::copy_n(colours[static_cast<int>(it.what)], 3, &pixels[(j * kSize + i) * 3]);
                }
            }
        }
        for (double along = 0.0; along < layout.track.lap_length(); along += 0.4) {
            for (double lateral = -layout.track.track_width * 0.5; lateral <= layout.track.track_width * 0.5; lateral += 0.4) {
                const Vec3 at = layout.track.point_at(along, lateral);
                const int i = static_cast<int>(at.x / step) + kSize / 2, j = static_cast<int>(at.z / step) + kSize / 2;
                if (i >= 0 && j >= 0 && i < kSize && j < kSize) {
                    std::fill_n(&pixels[(j * kSize + i) * 3], 3, static_cast<unsigned char>(90));
                }
            }
        }
        const std::string file = folder + "/" + layout.name + "_" + std::to_string(static_cast<int>(wide)) + ".ppm";
        std::ofstream out(file, std::ios::binary);
        out << "P6 " << kSize << " " << kSize << " 255\n";
        out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    }
}

}  // namespace

int main(int count, char** words) {
    for (const Layout& layout : layouts()) {
        test(layout);
        if (count > 1) {
            draw(layout, words[1]);
        }
    }
    std::printf(failures ? "%d failed\n" : "passed\n", failures);
    return failures ? 1 : 0;
}
