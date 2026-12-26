// SPDX-License-Identifier: GPL-3.0-or-later
// Career mode's book-keeping: what cars and repairs cost, what events pay,
// that nobody ever gets stuck, that damage carries over, and that a save file
// comes back the way it was, or not at all.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

#include "dh/port/career.hpp"

using namespace dh::port;
namespace damage = dh::damage;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

CareerCar car_of(int style, int health) {
    CareerCar car;
    car.style = static_cast<BodyStyle>(style);
    car.wear.health.fill(static_cast<std::uint8_t>(health));
    car.wear.scuff(car.style, 5);
    return car;
}

CareerEvent event_of(Contest contest, int in_league) {
    CareerEvent event;
    event.contest = contest;
    event.league = in_league;
    return event;
}

constexpr int kStyles = static_cast<int>(BodyStyle::Count);

void test_prices() {
    for (int style = 0; style < kStyles; ++style) {
        const std::string who = "style " + std::to_string(style);
        const CareerCar perfect = car_of(style, 100);
        check(Career::repair_cost(perfect, Job::Everything) == 0, who + ": something to mend on a perfect one");
        int last = 0;
        for (int health = 0; health <= 100; health += 10) {
            const CareerCar car = car_of(style, health);
            const int price = Career::price(car);
            check(price > last, who + ": a better one isn't dearer");
            last = price;
            const int mend = Career::repair_cost(car, Job::Everything);
            check(health == 100 || Career::resale(perfect) - Career::resale(car) < mend, who + ": mending to sell pays");
            check(health == 100 || Career::resale(perfect) < price + mend, who + ": doing up wrecks pays");
            check(Career::resale(car) < price, who + ": sells for more than it costs");
            int parts = 0;
            for (const Job job : {Job::Engine, Job::Radiator, Job::Body, Job::Wheels}) {
                parts += Career::repair_cost(car, job);
            }
            check(std::abs(parts - mend) <= 15, who + ": the jobs don't add up");
        }
    }
    check(Career::dollars(1234567) == "$1,234,567" && Career::dollars(50) == "$50" && Career::dollars(1000) == "$1,000", "dollars");
}

void test_repairs() {
    Career it(5);
    it.cars = {car_of(0, 40)};
    it.current = 0;
    it.money = 1000;
    const int cost = Career::repair_cost(it.cars[0], Job::Engine);
    check(it.repair(0, Job::Engine) && it.money == 1000 - cost && cost > 0, "the engine isn't paid for");
    check(it.cars[0].wear.health[damage::kEngine] == 100 && it.cars[0].wear.health[damage::kFront] == 40, "it mends something else");
    check(!it.cars[0].wear.marks.empty(), "a new engine straightens the body");
    it.money = 0;
    check(!it.repair(0, Job::Body) && it.cars[0].wear.health[damage::kFront] == 40, "mended for nothing");
    it.money = 5000;
    it.cars[0].wear.lost = 5;
    check(it.repair(0, Job::Body) && it.cars[0].wear.marks.empty() && it.cars[0].wear.lost == 0 && it.cars[0].wear.health[damage::kWheelFL] == 40, "the body");
    check(!it.repair(0, Job::Body), "pays twice");
}

void test_events() {
    Career it(5);
    it.cars = {car_of(0, 100)};
    it.money = 0;
    Wear hurt = car_of(0, 60).wear;
    it.settle(event_of(Contest::Derby, 0), 1, hurt);
    const int after = it.money;
    check(after == league(0).purse && it.wins == 1 && it.league_wins == 1, "winning doesn't pay");
    hurt = car_of(0, 50).wear;
    it.settle(event_of(Contest::Derby, 0), 6, hurt);
    check(it.money == after && it.cars[0].wear.health == hurt.health && it.cars[0].wear.marks.size() == hurt.marks.size(), "losing pays, or mends it");
    it.settle(event_of(Contest::Race, 0), 1, hurt, true);
    check(it.money == after && it.league_wins == 1 && it.played == 3, "leaving pays");
    check(Career::prize(event_of(Contest::Hill, 1), 2) == 450 && Career::prize(event_of(Contest::Hill, 1), 3) == 0 && Career::prize(event_of(Contest::Road, 1), 3) == 225 && Career::prize(event_of(Contest::Road, 1), 4) == 0, "shares");

    // Paid for, and gone from the board.
    it.in_league = 1;
    it.settle(event_of(Contest::Race, 0), 0, Wear());
    it.money = 200;
    const std::size_t before = it.events.size();
    CareerEvent entered;
    check(before == 6 && it.enter(1, entered) && it.money == 120 && it.events.size() == before - 1 && entered.contest == Contest::Race && entered.laps > 0, "entering");
    it.money = 10;
    check(!it.enter(0, entered) && it.money == 10 && !it.hurdle(it.events[0]).empty(), "enters without the fee");
    check(it.hurdle(it.events.back()).empty(), "the free one isn't");
    it.cars[0].wear.health[damage::kEngine] = 10;
    check(!it.hurdle(it.events.back()).empty(), "a dead engine passes the inspection");
}

