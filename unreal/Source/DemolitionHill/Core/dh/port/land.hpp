// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

#include "dh/port/oval_track.hpp"

namespace dh::port {

// What's round the tracks: each layout has a landscape of its own.
enum class Scenery { Farmland, Desert, Mountains, Harbour };

// Only to look at. What a thing's `size` is, across, up and along, in metres:
// how big it is altogether, or how many times its model for whatever grows.
enum class Thing {
    Broadleaf, Spruce, Shrub, Cactus, Boulder, Corn,  // models, a few of each kind
    Bale, Barn, Silo, House, Windpump, WaterTower,
    Wreck, Container, YardCrane, Shack,
    Cabin, Block, Chimney, Tank, QuayCrane, Ship, StreetLamp, Pole,
    Tent, Camper, Toilets,
    Count
};

struct Item {
    Thing what;
    Vec3 at;       // its foot
    double yaw;    // radians, about up
    Vec3 size;
    int kind = 0;  // which model, paint or sort of building
    double shade = 0.5;  // 0..1, for what would otherwise all look the same
    bool by_hand = false;  // put there by whoever drew the track
};

// The colour of the ground, linear, and how much of it is bare earth or
// gravel rather than something that grows.
struct Cover {
    double r, g, b;
    double bare;
};

// A patch of grass, about a metre across, to be drawn close by.
struct Tuft {
    Vec3 at;       // its foot
    double yaw;
    double high;   // times its model: trodden down by the walls, longer where no mower gets
    double shade;  // 0..1
    int kind;      // which model
    bool infield;  // which is mown; the rest has the colour of the ground there
};

class Land {
public:
    explicit Land(const OvalTrack& track);

    static Scenery scenery_of(const OvalTrack& track);
    Scenery scenery() const { return scenery_; }
    // Which of them all it is: there are two in farmland, and the last is round
    // whatever somebody has drawn.
    static constexpr int kLands = 6;
    const OvalTrack& track() const { return track_; }
    int which() const { return track_.made ? kLands - 1 : scenery_ == Scenery::Farmland && track_.road ? kLands - 2 : static_cast<int>(scenery_); }

    // Everything that has to do with the race stands on level ground, this far
    // from the middle.
    double level() const { return level_; }
    static constexpr double kReach = 4900.0;  // as far as there's land
    static constexpr double kWater = -1.2;    // how high it stands, wherever the land is lower
    double height(double x, double z) const;
    Cover cover(double x, double z) const;
    // How steep, metres up per metre.
    double slope(double x, double z) const;

    // The fair's own: the big wheel, if it's there, and the middle of the front
    // row of the visitors' cars, which stand in rows further and further right.
    bool has_wheel() const { return scenery_ == Scenery::Farmland || scenery_ == Scenery::Harbour; }
    static Vec3 wheel(const OvalTrack& track);
    Vec3 wheel() const { return wheel(track_); }
    static constexpr int kParkingRows = 4;
    static constexpr double kParkingRow = 7.0;
    static constexpr double kParkingFrom = -47.0, kParkingTo = 27.0;  // z
    static double parking(const OvalTrack& track);
    double parking() const { return parking(track_); }
    // How high the ground is beside a road that somebody has drawn: a bank
    // slopes down behind its wall. All that was put there is on level ground.
    static double foot(const OvalTrack& track, double x, double z);

    // m from there to the nearest thing of the fair's, the track included.
    double room(double x, double z) const;

    const std::vector<Item>& items() const { return items_; }
    // Where grass grows that one passes near enough to see its blades. None in
    // the desert or in town, and nobody asks when there's snow.
    static constexpr int kTurfs = 3;
    static constexpr double kLawn = 30.0;  // m from the walls
    std::vector<Tuft> lawn() const;
    // The way to the fair: m from its middle.
    double off_the_road(double x, double z) const;
    double road_at(double x) const;  // its z

private:
    struct Yard {
        double x, z, radius;
    };
    double raw_height(double x, double z) const;
    // Of the field it's in: which, and m to its edge.
    std::uint32_t field(double x, double z, double& edge) const;
    double further() const;
    double to_sea(double x, double z) const;  // m, below 0 it is the sea
    double lake(double x, double z) const;    // below 1 inside it
    bool taken(double x, double z, double radius) const;
    void put(Thing what, double x, double z, double yaw, const Vec3& size, int kind = 0, double shade = 0.5);
    void yard(double x, double z, double radius) { yards_.push_back({x, z, radius}); }
    template <typename F>
    void scatter(double spacing, double from, double to, std::uint32_t seed, F&& each);
    void by_hand();
    void poles();
    void farmland();
    void desert();
    void mountains();
    void harbour();
    // Tents, campers and toilets on the level ground round the track.
    void camp();

    OvalTrack track_;
    Scenery scenery_;
    double level_ = 0.0;
    std::vector<OvalTrack::Stand> stands_;
    std::vector<Yard> yards_;
    std::vector<Item> items_;
};

}  // namespace dh::port
