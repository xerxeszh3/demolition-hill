// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "dh/port/wreck.hpp"

namespace dh::port {

// The windows in one part of a car. A side or rear window is tempered: it
// holds, and then it's gone in crumbs all at once. The windscreen has a sheet
// of plastic in it: it cracks, and only falls out after much more. The same
// knocks always do the same, so that everybody in a game sees the same car.
class Glazing {
public:
    enum class State : std::uint8_t { Whole, Cracked, Gone };
    struct Pane {
        std::vector<int> corners;  // of the part's mesh
        Vec3 middle;
        Vec3 right, up;        // unit, in the pane
        bool screen = false;   // the windscreen
        double holds = 0.0;    // what it takes to break it
        double strain = 0.0;   // what it took so far
        State state = State::Whole;
        Vec3 crack_at;         // where the cracks run out from
    };

    Glazing() = default;
    Glazing(const SheetShape& shape, std::uint32_t seed);

    // Returns the panes that cracked or broke just now.
    std::vector<int> hit(const Impact& impact);
    // Everything that's left breaks: the lid it was in came off.
    std::vector<int> smash();
    void repair();

    const std::vector<Pane>& panes() const { return panes_; }
    // The window, not the windscreen, whose middle is nearest. -1 if there's none.
    int nearest(const Vec3& point) const;
    int pane_of(std::size_t corner) const { return pane_of_[corner]; }
    // How badly it's cracked, 0..1.
    double cracked(int pane) const;
    // Where a corner is from the middle of the cracks, in the pane, m.
    std::array<double, 2> from_crack(std::size_t corner) const;

private:
    std::vector<Pane> panes_;
    std::vector<int> pane_of_;
    std::vector<Vec3> points_;
};

}  // namespace dh::port