void test_tyres() {
    Career it(5);
    it.cars = {car_of(0, 100)};
    it.money = 400;
    check(it.has(Tyres::AllTerrain) && !it.has(Tyres::Slicks) && !it.fit(Tyres::Slicks) && !it.buy_tyres(Tyres::AllTerrain), "fits a set that isn't theirs");
    check(it.buy_tyres(Tyres::Slicks) && it.money == 400 - tyre_set(Tyres::Slicks).price && it.fitted == Tyres::Slicks, "buying a set");
    check(!it.buy_tyres(Tyres::Rain) && !it.has(Tyres::Rain), "bought with no money");
    it.money = 5000;
    check(!it.buy_tyres(Tyres::Slicks) && !it.buy_tyres(Tyres::Count) && !it.buy_tyres(static_cast<Tyres>(-1)) && !it.fit(static_cast<Tyres>(31)) && it.money == 5000, "bought twice, or what there isn't");
    check(it.fit(Tyres::AllTerrain) && it.fitted == Tyres::AllTerrain && it.fit(Tyres::Slicks), "can't change back");
    it.sell(0);
    check(it.has(Tyres::Slicks), "sold with the car");

    // Written down, and a career from before there were any still loads.
    it.buy_tyres(Tyres::Mud);
    const std::string text = it.save();
    Career back(6);
    check(back.load(text) && back.has(Tyres::Mud) && back.has(Tyres::Slicks) && !back.has(Tyres::Snow) && back.fitted == Tyres::Mud && back.save() == text, "tyres aren't kept");
    const std::size_t from = text.find("tyres "), to = text.find('\n', from) + 1;
    check(back.load(text.substr(0, from) + text.substr(to)) && back.tyre_sets == 1 && back.fitted == Tyres::AllTerrain && back.money == it.money, "an older career");
    check(back.load(text.substr(0, from) + "tyres 8 5\n" + text.substr(to)) && back.tyre_sets == 9 && back.fitted == Tyres::AllTerrain, "fitted without having them");
    back.start_over();
    check(back.tyre_sets == 1 && back.fitted == Tyres::AllTerrain, "tyres from the last career");

    double before = 0.0;
    for (int in = 0; in < kLeagues; ++in) {
        CareerEvent event = event_of(Contest::Race, in);
        event.paving = 1;
        event.weather = 1;
        int right = 0, all = 0;
        for (event.seed = 1; event.seed < 200; ++event.seed) {
            for (const Tyres each : Career::rival_tyres(event)) {
                ++all;
                right += each == Tyres::Rain ? 1 : 0;
            }
        }
        const double share = static_cast<double>(right) / all;
        check(share > before + 0.1 && all == 199 * league(in).rivals, "a better league doesn't know its tyres better");
        before = share;
    }
    check(before > 0.9, "the final is on the wrong tyres");
}

