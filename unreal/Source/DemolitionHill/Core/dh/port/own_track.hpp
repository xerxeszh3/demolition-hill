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

    std::string name;
    int width = 18;
    int banking = 5;
    int scenery = 0;  // Scenery
    int start = 0;    // the straight after this corner has the line, from 1; 0 leaves it to the longest
    std::vector<Corner> corners;

    bool any() const { return !corners.empty(); }
    bool operator==(const OwnTrack&) const = default;
    // Everything within its limits, whatever was in the file.
    void tidy();
    static OwnTrack fresh(const std::string& name);
    // Some to begin with.
    static const std::vector<OwnTrack>& examples();
};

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
