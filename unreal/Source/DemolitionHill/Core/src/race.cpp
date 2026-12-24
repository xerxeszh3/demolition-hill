// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/race.hpp"

#include <algorithm>

namespace dh::port {
namespace {
constexpr double kStragglers = 75.0;  // s after the flag before it's over anyway
}

void RaceRound::start(int cars, int laps, double lap_length) {
    cars_.assign(static_cast<std::size_t>(std::max(cars, 0)), {});
    laps_ = std::max(laps, 0);
    lap_length_ = lap_length;
    flag_at_ = 0.0;
    flagged_ = finished_ = false;
}

void RaceRound::update(int car, const LapClock& clock, bool runs, double dt) {
    if (car < 0 || static_cast<std::size_t>(car) >= cars_.size() || finished_ || laps_ == 0) {
        return;
    }
    Progress& me = cars_[static_cast<std::size_t>(car)];
    if (!me.home) {
        const double covered = clock.progress(lap_length_);
        const double moved = covered - me.covered;
        me.time += dt;
        me.covered = covered;
        me.out = !runs;
        if (clock.laps() > me.laps) {
            me.laps = clock.laps();
            if (me.laps > 1 && (me.best == 0.0 || clock.last_lap() < me.best)) {
                me.best = clock.last_lap();
            }
            if (me.laps >= laps_ || flagged_) {
                // To the moment it crossed, not to the end of the step.
                const double line = me.laps * lap_length_;
                me.time -= moved > 0.0 ? dt * std::clamp((covered - line) / moved, 0.0, 1.0) : 0.0;
                me.covered = line;
                me.home = true;
                me.out = false;
                if (!flagged_) {
                    flagged_ = true;
                    flag_at_ = me.time;
                }
            }
        }
    }
    bool going = false;
    double latest = 0.0;
    for (const Progress& each : cars_) {
        going |= !each.home && !each.out;
        latest = std::max(latest, each.time);
    }
    finished_ = !going || (flagged_ && latest > flag_at_ + kStragglers);
}

void RaceRound::tell(bool flagged, bool finished) {
    flagged_ = flagged;
    finished_ = finished;
}

void RaceRound::tell(const std::vector<Progress>& cars) {
    if (cars.size() == cars_.size()) {
        cars_ = cars;
    }
}

bool RaceRound::home(int car) const {
    return car >= 0 && static_cast<std::size_t>(car) < cars_.size() && cars_[static_cast<std::size_t>(car)].home;
}

bool RaceRound::ahead(const Progress& a, const Progress& b) const {
    if (a.out != b.out) {
        return b.out;
    }
    if (a.home && b.home && a.laps == b.laps) {
        return a.time < b.time;
    }
    return a.covered > b.covered;  // a lapped car that's home stays behind those who are about to be
}

int RaceRound::winner() const {
    if (!flagged_) {
        return -1;
    }
    return standings().front().car;
}

double RaceRound::last_lap() const {
    double most = 0.0;
    for (const Progress& each : cars_) {
        most = std::max(most, each.out ? 0.0 : each.covered);
    }
    return laps_ > 0 ? std::clamp(most / lap_length_ - (laps_ - 1), 0.0, 1.0) : 0.0;
}

std::vector<Standing> RaceRound::standings() const {
    std::vector<Standing> all;
    for (std::size_t i = 0; i < cars_.size(); ++i) {
        const Progress& each = cars_[i];
        all.push_back({static_cast<int>(i), each.laps, each.time, each.best, 0.0, each.home, each.out});
    }
    std::stable_sort(all.begin(), all.end(), [this](const Standing& a, const Standing& b) {
        return ahead(cars_[static_cast<std::size_t>(a.car)], cars_[static_cast<std::size_t>(b.car)]);
    });
    for (Standing& each : all) {
        each.gap = std::max(cars_[static_cast<std::size_t>(all.front().car)].covered - cars_[static_cast<std::size_t>(each.car)].covered, 0.0);
    }
    return all;
}

int RaceRound::place(int car) const {
    if (car < 0 || static_cast<std::size_t>(car) >= cars_.size()) {
        return 0;
    }
    int place = 1;
    for (const Progress& each : cars_) {
        place += &each != &cars_[static_cast<std::size_t>(car)] && ahead(each, cars_[static_cast<std::size_t>(car)]) ? 1 : 0;
    }
    return place;
}

}  // namespace dh::port