void test_leagues() {
    Career it(5);
    it.cars = {car_of(0, 100)};
    int needed = 0;
    for (int i = 0; i < kLeagues; ++i) {
        needed += league(i).wins;
    }
    for (int i = 0; i < needed; ++i) {
        check(!it.champion, "champion too soon");
        it.settle(event_of(Contest::Race, it.in_league), 1, Wear());
    }
    check(it.champion && it.in_league == kLeagues - 1, "never the champion");
    it.settle(event_of(Contest::Race, it.in_league), 1, Wear());
    check(it.champion && it.in_league == kLeagues - 1 && it.news.size() == 1, "champion twice");
    Career other(6);
    other.cars = {car_of(0, 100)};
    other.in_league = 2;
    other.settle(event_of(Contest::Race, 0), 1, Wear());
    check(other.league_wins == 0 && other.wins == 1, "wins in the backyard count further up");
}

void test_never_stuck() {
    for (std::uint64_t seed = 1; seed < 200; ++seed) {
        const std::string who = "seed " + std::to_string(seed);
        Career it(seed);
        check(it.can_buy(0) && Career::runs(it.lot[0]) && it.cars.empty() && it.events.size() == 5, who + ": nothing to begin with");
        it.in_league = static_cast<int>(seed % kLeagues);
        it.cars.assign(1 + seed % 4, car_of(static_cast<int>(seed % kStyles), 0));
        it.current = 0;
        it.money = 0;
        it.settle(event_of(Contest::Hill, 0), 0, it.cars[0].wear);
        while (static_cast<int>(it.cars.size()) >= Career::kMostCars) {
            it.sell(0);
        }
        int found = -1;
        for (int i = 0; i < static_cast<int>(it.lot.size()); ++i) {
            found = it.can_buy(i) && Career::runs(it.lot[static_cast<std::size_t>(i)]) ? i : found;
        }
        const bool mends = std::any_of(it.cars.begin(), it.cars.end(), [&](const CareerCar& each) { return Career::repair_cost(each, Job::Engine) <= it.money; });
        check(found >= 0 || mends, who + ": nothing to drive");
        if (found >= 0) {
            it.buy(found);
        }
        check(mends || std::any_of(it.events.begin(), it.events.end(), [&](const CareerEvent& each) { return it.hurdle(each).empty(); }), who + ": nothing to enter");
    }
}

// Somebody of middling luck who does whatever comes to mind, for years.
void test_careers() {
    std::mt19937 any(3);
    const auto chance = [&](double much) { return std::uniform_real_distribution<double>(0.0, 1.0)(any) < much; };
    const auto one_of = [&](std::size_t count) { return static_cast<int>(any() % std::max<std::size_t>(count, 1)); };
    int champions = 0, weeks = 0, gifts = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        Career it(seed);
        const std::string who = "career " + std::to_string(seed);
        int title = 0;
        for (int week = 1; week <= 400; ++week) {
            // Mends what it can, engine first; buys if nothing runs.
            for (const Job job : {Job::Engine, Job::Radiator, Job::Wheels}) {
                if (it.car() && Career::condition(*it.car(), job) < 0.6) {
                    it.repair(it.current, job);
                }
            }
            if (chance(0.1)) {
                it.sell(one_of(it.cars.size()));
            }
            for (int tries = 0; tries < 8 && (!it.car() || !Career::runs(*it.car())); ++tries) {
                for (int i = 0; i < static_cast<int>(it.cars.size()); ++i) {
                    it.current = Career::runs(it.cars[static_cast<std::size_t>(i)]) ? i : it.current;
                }
                if (it.car() && Career::runs(*it.car())) {
                    break;
                }
                if (static_cast<int>(it.cars.size()) >= Career::kMostCars) {
                    it.sell(0);
                }
                for (int i = static_cast<int>(it.lot.size()) - 1; i >= 0; --i) {
                    if (it.can_buy(i) && Career::runs(it.lot[static_cast<std::size_t>(i)])) {
                        gifts += it.lot[static_cast<std::size_t>(i)].gift;
                        it.buy(i);
                        break;
                    }
                }
                it.repair(it.current, Job::Engine);
            }
            int at = one_of(it.events.size());
            for (int i = 0; i < static_cast<int>(it.events.size()) && !it.hurdle(it.events[static_cast<std::size_t>(at)]).empty(); ++i) {
                at = i;
            }
            CareerEvent event;
            if (!it.enter(at, event)) {
                check(false, who + ": stuck in week " + std::to_string(week));
                break;
            }
            const int field = league(event.league).rivals + 1;
            const int place = chance(0.3) ? 1 : 1 + one_of(static_cast<std::size_t>(field));
            Wear wear = it.car()->wear;
            for (std::uint8_t& health : wear.health) {
                health = static_cast<std::uint8_t>(std::max(0, health - one_of(45)));
            }
            it.settle(event, place, wear, chance(0.03));
            check(it.money >= 0 && it.money % 5 == 0, who + ": owes money");
            title = title == 0 && it.champion ? week : title;
            ++weeks;
        }
        champions += title > 0;
    }
    check(champions >= 30, "hardly anybody gets to the top");
    check(weeks == 40 * 400, "somebody got stuck");
    std::printf("%d of 40 champions, %d gifts in %d weeks\n", champions, gifts, weeks);
}

