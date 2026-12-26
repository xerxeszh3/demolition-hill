// SPDX-License-Identifier: GPL-3.0-or-later
// After Jim Smith's career.gd; see the header.
#include "dh/port/career.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "dh/port/conditions.hpp"

namespace dh::port {
namespace {

constexpr League kAll[kLeagues] = {
    {"Backyard", 500, 0, 3, 0.0, 2, "A field behind somebody's barn, a trailer on loan and a few rows of hay bales. It costs nothing to enter, and it's where everyone begins."},
    {"County fair", 900, 80, 5, 0.25, 3, "The county fair has a gap in its programme, and you're in it. The money's better, and from here on you pay to enter."},
    {"Regional", 1500, 150, 8, 0.5, 3, "People have heard of you. This lot race every weekend, and some of them know your car by now."},
    {"State", 2500, 250, 11, 0.75, 4, "The state championship: full stands, a full grid, and nobody on it by luck."},
    {"National", 4000, 400, 15, 1.0, 1, "The national final. Fifteen of the best, and you in whatever got you here. Win one, and it's yours."},
};
constexpr const char* kChampion = "National champion! There's nothing left to prove, but the gate stays open.";

// What a perfect one costs, about in line with how good it is. Sedan, coupe, wagon, hatch, van, muscle.
constexpr int kPrices[] = {1200, 1400, 1400, 800, 1900, 3600};
static_assert(sizeof(kPrices) / sizeof(kPrices[0]) == static_cast<std::size_t>(BodyStyle::Count));
constexpr double kScrap = 0.2;   // share of it left in a complete wreck
constexpr double kResale = 0.6;  // what the lot pays of a car's price
// Mending everything on a wreck, as a share of a perfect one's price. More than
// the wreck lacks in price, so that doing up wrecks to sell them never pays.
constexpr double kRepair = 0.9;
// How much each zone counts, adding up to 1.
constexpr double kWorth[damage::kZoneCount] = {0.1, 0.1, 0.1, 0.1, 0.3, 0.1, 0.05, 0.05, 0.05, 0.05};
constexpr double kShares[] = {1.0, 0.5, 0.25};  // of the purse, by place
constexpr int kLaps[kLeagues] = {3, 4, 5, 5, 6};
constexpr int kRoadLaps[kLeagues] = {2, 2, 3, 3, 4};
constexpr int kMostMoney = 100'000'000;
constexpr const char* kFirstLine = "demolition-hill career 1";

bool part_of(Job job, int zone) {
    switch (job) {
        case Job::Engine: return zone == damage::kEngine;
        case Job::Radiator: return zone == damage::kRadiator;
        case Job::Body: return zone <= damage::kRight;
        case Job::Wheels: return zone >= damage::kWheelFL;
        default: return true;
    }
}

int round_off(double amount) { return static_cast<int>(std::lround(amount / 5.0)) * 5; }

std::uint64_t roll(std::uint64_t& state) {
    state += 0x9e3779b97f4a7c15ULL;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
double roll(std::uint64_t& state, double from, double to) { return from + (to - from) * static_cast<double>(roll(state) >> 11) / 9007199254740992.0; }
int roll(std::uint64_t& state, int count) { return static_cast<int>(roll(state) % static_cast<std::uint64_t>(count)); }

double list_price(BodyStyle style) { return kPrices[std::clamp(static_cast<int>(style), 0, static_cast<int>(BodyStyle::Count) - 1)]; }

void write(std::ostringstream& out, const char* what, const CareerCar& car) {
    out << what << ' ' << static_cast<int>(car.style) << ' ' << car.paint << ' ' << (car.gift ? 1 : 0);
    for (const std::uint8_t health : car.wear.health) {
        out << ' ' << static_cast<int>(health);
    }
    out << ' ' << car.wear.lost << ' ' << car.wear.marks.size();
    for (const Impact& mark : car.wear.marks) {
        for (const double number : {mark.point.x, mark.point.y, mark.point.z, mark.push.x, mark.push.y, mark.push.z}) {
            out << ' ' << std::lround(number * 1000.0);
        }
        out << ' ' << std::lround(mark.impulse) << ' ' << std::lround(mark.damage * 10.0);
    }
    out << '\n';
}

// Whole numbers from a line, each kept within bounds.
struct Reader {
    std::istringstream in;
    bool good = true;

    long long number(long long least, long long most) {
        long long value = 0;
        if (!(in >> value)) {
            good = false;
            return least;
        }
        return std::clamp(value, least, most);
    }
    int whole(int least, int most) { return static_cast<int>(number(least, most)); }
};

CareerCar read_car(Reader& from) {
    CareerCar car;
    car.style = static_cast<BodyStyle>(from.whole(0, static_cast<int>(BodyStyle::Count) - 1));
    car.paint = from.whole(0, Career::kPaints - 1);
    car.gift = from.whole(0, 1) == 1;
    for (std::uint8_t& health : car.wear.health) {
        health = static_cast<std::uint8_t>(from.whole(0, 100));
    }
    car.wear.lost = static_cast<std::uint32_t>(from.number(0, 0xffffffffLL));
    const int marks = from.whole(0, static_cast<int>(Wear::kMostMarks));
    for (int i = 0; i < marks && from.good; ++i) {
        Impact mark;
        for (double* number : {&mark.point.x, &mark.point.y, &mark.point.z}) {
            *number = from.whole(-4000, 4000) / 1000.0;
        }
        for (double* number : {&mark.push.x, &mark.push.y, &mark.push.z}) {
            *number = from.whole(-1000, 1000) / 1000.0;
        }
        mark.impulse = from.whole(0, 200000);
        mark.damage = from.whole(0, 1000) / 10.0;
        if (mark.push.length() < 0.5) {
            from.good = false;
        } else {
            car.wear.marks.push_back(mark);
        }
    }
    return car;
}

}  // namespace

const League& league(int index) { return kAll[std::clamp(index, 0, kLeagues - 1)]; }

Career::Career(std::uint64_t seed) : state_(seed) { start_over(); }

void Career::start_over() {
    money = kStartMoney;
    in_league = league_wins = wins = played = current = 0;
    champion = false;
    tyre_sets = 1;
    fitted = Tyres::AllTerrain;
    cars.clear();
    news = {league(0).story};
    // The first car has to be one they can pay for, with something left over.
    do {
        new_week();
    } while (!can_buy(0) || !runs(lot[0]) || lot[0].gift);
}

const CareerCar* Career::car() const {
    return current >= 0 && current < static_cast<int>(cars.size()) ? &cars[static_cast<std::size_t>(current)] : nullptr;
}

double Career::condition(const CareerCar& car, Job job) {
    double sum = 0.0, whole = 0.0;
    for (int zone = 0; zone < damage::kZoneCount; ++zone) {
        if (part_of(job, zone)) {
            sum += kWorth[zone] * car.wear.health[static_cast<std::size_t>(zone)] / damage::kFullHealth;
            whole += kWorth[zone];
        }
    }
    return sum / whole;
}

int Career::price(const CareerCar& car) { return round_off(list_price(car.style) * (kScrap + (1.0 - kScrap) * condition(car, Job::Everything))); }

int Career::resale(const CareerCar& car) { return car.gift ? 0 : round_off(price(car) * kResale); }

int Career::repair_cost(const CareerCar& car, Job job) {
    double missing = 0.0;
    for (int zone = 0; zone < damage::kZoneCount; ++zone) {
        if (part_of(job, zone)) {
            missing += kWorth[zone] * (1.0 - car.wear.health[static_cast<std::size_t>(zone)] / damage::kFullHealth);
        }
    }
    return missing <= 1e-9 ? 0 : std::max(round_off(list_price(car.style) * kRepair * missing), 5);
}

bool Career::runs(const CareerCar& car) { return car.wear.health[damage::kEngine] >= kWorstEngine; }

bool Career::can_buy(int offer) const {
    return offer >= 0 && offer < static_cast<int>(lot.size()) && static_cast<int>(cars.size()) < kMostCars && (lot[static_cast<std::size_t>(offer)].gift || price(lot[static_cast<std::size_t>(offer)]) <= money);
}

bool Career::buy(int offer) {
    if (!can_buy(offer)) {
        return false;
    }
    const auto it = lot.begin() + offer;
    money -= it->gift ? 0 : price(*it);
    cars.push_back(*it);
    lot.erase(it);
    current = static_cast<int>(cars.size()) - 1;
    help_out();
    return true;
}

bool Career::sell(int which) {
    if (which < 0 || which >= static_cast<int>(cars.size())) {
        return false;
    }
    money = std::min(money + resale(cars[static_cast<std::size_t>(which)]), kMostMoney);
    cars.erase(cars.begin() + which);
    current = std::clamp(which < current ? current - 1 : current, 0, std::max(static_cast<int>(cars.size()) - 1, 0));
    help_out();
    return true;
}

bool Career::repair(int which, Job job) {
    if (which < 0 || which >= static_cast<int>(cars.size())) {
        return false;
    }
    CareerCar& it = cars[static_cast<std::size_t>(which)];
    const int cost = repair_cost(it, job);
    if (cost == 0 || cost > money) {
        return false;
    }
    money -= cost;
    for (int zone = 0; zone < damage::kZoneCount; ++zone) {
        if (part_of(job, zone)) {
            it.wear.health[static_cast<std::size_t>(zone)] = 100;
        }
    }
    if (job == Job::Body || job == Job::Everything) {
        it.wear.marks.clear();
        it.wear.lost = 0;
    }
    help_out();
    return true;
}

bool Career::buy_tyres(Tyres tyres) {
    const int which = static_cast<int>(tyres);
    if (which < 0 || which >= kTyreSets || has(tyres) || tyre_set(tyres).price > money) {
        return false;
    }
    money -= tyre_set(tyres).price;
    tyre_sets |= 1u << which;
    fitted = tyres;
    help_out();
    return true;
}

bool Career::fit(Tyres tyres) {
    const int which = static_cast<int>(tyres);
    if (which < 0 || which >= kTyreSets || !has(tyres)) {
        return false;
    }
    fitted = tyres;
    return true;
}

bool Career::raining(const CareerEvent& event) { return rains(static_cast<Weather>(event.weather), paving(event)); }

int Career::prize(const CareerEvent& event, int place) {
    // Only two get anything for the trailer.
    const int paid = event.contest == Contest::Hill ? 2 : 3;
    return place < 1 || place > paid ? 0 : round_off(league(event.league).purse * kShares[place - 1]);
}

std::string Career::hurdle(const CareerEvent& event) const {
    if (cars.empty()) {
        return "You need a car first.";
    }
    if (!runs(*car())) {
        return "That engine won't get through the inspection. Mend it, or take another car.";
    }
    if (fee(event) > money) {
        return "You can't pay the entry fee.";
    }
    return "";
}

bool Career::enter(int index, CareerEvent& entered) {
    if (index < 0 || index >= static_cast<int>(events.size()) || !hurdle(events[static_cast<std::size_t>(index)]).empty()) {
        return false;
    }
    entered = events[static_cast<std::size_t>(index)];
    events.erase(events.begin() + index);
    money -= fee(entered);
    return true;
}

void Career::settle(const CareerEvent& event, int place, const Wear& wear, bool gave_up) {
    ++played;
    if (car()) {
        cars[static_cast<std::size_t>(current)].wear = wear;
    }
    const int won = gave_up ? 0 : prize(event, place);
    money = std::min(money + won, kMostMoney);
    news.clear();
    if (gave_up) {
        news.push_back("You left early: no prize.");
    } else if (won > 0) {
        const char* const names[] = {"First", "Second", "Third"};
        news.push_back(std::string(names[place - 1]) + " place: you won " + dollars(won) + ".");
    } else {
        news.push_back("No prize this time.");
    }
    if (car() && !runs(*car())) {
        news.push_back("The car won't run again without a new engine.");
    }
    if (won > 0 && place == 1) {
        ++wins;
        if (event.league == in_league) {
            win_in_league();
        }
    }
    new_week();
}

void Career::win_in_league() {
    ++league_wins;
    if (league_wins < league(in_league).wins) {
        return;
    }
    if (in_league + 1 < kLeagues) {
        ++in_league;
        league_wins = 0;
        news.push_back(league(in_league).story);
    } else if (!champion) {
        champion = true;
        news.push_back(kChampion);
    }
}

double Career::dice(double from, double to) { return roll(state_, from, to); }
int Career::dice(int count) { return roll(state_, count); }

// Worn unevenly, and looks it.
CareerCar Career::used_car(std::uint64_t& state, double shape) {
    CareerCar car;
    car.style = static_cast<BodyStyle>(roll(state, static_cast<int>(BodyStyle::Count)));
    car.paint = roll(state, kPaints);
    for (std::uint8_t& health : car.wear.health) {
        health = static_cast<std::uint8_t>(std::clamp(std::lround((shape + roll(state, -0.22, 0.22)) * 100.0), 5L, 100L));
    }
    // Nobody brings one that won't start.
    std::uint8_t& engine = car.wear.health[damage::kEngine];
    engine = std::max(engine, static_cast<std::uint8_t>(kWorstEngine + 10));
    car.wear.scuff(car.style, static_cast<std::uint32_t>(roll(state)));
    return car;
}

CareerEvent Career::new_event(Contest contest, int in_this) {
    // The early ones are plain; the weather and the tracks get worse.
    const double wild = league(in_this).skill;
    CareerEvent event;
    event.contest = contest;
    event.league = in_this;
    event.paving = dice(0.0, 1.0) < 0.15 + wild * 0.5 ? dice(3) : contest == Contest::Road ? 1 : 0;
    event.time = dice(4);
    event.weather = dice(0.0, 1.0) < 0.15 + wild * 0.3 ? 1 + dice(2) : 0;
    event.laps = contest == Contest::Road ? kRoadLaps[in_this] : contest == Contest::Race || contest == Contest::Eight ? kLaps[in_this] : 0;
    event.seed = static_cast<std::uint32_t>(roll(state_)) | 1u;
    return event;
}

void Career::new_week() {
    events.clear();
    for (int i = 0; i < static_cast<int>(Contest::Count); ++i) {
        events.push_back(new_event(static_cast<Contest>(i), in_league));
    }
    if (in_league > 0) {
        // No fee, so nobody is ever too broke to race.
        events.push_back(new_event(static_cast<Contest>(dice(static_cast<int>(Contest::Count))), 0));
    }
    lot.clear();
    for (int i = 0; i < kLotSize; ++i) {
        // From worn out to nearly new.
        lot.push_back(used_car(state_, 0.3 + 0.65 * (i + dice(0.0, 1.0)) / kLotSize));
    }
    std::stable_sort(lot.begin(), lot.end(), [](const CareerCar& a, const CareerCar& b) { return price(a) < price(b); });
    help_out();
}

// Out of cars that run, and too broke to buy or mend one: somebody has an old
// one they want rid of.
void Career::help_out() {
    if (static_cast<int>(cars.size()) >= kMostCars) {
        return;  // no room for another: sell one first
    }
    if (std::any_of(cars.begin(), cars.end(), runs)) {
        return;
    }
    for (int i = 0; i < static_cast<int>(lot.size()); ++i) {
        if (can_buy(i) && runs(lot[static_cast<std::size_t>(i)])) {
            return;
        }
    }
    if (std::any_of(cars.begin(), cars.end(), [this](const CareerCar& it) { return repair_cost(it, Job::Engine) <= money; })) {
        return;
    }
    CareerCar gift = used_car(state_, 0.45);
    gift.style = BodyStyle::Hatch;
    std::uint8_t& engine = gift.wear.health[damage::kEngine];
    std::uint8_t& radiator = gift.wear.health[damage::kRadiator];
    engine = std::max<std::uint8_t>(engine, 60);
    radiator = std::max<std::uint8_t>(radiator, 50);
    gift.wear.scuff(gift.style, static_cast<std::uint32_t>(roll(state_)));
    gift.gift = true;
    lot.insert(lot.begin(), gift);
}

std::vector<CareerCar> Career::rivals(const CareerEvent& event) {
    const League& it = league(event.league);
    std::uint64_t state = event.seed;
    std::vector<CareerCar> all;
    for (int i = 0; i < it.rivals; ++i) {
        CareerCar rival = used_car(state, roll(state, 0.45 + 0.4 * it.skill, 1.0));
        // Theirs starts, whatever the rest is like.
        std::uint8_t& engine = rival.wear.health[damage::kEngine];
        std::uint8_t& radiator = rival.wear.health[damage::kRadiator];
        engine = std::max<std::uint8_t>(engine, 50);
        radiator = std::max<std::uint8_t>(radiator, 40);
        all.push_back(rival);
    }
    return all;
}

std::vector<Tyres> Career::rival_tyres(const CareerEvent& event) {
    const League& it = league(event.league);
    return crowd_tyres(it.rivals, 0.15 + 0.8 * it.skill, paving(event), raining(event), event.seed);
}

std::string Career::dollars(int amount) {
    std::string text = std::to_string(std::abs(amount));
    for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3) {
        text.insert(static_cast<std::size_t>(at), ",");
    }
    return (amount < 0 ? "-$" : "$") + text;
}

std::string Career::save() const {
    std::ostringstream out;
    out << kFirstLine << '\n';
    out << "dice " << state_ << '\n';
    out << "money " << money << '\n';
    out << "league " << in_league << ' ' << league_wins << ' ' << wins << ' ' << played << ' ' << (champion ? 1 : 0) << '\n';
    out << "current " << current << '\n';
    out << "tyres " << tyre_sets << ' ' << static_cast<int>(fitted) << '\n';
    for (const CareerCar& it : cars) {
        write(out, "car", it);
    }
    for (const CareerCar& it : lot) {
        write(out, "lot", it);
    }
    for (const CareerEvent& it : events) {
        out << "event " << static_cast<int>(it.contest) << ' ' << it.league << ' ' << it.paving << ' ' << it.time << ' ' << it.weather << ' ' << it.laps << ' ' << it.seed << '\n';
    }
    for (const std::string& line : news) {
        out << "news " << line << '\n';
    }
    out << "end\n";
    return out.str();
}

bool Career::load(const std::string& text) {
    std::istringstream lines(text);
    std::string line;
    const auto next = [&] {
        if (!std::getline(lines, line)) {
            return false;
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        return true;
    };
    if (!next() || line != kFirstLine) {
        return false;
    }
    Career read = *this;
    read.cars.clear();
    read.lot.clear();
    read.events.clear();
    read.news.clear();
    read.tyre_sets = 1;  // from before there were any to buy
    read.fitted = Tyres::AllTerrain;
    bool ended = false, paid = false, placed = false;
    while (!ended && next()) {
        Reader from{std::istringstream(line)};
        std::string what;
        from.in >> what;
        if (what == "end") {
            ended = true;
        } else if (what == "dice") {
            from.good = static_cast<bool>(from.in >> read.state_);
        } else if (what == "money") {
            read.money = from.whole(0, kMostMoney);
            paid = true;
        } else if (what == "league") {
            read.in_league = from.whole(0, kLeagues - 1);
            read.league_wins = from.whole(0, 1'000'000);
            read.wins = from.whole(0, 1'000'000);
            read.played = from.whole(0, 1'000'000);
            read.champion = from.whole(0, 1) == 1;
            placed = true;
        } else if (what == "current") {
            read.current = from.whole(0, kMostCars - 1);
        } else if (what == "tyres") {
            read.tyre_sets = static_cast<std::uint32_t>(from.whole(0, (1 << kTyreSets) - 1)) | 1u;
            read.fitted = static_cast<Tyres>(from.whole(0, kTyreSets - 1));
            read.fitted = read.has(read.fitted) ? read.fitted : Tyres::AllTerrain;
        } else if (what == "car" && static_cast<int>(read.cars.size()) < kMostCars) {
            read.cars.push_back(read_car(from));
        } else if (what == "lot" && static_cast<int>(read.lot.size()) <= kLotSize) {
            read.lot.push_back(read_car(from));
        } else if (what == "event" && static_cast<int>(read.events.size()) <= static_cast<int>(Contest::Count)) {
            CareerEvent event;
            event.contest = static_cast<Contest>(from.whole(0, static_cast<int>(Contest::Count) - 1));
            event.league = from.whole(0, kLeagues - 1);
            event.paving = from.whole(0, 2);
            event.time = from.whole(0, 3);
            event.weather = from.whole(0, 2);
            event.laps = from.whole(0, 50);
            event.seed = static_cast<std::uint32_t>(from.number(1, 0xffffffffLL));
            const bool racing = event.contest != Contest::Hill && event.contest != Contest::Derby;
            event.laps = racing ? std::max(event.laps, 1) : 0;
            read.events.push_back(event);
        } else if (what == "news" && read.news.size() < 8) {
            read.news.push_back(line.substr(std::min<std::size_t>(5, line.size())).substr(0, 300));
        }
        if (!from.good) {
            return false;
        }
    }
    if (!ended || !paid || !placed) {
        return false;
    }
    read.current = std::clamp(read.current, 0, std::max(static_cast<int>(read.cars.size()) - 1, 0));
    // There's always something that costs nothing to enter.
    if (std::none_of(read.events.begin(), read.events.end(), [](const CareerEvent& it) { return fee(it) == 0; })) {
        read.new_week();
    }
    read.help_out();
    *this = std::move(read);
    return true;
}

}  // namespace dh::port
