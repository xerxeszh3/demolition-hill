// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dh/port/car_specs.hpp"
#include "dh/port/tyres.hpp"
#include "dh/port/wreck.hpp"

// Career mode's book-keeping: buy a car, win money with it, and keep it (or
// the next one) running from the backyard to the national final. The rules and
// the numbers follow Jim Smith's career mode in Demolition Hill
// (game/scripts/rules/career.gd, github.com/benzmac16v/demolition-hill,
// GPL-3.0-or-later).
namespace dh::port {

// In the order of the game's menu.
enum class Contest : int { Hill, Race, Eight, Derby, Road, Count };

enum class Job : int { Engine, Radiator, Body, Wheels, Everything };

struct League {
    const char* name;
    int purse;     // $, for the winner
    int fee;       // $, to enter
    int rivals;
    double skill;  // 0..1, theirs
    int wins;      // it takes, to be asked up
    const char* story;
};
constexpr int kLeagues = 5;
const League& league(int index);

struct CareerCar {
    BodyStyle style = BodyStyle::Sedan;
    int paint = 0;      // one of the game's
    Wear wear;          // damage stays until it's paid for
    bool gift = false;  // can't be sold for anything
};

struct CareerEvent {
    Contest contest = Contest::Hill;
    int league = 0;
    int paving = 0;
    int time = 0;
    int weather = 0;
    int laps = 0;             // of a race
    std::uint32_t seed = 1;   // who turns up
};

class Career {
public:
    static constexpr int kStartMoney = 1200;
    static constexpr int kMostCars = 4;
    static constexpr int kLotSize = 5;
    static constexpr int kWorstEngine = 15;  // that gets through the inspection
    static constexpr int kPaints = 11;

    explicit Career(std::uint64_t seed = 1);
    void start_over();

    int money = kStartMoney;
    int in_league = 0;
    int league_wins = 0;
    int wins = 0;
    int played = 0;
    bool champion = false;
    std::vector<CareerCar> cars;
    int current = 0;                  // the one that goes to the next event
    std::uint32_t tyre_sets = 1;      // theirs: a bit for each of Tyres. They fit every car, and last
    Tyres fitted = Tyres::AllTerrain;
    std::vector<CareerCar> lot;       // for sale
    std::vector<CareerEvent> events;  // on offer
    std::vector<std::string> news;    // what happened last

    const CareerCar* car() const;

    static int price(const CareerCar& car);
    static int resale(const CareerCar& car);
    // 0 if there's nothing to mend.
    static int repair_cost(const CareerCar& car, Job job);
    static bool runs(const CareerCar& car);
    // 0..1 of what the job would mend.
    static double condition(const CareerCar& car, Job job);

    bool can_buy(int offer) const;
    bool buy(int offer);
    bool sell(int which);
    bool repair(int which, Job job);

    bool has(Tyres tyres) const { return (tyre_sets >> static_cast<int>(tyres) & 1u) != 0; }
    // Puts them on as well.
    bool buy_tyres(Tyres tyres);
    bool fit(Tyres tyres);
    static vehicle::Paving paving(const CareerEvent& event) { return static_cast<vehicle::Paving>(event.paving); }
    static bool raining(const CareerEvent& event);
    static Tyres best_for(const CareerEvent& event) { return best_tyres(paving(event), raining(event)); }

    static int fee(const CareerEvent& event) { return league(event.league).fee; }
    // $ for coming in at `place`, from 1.
    static int prize(const CareerEvent& event, int place);
    // Why it can't be entered; empty if it can.
    std::string hurdle(const CareerEvent& event) const;
    // Pays the fee and takes it off the board. False if it can't be entered.
    bool enter(int index, CareerEvent& entered);
    // It's over for the player, at `place` from 1, or 0 for none. `wear` is
    // what's left of the car. Then there's a new board and a new lot.
    void settle(const CareerEvent& event, int place, const Wear& wear, bool gave_up = false);
    // Who else drives in it: the better the league, the better their cars.
    static std::vector<CareerCar> rivals(const CareerEvent& event);
    // And the more of them have thought of their tyres.
    static std::vector<Tyres> rival_tyres(const CareerEvent& event);

    std::string save() const;
    // False if that isn't a career; it's left as it was then.
    bool load(const std::string& text);

    static std::string dollars(int amount);  // $1,200

private:
    double dice(double from, double to);
    int dice(int count);  // 0..count-1
    void win_in_league();
    void new_week();
    void help_out();
    CareerEvent new_event(Contest contest, int in_this);
    static CareerCar used_car(std::uint64_t& state, double shape);

    std::uint64_t state_ = 1;
};

}  // namespace dh::port
