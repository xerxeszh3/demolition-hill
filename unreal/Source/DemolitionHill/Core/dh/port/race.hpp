// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

#include "dh/port/line_driver.hpp"

namespace dh::port {

// How one car is doing.
struct Standing {
    int car = -1;
    int laps = 0;       // done
    double time = 0.0;  // s since the start, stopped at the flag
    double best = 0.0;  // s, its best lap; 0 before it has one. The first doesn't count: it starts on the grid.
    double gap = 0.0;   // m round the track behind the leader, for those still going
    bool home = false;  // has taken the flag
    bool out = false;   // broken down
};

// A race over so many laps. Whoever has done them first wins, which brings out
// the flag: the others are home when they next cross the line, however many
// laps they've done.
class RaceRound {
public:
    // How far one car has come.
    struct Progress {
        double covered = 0.0;  // m since the line
        double time = 0.0;
        double best = 0.0;
        int laps = 0;
        bool home = false;
        bool out = false;
    };

    void start(int cars, int laps, double lap_length);
    // Every step for every car, with its lap clock. `dt` is 0 until the start
    // is given; `runs` is false once it can't come home any more.
    void update(int car, const LapClock& clock, bool runs, double dt);

    int laps() const { return laps_; }  // 0: no race at all
    bool flagged() const { return flagged_; }
    // Everybody's home or out, or has had long enough.
    bool finished() const { return finished_; }
    bool home(int car) const;
    int winner() const;  // -1: nobody (yet)
    // 0..1 of the last lap, for the leader; 0 before it.
    double last_lap() const;
    // From first to last.
    std::vector<Standing> standings() const;
    int place(int car) const;  // from 1

    const std::vector<Progress>& progress() const { return cars_; }
    // From the host of a game, in place of `update`.
    void tell(bool flagged, bool finished);
    void tell(const std::vector<Progress>& cars);

private:
    bool ahead(const Progress& a, const Progress& b) const;

    std::vector<Progress> cars_;
    double lap_length_ = 1.0;
    double flag_at_ = 0.0;  // s
    int laps_ = 0;
    bool flagged_ = false;
    bool finished_ = false;
};

}  // namespace dh::port
