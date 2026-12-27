// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace dh::port {

class Road;

// A track somebody has drawn: its corners, and little else. The game rounds
// them off and works out the rest (see road.hpp). The idea, and what's in the
// file, follow the track editor of Jim Smith's Demolition Hill
// (game/scripts/track/track_draft.gd, github.com/benzmac16v/demolition-hill,
// GPL-3.0-or-later).
//
// Whole metres on a map, x to the right and z down, so that it's exactly the
// same on everybody's PC.
struct OwnTrack {
    struct Corner {
        int x = 0, z = 0;
        int radius = 30;  // as asked for: it gets less where there's no room
        bool operator==(const Corner&) const = default;
    };
    static constexpr int kLeastCorners = 3, kMostCorners = 40;
    static constexpr int kReach = 250;  // corners lie this far from the middle at most
    static constexpr int kLeastRadius = 16, kMostRadius = 250;
    static constexpr int kLeastWidth = 16, kMostWidth = 26;
    static constexpr int kMostBanking = 10;  // degrees, on clay
    static constexpr int kSceneries = 3;     // farmland, desert, mountains

    // Something put beside the road by hand. Only to look at: it has to stand
    // clear of the walls, and cars never get there.
    struct Prop {
        int what = 0;  // in props()
        int x = 0, z = 0;
        int turn = 0;  // degrees, clockwise on the map; 0 looks up it
        bool operator==(const Prop&) const = default;
    };
    static constexpr int kMostProps = 400;
    static constexpr int kPropReach = 290;

    std::string name;
    int width = 18;
    int banking = 5;
    int scenery = 0;  // Scenery
    int start = 0;    // the straight after this corner has the line, from 1; 0 leaves it to the longest
    std::vector<Corner> corners;
    std::vector<Prop> props;

    bool any() const { return !corners.empty(); }
    bool operator==(const OwnTrack&) const = default;
    // The same track: a file has what's beside it in an order of its own.
    bool same(const OwnTrack& other) const;
    // Everything within its limits, whatever was in the file.
    void tidy();
    static OwnTrack fresh(const std::string& name);
    // Some to begin with.
    static const std::vector<OwnTrack>& examples();
};

// What can be put beside it. The first five are those of the other game, by its
// names (game/scripts/mods/track_catalog.gd there), and as far from the wall.
struct PropKind {
    const char* key;   // in files
    const char* name;  // in the menu
    double wide, deep;  // m, from above
    bool round;
    double room;  // m from its middle to the wall, at least
    double radius() const;
};
enum class PropIs { Tyres, Hay, Booth, Tree, Car, Bush, Boulder, Lamp, Container, Wreck, Barn, House, Tower, Count };
inline constexpr int kTheirProps = 5;
const std::vector<PropKind>& props();

struct MapPoint {
    double x = 0.0, z = 0.0;
};

// What comes of it, whether it can be raced or not.
struct TrackLook {
    struct Trouble {
        std::string text;
        std::vector<int> corners;  // which, from 0
        bool somewhere = false;    // at...
        MapPoint spot;
        std::vector<int> things = {};  // which props, from 0
    };
    std::vector<double> radii;        // of each corner, as there's room for it
    std::vector<MapPoint> line;       // down the middle, all the way round
    std::vector<MapPoint> into, out;  // where each bend begins and ends, in the order drawn
    std::vector<Trouble> troubles;
    double lap = 0.0;     // m
    double narrow = 0.0;  // m, the least radius at this width
    int straight = -1;    // the line's on the one after this corner, from 0
    MapPoint line_at, ahead;  // the start line, and which way they go
    // Always anticlockwise, like every track here: it was drawn the other way.
    bool turned_round = false;

    bool good() const { return troubles.empty(); }
};
TrackLook look_over(const OwnTrack& track);

// Between the map and the world: turned until they set off along -z, like
// everywhere else, and put in the middle.
struct TrackLay {
    double c = 1.0, s = 0.0;
    MapPoint middle;
    explicit TrackLay(const TrackLook& look);
    MapPoint to_world(const MapPoint& p) const { return {p.x * c - p.z * s - middle.x, p.x * s + p.z * c - middle.z}; }
    MapPoint to_map(const MapPoint& p) const { return {(p.x + middle.x) * c + (p.z + middle.z) * s, (p.z + middle.z) * c - (p.x + middle.x) * s}; }
    double yaw(int turn) const;  // radians, about up
};

// m from there to the middle of the road, whichever stretch is nearest.
double to_road(const TrackLook& look, const MapPoint& at, MapPoint* nearest = nullptr);
// In whole metres, as near to there as there's room for it.
OwnTrack::Prop whole_prop(const TrackLook& look, int width, int what, double x, double z, double turn);

// The road that makes, or nothing if there's any trouble with it.
std::shared_ptr<const Road> build_road(const OwnTrack& track);

// One that's being drawn: ways to change it, and to change it back.
class TrackDrawing {
public:
    explicit TrackDrawing(const OwnTrack& track = OwnTrack::fresh("My track"));

    const OwnTrack& track() const { return track_; }
    const TrackLook& look() const { return look_; }

    // Before every change. `kind` joins a run of small ones into one step.
    void remember(const std::string& kind = {});
    void settle() { last_.clear(); }  // the next small one is a step of its own
    bool undo();
    bool redo();
    // Forgets the last step, for a change that came to nothing.
    void take_back();

    void move(int corner, double x, double z);
    // In the nearest side. Returns which it is, or -1 if there can't be any more.
    int add(double x, double z);
    bool remove(int corner);
    // From the radius it has, not the one it once asked for, so that every press shows.
    void widen_bend(int corner, int by);
    void start_near(double x, double z);
    // Beside the road, looking at it. Which it is, or -1 if there can't be any more.
    int add_prop(int what, double x, double z);
    int facing(double x, double z) const;  // degrees, as add_prop() has it
    void move_prop(int prop, double x, double z);
    void turn_prop(int prop, int by);  // on to the next whole step
    bool remove_prop(int prop);
    // The nearest that's there or within `reach` metres, or -1.
    int prop_near(double x, double z, double reach) const;
    // What isn't a corner.
    void set(const std::string& name, int width, int banking, int scenery);

    // The nearest corner within `reach` metres, or -1.
    int corner_near(double x, double z, double reach) const;
    int side_near(double x, double z) const;

private:
    void changed() { look_ = look_over(track_); }
    void renumber(int at, int by);

    OwnTrack track_;
    TrackLook look_;
    std::vector<OwnTrack> before_, after_;
    std::string last_;
};

}  // namespace dh::port