void test_rivals() {
    for (int in = 0; in < kLeagues; ++in) {
        CareerEvent event = event_of(Contest::Race, in);
        event.seed = 77;
        const std::vector<CareerCar> once = Career::rivals(event), twice = Career::rivals(event);
        check(static_cast<int>(once.size()) == league(in).rivals && once.size() <= 15, "how many");
        double shape = 0.0;
        for (std::size_t i = 0; i < once.size(); ++i) {
            check(once[i].wear.health == twice[i].wear.health && once[i].style == twice[i].style, "others each time");
            check(once[i].wear.health[damage::kEngine] >= 50 && once[i].wear.health[damage::kRadiator] >= 40, "theirs won't start");
            shape += Career::condition(once[i], Job::Everything) / static_cast<double>(once.size());
        }
        check(in < 4 || shape > 0.8, "the best drive wrecks");
    }
}

bool same(const CareerCar& a, const CareerCar& b) {
    if (a.style != b.style || a.paint != b.paint || a.gift != b.gift || a.wear.health != b.wear.health || a.wear.lost != b.wear.lost || a.wear.marks.size() != b.wear.marks.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.wear.marks.size(); ++i) {
        const Impact &p = a.wear.marks[i], &q = b.wear.marks[i];
        if ((p.point - q.point).length() > 0.002 || (p.push - q.push).length() > 0.003 || std::abs(p.damage - q.damage) > 0.051 || std::abs(p.impulse - q.impulse) > 0.51) {
            return false;
        }
    }
    return true;
}

void test_saving() {
    Career it(9);
    it.buy(1);
    it.buy(0);
    it.cars[0].wear.lost = 0x80000001u;
    it.settle(event_of(Contest::Race, 0), 1, it.cars[0].wear);
    const std::string text = it.save();
    Career back(1);
    check(back.load(text), "can't be read back");
    check(back.save() == text && back.money == it.money && back.wins == 1 && back.news == it.news && back.current == it.current, "the numbers");
    check(back.cars.size() == it.cars.size() && back.lot.size() == it.lot.size() && back.events.size() == it.events.size(), "how many");
    for (std::size_t i = 0; i < std::min(back.cars.size(), it.cars.size()); ++i) {
        check(same(back.cars[i], it.cars[i]), "a car");
    }
    for (std::size_t i = 0; i < std::min(back.lot.size(), it.lot.size()); ++i) {
        check(same(back.lot[i], it.lot[i]), "one for sale");
    }
    Career again(2);
    check(again.load(back.save()) && again.save() == back.save(), "saving twice changes it");
    // Playing on goes the same way, so that loading again doesn't change what's for sale.
    it.load(text);
    back.settle(event_of(Contest::Race, 0), 1, Wear());
    it.settle(event_of(Contest::Race, 0), 1, Wear());
    check(back.save() == it.save(), "it plays on differently");
    // As Windows would write it.
    std::string windows;
    for (const char letter : text) {
        windows += letter == '\n' ? "\r\n" : std::string(1, letter);
    }
    check(again.load(windows) && again.load(text), "line ends");

    // Cut off anywhere, or full of nonsense: read properly or not at all.
    const std::string whole = again.save();
    for (std::size_t length = 0; length + 1 < text.size(); length += 7) {
        const bool read = again.load(text.substr(0, length));
        check(!read && again.save() == whole, "half a file is read");
    }
    std::mt19937 any(8);
    int read = 0;
    for (int i = 0; i < 3000; ++i) {
        std::string broken = text;
        for (int k = 0; k < 1 + i % 6; ++k) {
            broken[any() % broken.size()] = static_cast<char>(any() % 3 ? '0' + any() % 10 : any() % 256);
        }
        Career one(1);
        read += one.load(broken);
        const int count = static_cast<int>(one.cars.size());
        check(one.money >= 0 && one.in_league >= 0 && one.in_league < kLeagues && count <= Career::kMostCars && one.current >= 0 && one.current < std::max(count, 1) && !one.events.empty(), "nonsense gets in");
        for (const CareerCar& each : one.cars) {
            check(static_cast<int>(each.style) < kStyles && each.paint < Career::kPaints && Career::price(each) > 0 && each.wear.marks.size() <= Wear::kMostMarks, "a nonsense car");
        }
    }
    check(read > 0, "nothing at all can be read");
    check(!again.load("") && !again.load("demolition-hill career 2\nend\n"), "something else is read");
    // Whatever was on the board, there's something free.
    Career paid(4);
    paid.in_league = 3;
    paid.events = {event_of(Contest::Hill, 3)};
    check(again.load(paid.save()) && std::any_of(again.events.begin(), again.events.end(), [](const CareerEvent& each) { return Career::fee(each) == 0; }), "nothing free left");
}

