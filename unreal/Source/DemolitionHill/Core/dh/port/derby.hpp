// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

#include "dh/port/race_driver.hpp"
#include "dh/port/rig.hpp"

namespace dh::port {

// A demolition derby: the last car running wins. Hiding is not allowed: who
// goes too long without hitting anybody, or being hit, is out, and the longer
// it lasts the shorter that is. The rules and times of the Godot game's
// game/scripts/rules/derby_rules.gd and round_clock.gd.
class DerbyRound {
public:
    static constexpr double kPatience = 60.0;      // s between hits, to begin with...
    static constexpr double kLeastPatience = 20.0;  // ... and in the end
    static constexpr double kClosing = 240.0;      // s into the round that it starts to shrink
    static constexpr double kStrictest = 390.0;    // s, when it's done shrinking
    static constexpr double kLimit = 480.0;        // s, when whoever is in the best shape wins
    static constexpr double kWarning = 20.0;       // s left that a driver is told of
    static constexpr double kHit = 2000.0;         // N s; anything softer is only a shove
    static constexpr double kReach = 7.0;          // m from middle to middle that a hit can be somebody's

    struct Car {
        double since_hit = 0.0;  // s
        double lasted = 0.0;     // s
        int hits = 0;
        int went = 0;  // 1 = the first one out; 0 = still in
        bool idle = false;  // out for not hitting anybody
    };

    void start(int cars);
    // How much more a knock costs: nobody gets up much speed on snow or in the
    // rain, less so in ruts, and a round would never end, or by the clock.
    static double frailty(const OvalTrack& arena) {
        if (arena.raining && arena.paving == vehicle::Paving::Clay) {
            return 2.3;  // ruts full of mud: the slowest hits of all
        }
        return arena.paving == vehicle::Paving::Snow ? 1.8 : arena.raining ? 1.4 : 1.25;
    }

    // Two cars that still run came together, harder than kHit.
    void note_hit(int car);
    // `alive` and `health` (any scale) for every car. `dt` is 0 until the start
    // is given. Returns those that ran out of time: they're out, and have to be
    // stopped.
    std::vector<int> step(double dt, const std::vector<bool>& alive, const std::vector<double>& health);

    double time() const { return time_; }  // s
    double patience() const;               // s between hits, by now
    double left(int car) const;            // s until it has to have hit somebody
    bool warned(int car) const;
    bool out(int car) const;
    int running() const;
    bool finished() const { return finished_; }
    // From first to last: those still in, then the last one out to the first.
    std::vector<int> order() const;
    int winner() const { return finished_ ? place(0) : -1; }
    int second() const { return finished_ && cars_.size() > 1 ? place(1) : -1; }

    const std::vector<Car>& cars() const { return cars_; }
    // From the host of a game, in place of the above.
    void tell(bool finished) { finished_ = finished; }
    void tell(double time, const std::vector<Car>& cars);

private:
    int place(std::size_t index) const { return order()[index]; }

    std::vector<Car> cars_;
    double time_ = 0.0;
    int gone_ = 0;
    bool finished_ = false;
};

// Goes for the others: picks somebody, runs into them, backs off for another
// go. Given the choice it hits with the boot, which keeps the radiator whole.
// After game/scripts/vehicle/derby_driver.gd. Gives raw pedals and wheel.
class DerbyDriver {
public:
    double rough = 0.7;  // 0..1: how hard it drives and how soon it's back
    int humans = 0;      // the first so many cars are players; the meanest prefer those
    double left = 60.0;  // s until the round has had enough of it hiding, which makes it hurry
    explicit DerbyDriver(std::uint32_t seed = 1) : dice_{seed | 1u} {}

    vehicle::DriverInput update(const OvalTrack& arena, const Chassis& car, const BodyState& body,
                                const std::vector<SeenCar>& others, double dt);

    // On its roof or side, or wedged. Call was_reset once it's on its wheels.
    bool stuck() const { return tipped_for_ >= 3.0 || still_for_ >= 9.0; }
    void was_reset();

    int victim() const { return victim_; }  // SeenCar::id, or -1
    const char* state() const { return state_; }

private:
    void choose(const BodyState& body, const std::vector<SeenCar>& others);
    void back_off(const OvalTrack& arena, const BodyState& body, const std::vector<SeenCar>& others);
    vehicle::DriverInput get_clear(const OvalTrack& arena, const BodyState& body, double speed, const std::vector<SeenCar>& others, double dt);
    vehicle::DriverInput rock_free(const OvalTrack& arena, const BodyState& body, double dt);
    vehicle::DriverInput attack(const OvalTrack& arena, const Chassis& car, const BodyState& body, double speed, const SeenCar& them);

    Dice dice_;
    int victim_ = -1;
    bool backwards_ = false;
    double choose_left_ = 0.0;
    double clear_left_ = 0.0;
    double clear_way_ = -1.0;  // -1: in reverse
    double clear_drift_ = 0.0;  // rad off the straight way, for a change
    double blocked_for_ = 0.0;
    Vec3 clear_from_;
    double back_pedal_ = 1.0;  // eased off when the wheels spin: nothing else looks after them in reverse
    double pedal_ = 1.0;       // and ahead, where they only dig a hole in the snow
    double pushing_for_ = 0.0;
    double circling_for_ = 0.0;
    double tipped_for_ = 0.0;
    double still_for_ = 0.0;
    double rock_way_ = 0.0, rocking_for_ = 0.0;  // 1 ahead, -1 back, 0 not dug in
    Vec3 stood_at_;
    Vec3 lately_;  // its velocity, a moment ago
    bool started_ = false;
    const char* state_ = "";
};

// Where car `slot` of `count` begins: evenly round the edge, facing the middle.
Pose derby_slot(const OvalTrack& arena, int slot, int count);

// Back on its wheels where it is, or as close by as there's room.
Pose tipped_back(const OvalTrack& arena, const Pose& pose, const std::vector<SeenCar>& others);

// `from` for a camera that looks at a car at `car`: pulled in to stay inside
// the arena's wall, and up for as much.
Vec3 inside_the_wall(const OvalTrack& arena, const Vec3& car, const Vec3& from);

}  // namespace dh::port
