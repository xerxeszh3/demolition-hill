// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "dh/port/chassis.hpp"
#include "dh/port/link.hpp"
#include "dh/port/oval_track.hpp"

// The ground gives way under the cars: every tyre presses it in and heaps some
// of it up beside its line, and whoever comes by next drives on what's left.
namespace dh::port {

// How far a tyre with a quarter of a car on it sinks into untouched ground, and
// how deep a line gets that everybody takes.
struct Give {
    double first = 0.0;  // m
    double most = 0.0;   // m
};
Give give_of(int surface);

constexpr std::uint8_t kRutNews = 254;  // more than there can be cars, as arcade.hpp has it
// Whether that's from Ruts::tell, among whatever else the host has said.
bool is_ruts(const Bytes& news);

class Ruts {
public:
    static constexpr double kAcross = 0.125;  // m a cell is wide, at most...
    static constexpr double kAlong = 0.5;     // ... and long
    static constexpr double kArenaCell = 0.15;  // both ways in the arena, where nobody goes along anything
    static constexpr double kStep = 0.001;    // m, what others are told of and what's drawn is rounded to
    static constexpr int kRowsAPiece = 8;     // that are told of at once

    Ruts() = default;
    // As the track is before the first car's on it: worked by earlier rounds.
    explicit Ruts(const OvalTrack& track);

    // False on asphalt: nothing gives there.
    bool any() const { return !depth_.empty(); }
    int columns() const { return columns_; }
    int rows() const { return rows_; }

    // What a tyre standing there finds.
    struct Under {
        double depth = 0.0;  // m below the track as it was built; less than 0 on what's been heaped up
        double outward = 0.0, ahead = 0.0;  // m the ground rises per metre to the right of the lap and along it
        double sinks = 0.0;  // m more a tyre with a quarter of a car on it goes in there
        double packs = 0.0;  // 0..1 of the way from loose to firm, where it's been driven in
        double polish = 0.0;  // likewise from packed snow to ice
        double crumbs = 0.0;  // likewise from firm to loose, on a heap
        double wet = 0.0;     // 0..1, how much of a mud hole it is; never on snow
        double churned = 0.0;  // 0..1, how far wheels have worked that mud through
        double water = 0.0;   // m of rain standing in it
    };
    Under under(const TrackCoords& at) const;
    // Where a point is on the map: like coords, but the arena is mapped from above.
    TrackCoords spot(const Vec3& point) const;

    // A tyre with `load` (N) on it rolled `travel` metres over the ground there, the
    // way (`out`, `on`) goes across and along the map. `slide`: 0 rolling .. 1
    // sliding or spinning, which digs.
    void press(const TrackCoords& at, double out, double on, double travel, double load, double slide);

    // Time goes by: wet mud doesn't stand up beside a rut, but slides into it. Once
    // a step, whoever presses. It takes the map a few rows at a time.
    void settle(double dt);

    const OvalTrack& track() const { return track_; }
    // m in one cell, + pressed in.
    double depth(int row, int column) const { return depth_[index(row, column)]; }
    // The rows that have changed since this was last asked, for what's drawn.
    std::vector<int> take_changed();

    // Host: whatever differs most from what the others know, if anything does by
    // enough. Empty if not. Every one of them has to get it.
    Bytes tell(std::uint8_t round);
    // Host: somebody new is here, who has the ground as it was built. Tells all
    // of it again; whoever has it already loses nothing by that.
    void tell_anew();
    // Guest: false for anything that doesn't fit.
    bool hear(const Bytes& news, std::uint8_t round);

private:
    std::size_t index(int row, int column) const { return static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(column); }
    double at(double row, double column) const;
    int wrapped(int row) const { return ((row % rows_) + rows_) % rows_; }
    int told(int row, int column) const;

    OvalTrack track_;
    bool arena_ = false, snowy_ = false;
    int columns_ = 0, rows_ = 0;
    double wide_ = 0.0, long_ = 0.0;          // m, the map
    double cell_across_ = 1.0, cell_along_ = 1.0;  // m
    std::vector<float> depth_;                // m
    std::vector<float> first_, most_, loose_, wet_;  // Give, and how loose and how wet the ground was to begin with
    std::vector<std::int8_t> known_, built_;   // what the others have, and began with, in steps
    double settled_ = 0.0;                    // rows to settle that are due
    int settling_ = 0;                        // the next of them
    std::vector<std::uint8_t> changed_;        // by row, for take_changed
    std::vector<std::uint8_t> stale_;          // by piece, for tell
};

// What one wheel makes of the ruts. It has a weight of its own between two
// springs, the tyre below and the car's above: it's thrown up by a bump, presses
// harder on its near side, and goes light or leaves the ground behind it.
struct RutFeel {
    bool on = false;
    double height = 0.0;  // m, of what the suspension stands on
    double speed = 0.0;   // m/s, upwards
    double load = 1.0;    // of what the suspension puts on it, that the tyre presses on the ground with
};

// Lets a wheel down onto the ground as it is there now, ruts and all. Without
// any it's Chassis::land and TrackGround::sample.
WheelHit land_on(const OvalTrack& track, const TrackGround& ground, const Ruts& ruts, const Chassis& chassis, int wheel, const Pose& pose, RutFeel& feel, double dt);
// And afterwards, with what its wheels did: leaves its mark. Not where a wheel
// stands on something else.
void press_in(Ruts& ruts, const Chassis& chassis, const BodyState& body, const std::array<WheelHit, vehicle::kWheelCount>& hits, double dt);

}  // namespace dh::port
