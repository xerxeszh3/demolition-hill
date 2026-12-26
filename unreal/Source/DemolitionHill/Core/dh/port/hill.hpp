// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <vector>

#include "dh/lap_progress.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/rig.hpp"
#include "dh/rules/hill_rules.hpp"

namespace dh::port {

constexpr double kTruckStart = 22.0;       // m past the line
constexpr double kTruckHeadStart = 0.9;    // laps: everyone has to go round and catch it
constexpr double kRigLength = 26.0;        // m, bumper to ramp and some

// Where car `slot` of `count` lines up, up the road from the truck.
TrackCoords hill_slot(const OvalTrack& track, int slot, int count);
// Where to put a car back that was at `along`: there, or well behind the
// trailer when the rig is in the way.
double clear_of_rig(const OvalTrack& track, double along, const RigState& rig);
// Where a car that broke down comes back: just up the road from the truck, so
// that it has to go all the way round to reach the ramp.
TrackCoords back_in_slot(const OvalTrack& track, const RigState& rig, const std::vector<SeenCar>& others);
constexpr double kTowedAfter = 6.0;  // s until a bot's is back; players say when

// How the round stands, for those who only hear of it.
struct HillNews {
    struct Car {
        double hold = 0.0;
        bool holding = false;
        bool lapped = false;
    };
    bool finished = false;
    int winner = -1;
    int second = -1;
    double truck_laps = 0.0;
    std::vector<Car> cars;
};

// King of the hill: ride the trailer for as long as the truck takes for a
// lap. The rules themselves are native/core's.
class HillRound {
public:
    void start(const OvalTrack& track, const RigState& rig, const std::vector<SeenCar>& cars);
    // While nobody's car runs, the round waits for the first to come back.
    void update(const OvalTrack& track, const RigState& rig, const std::vector<SeenCar>& cars);
    // It broke down and has just been put on the track at `along`. If the truck
    // passes it now it's a lap down.
    void back_in(const OvalTrack& track, int car, double along);

    // From the host of a game: from now on it's as it says.
    void tell(HillNews news) { told_ = std::move(news); }

    bool finished() const { return told_ ? told_->finished : rules_.finished(); }
    int winner() const { return told_ ? told_->winner : rules_.winner(); }  // -1: nobody
    int second() const { return told_ ? told_->second : rules_.second(); }
    double hold(int car) const { return told_ ? told(car).hold : rules_.hold_progress(car); }  // 0..1
    bool holding(int car) const { return told_ ? told(car).holding : rules_.is_holding(car); }
    bool lapped(int car) const;
    double truck_laps() const { return told_ ? told_->truck_laps : truck_.total(); }
    // Whoever else is closest to winning, or -1.
    int threat_to(int car) const;

private:
    HillNews::Car told(int car) const {
        return car >= 0 && static_cast<std::size_t>(car) < told_->cars.size() ? told_->cars[static_cast<std::size_t>(car)] : HillNews::Car{};
    }

    std::optional<HillNews> told_;
    rules::HillRules rules_;
    LapProgress truck_;
    std::vector<LapProgress> laps_;
};

// What a bot is told about the round.
struct HillCue {
    bool lapped = false;
    double threat = 0.0;  // the hold of whoever's closest to winning
    int threat_car = -1;
};

// The bot that tries to win: comes round to the trailer, waits its turn at
// the ramp, drives up, creeps to the front of the deck and holds the brake.
// When somebody else is about to win, it goes and knocks them off.
// game/scripts/vehicle/chaser_driver.gd, with RaceDriver for the way round.
class HillDriver {
public:
    double aggression = 0.5;       // 0..1: how early and how hard it goes after riders
    double side = 1.0;             // which flank it prefers, +1 right
    double rough = 0.0;            // 0..1: how it treats the others on the way, see RaceDriver
    double favourite_lane = -2.0;  // m off the centreline

    // `others` leaves out the car itself.
    vehicle::DriverInput update(const OvalTrack& track, const Chassis& car, const BodyState& body,
                                const std::vector<SeenCar>& others, const RigState& rig, bool aboard, const HillCue& cue, double dt);
    // Whether the pedals go straight to the car, past the driving aids.
    bool direct() const { return direct_; }
    bool stuck() const { return stuck_for_ >= 4.0 || nowhere_for_ >= 8.0; }
    void was_reset();
    const char* state() const { return state_; }

private:
    struct Now;  // everything about this step
    vehicle::DriverInput race(const Now& now, double lateral, double top, bool past_rig, const char* state);
    vehicle::DriverInput drive_to(const Now& now, const Vec3& target, double desired, const char* state);
    vehicle::DriverInput ride(const Now& now);
    bool follow_track(const Now& now, vehicle::DriverInput& out);
    bool flank(const Now& now, vehicle::DriverInput& out);
    bool must_queue(const Now& now);
    bool boarding_ok(const Now& now) const;
    vehicle::DriverInput approach(const Now& now);

    RaceDriver racer_;
    Traffic traffic_;
    std::vector<SeenCar> around_;  // others that aren't on the trailer, nor being hit on purpose
    const char* state_ = "";
    bool direct_ = false;
    bool racing_ = false;
    double stuck_for_ = 0.0;
    double nowhere_for_ = 0.0;
    double progress_at_ = -1.0;
    double queued_for_ = 0.0;
    double barging_ = 0.0;
    double queue_ahead_ = 0.0;
    double leaning_for_ = 0.0;
    double ram_rest_ = 0.0;
};

}  // namespace dh::port