// A worn car is the same wreck again, and mended it's whole.
void test_wear() {
    const Pose still;
    for (int style = 0; style < kStyles; ++style) {
        const std::string who = "worn, style " + std::to_string(style);
        const BodyStyle which = static_cast<BodyStyle>(style);
        const CarSetup setup = car_setup(which);
        Wreck first(setup, which, 7);
        for (int i = 0; i < 90; ++i) {
            const double side = i % 2 ? 1.0 : -1.0;
            first.touch(static_cast<std::uint64_t>(i), {side * (i % 5) * 0.2, 0.1, i % 3 ? -2.7 : 2.7}, {0.0, 0.0, i % 3 ? 1.0 : -1.0}, i < 6 ? 13000.0 : 2000.0);
            for (int k = 0; k < 30; ++k) {
                first.step(1.0 / 60.0, still, {}, 0.0, -0.7);
            }
        }
        const Wear was = first.worn();
        check(was.lost != 0 && was.marks.size() == Wear::kMostMarks, who + ": nothing happened to it");
        check(std::count_if(was.marks.begin(), was.marks.end(), [](const Impact& each) { return each.damage > 0.0; }) >= 5, who + ": the big ones are forgotten");
        Wreck second(setup, which, 7);
        second.wear(was);
        second.step(1.0 / 60.0, still, {}, 0.0, -0.7);
        check(second.broken_off().empty() && second.impacts().empty(), who + ": it all happens again");
        check(second.all_health() == first.all_health(), who + ": another health");
        for (std::size_t i = 0; i < second.pieces().size(); ++i) {
            check(second.pieces()[i].state == first.pieces()[i].state, who + ": other pieces");
        }
        const Wear again = second.worn();
        check(again.lost == was.lost && again.marks.size() == was.marks.size(), who + ": it wears by itself");
        second.repair();
        const Wear mended = second.worn();
        check(mended.lost == 0 && mended.marks.empty() && mended.health == Wear().health, who + ": not whole");

        // Used ones look it, on the sides that are.
        CareerCar used = car_of(style, 100);
        check(used.wear.marks.empty(), who + ": a perfect one has dents");
        used.wear.health[damage::kLeft] = 30;
        used.wear.scuff(which, 3);
        check(used.wear.marks.size() >= 3 && std::all_of(used.wear.marks.begin(), used.wear.marks.end(), [](const Impact& each) { return each.point.x < -0.5 && each.push.x > 0.5; }), who + ": dents on the wrong side");
        Dent dent;
        check(dent_from(used.wear.marks[0], dent) && dent.bends, who + ": they don't show");
    }
}

}  // namespace

int main() {
    test_prices();
    test_repairs();
    test_events();
    test_tyres();
    test_leagues();
    test_never_stuck();
    test_careers();
    test_rivals();
    test_saving();
    test_wear();
    std::printf(failures == 0 ? "all career checks passed\n" : "%d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
