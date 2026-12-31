// SPDX-License-Identifier: GPL-3.0-or-later
// The arcade races: what's in the crates, what it does to the cars, bots that
// use it all, and guests who hear about it. After game/tests/test_arcade.gd of
// Jim Smith's Demolition Hill.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <future>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "dh/port/arcade.hpp"
#include "dh/port/own_track.hpp"
#include "dh/port/race_driver.hpp"
#include "dh/port/road.hpp"
#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

std::atomic<int> failures{0};  // some races run side by side
constexpr double kStep = 1.0 / 120.0;

void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 25) {
        std::printf("FAIL %s\n", what.c_str());
    }
}

CarSetup tuned(BodyStyle style) {
    CarSetup setup = car_setup(style);
    make_arcade(setup);
    return setup;
}

struct Racer {
    TestCar car;
    RaceDriver driver;
    LapClock clock;
    vehicle::DriverInput keys;
    bool drives = false;  // by itself
};

// A round of it, with test bodies for cars.
struct Game {
    OvalTrack track;
    std::vector<Racer> racers;
    CrashTest crashes;
    RaceRound race;
    Arcade arcade;
    std::vector<ArcadeEvent> events;
    std::vector<Arcade::Order> orders;
    bool decides = true;

    Game(const OvalTrack& on, int cars, int laps = 3, std::uint32_t seed = 7) : track(on), crashes(track), arcade(on, cars, seed) {
        const auto ruts = std::make_shared<Ruts>(track);
        for (int i = 0; i < cars; ++i) {
            racers.push_back({TestCar(tuned(static_cast<BodyStyle>(i % 6)), 1), {}, {}, {}, false});
            racers.back().car.on_track(track, ruts);
            crashes.add(racers.back().car.setup);
            const TrackCoords slot = grid_slot(track, i, cars);
            put(i, slot.along, slot.lateral, 0.0);
        }
        race.start(cars, laps, track.lap_length());
    }
    void put(int id, double along, double lateral, double speed) {
        TestCar& car = racers[static_cast<std::size_t>(id)].car;
        Pose pose = track.pose_at(along, lateral);
        pose.origin += pose.up * 0.72;
        car.place(pose);
        car.body.linear_velocity = pose.back * -speed;
        arcade.car(id).on = {along, lateral};
        see(id);
    }
    TestCar& car(int id) { return racers[static_cast<std::size_t>(id)].car; }
    void see(int id) {
        Arcade::Car& it = arcade.car(id);
        it.pose = car(id).body.pose;
        it.velocity = car(id).body.linear_velocity;
        it.bot = racers[static_cast<std::size_t>(id)].drives;
    }
    void step(double dt = kStep) {
        std::vector<SeenCar> all;
        for (std::size_t i = 0; i < racers.size(); ++i) {
            see(static_cast<int>(i));
            all.push_back({racers[i].car.body.pose, racers[i].car.body.linear_velocity, static_cast<int>(i)});
        }
        arcade.step(dt, race, decides);
        for (std::size_t i = 0; i < racers.size(); ++i) {
            Racer& me = racers[i];
            const Arcade::Influence now = arcade.influence(static_cast<int>(i));
            vehicle::HandlingModifiers changes;
            changes.grip.fill(now.grip);
            me.car.chassis.sim().set_modifiers(changes);
            if (me.drives) {
                std::vector<SeenCar> others = all;
                others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
                me.driver.top_speed = race.home(static_cast<int>(i)) ? kCoolDownSpeed : std::numeric_limits<double>::infinity();
                me.driver.go_for = arcade.bot_lane(static_cast<int>(i));
                me.driver.sticky = kArcadeGrip;
                me.keys = me.driver.update(track, me.car.chassis, me.car.body, others, dt);
            }
            me.car.find_ground();
            me.car.wheels(dt);
        }
        crashes.press(racers, dt, [](Racer& it) -> TestCar& { return it.car; });
        for (std::size_t i = 0; i < racers.size(); ++i) {
            Racer& me = racers[i];
            const Arcade::Influence now = arcade.influence(static_cast<int>(i));
            me.car.speed_up(dt);
            me.car.move(dt);
            me.car.control(me.keys, dt);
            const bool grounded = std::any_of(me.car.hits.begin(), me.car.hits.end(), [](const WheelHit& hit) { return hit.hit; });
            now.on(me.car.body, grounded, dt);
            const TrackCoords at = track.coords(me.car.body.pose.origin, me.clock.along());
            me.clock.update(at.along, track.lap_length(), dt);
            race.update(static_cast<int>(i), me.clock, true, dt);
        }
        for (const ArcadeEvent& it : arcade.take_events()) {
            events.push_back(it);
        }
        for (const Arcade::Order& it : arcade.take_orders()) {
            orders.push_back(it);
        }
    }
    void run(double seconds) {
        for (int i = 0; i < seconds / kStep; ++i) {
            step();
        }
    }
    int told(Note what, int id) const {
        return static_cast<int>(std::count_if(events.begin(), events.end(), [&](const ArcadeEvent& it) { return it.kind == ArcadeEvent::Told && it.a == static_cast<int>(what) && it.b == id; }));
    }
    int started(Effect what, int id) const {
        return static_cast<int>(std::count_if(events.begin(), events.end(), [&](const ArcadeEvent& it) { return it.kind == ArcadeEvent::Start && it.b == static_cast<int>(what) && it.a == id; }));
    }
    void hand(int id, Loot what) {
        arcade.give(id, what);
        arcade.car(id).opening = 0.0;
    }
};

// The leader gets things to defend with, the last ones things to catch up with.
void test_odds() {
    constexpr int kRolls = 20000;
    std::map<Loot, double> first, last, wreck;
    Dice dice{99};
    for (int i = 0; i < kRolls; ++i) {
        first[open_crate(0.0, 0.0, dice.roll())] += 1.0 / kRolls;
        last[open_crate(1.0, 0.0, dice.roll())] += 1.0 / kRolls;
        wreck[open_crate(0.5, 1.0, dice.roll())] += 1.0 / kRolls;
    }
    check(first[Loot::Oil] > 0.25 && first[Loot::Oil] > last[Loot::Oil] * 3.0, "the leader doesn't get oil");
    check(last[Loot::Nitro] > 0.2 && last[Loot::Nitro] > first[Loot::Nitro] * 3.0, "the last one doesn't get nitro");
    check(first[Loot::Hook] == 0.0 && first[Loot::Mud] == 0.0 && first[Loot::Toolbox] == 0.0, "the leader gets what's no use to it");
    check(first[Loot::Repair] == 0.0 && last[Loot::Repair] == 0.0 && wreck[Loot::Repair] > 0.12, "duct tape for the wrong ones");
    check(first[Loot::None] == 0.0 && open_crate(0.5, 0.5, 1.0) != Loot::None && open_crate(0.0, 0.0, 0.0) != Loot::None, "an empty crate");
}

void test_crates() {
    for (const int which : {0, 1, 2, 3}) {
        const OvalTrack track = which == 0 ? OvalTrack() : which == 1 ? OvalTrack::figure_eight() : which == 2 ? OvalTrack::road_course() : OvalTrack::county_loop();
        const Arcade arcade(track, 4, 1);
        const int rows = static_cast<int>(arcade.crates().size()) / Arcade::kAcross;
        std::printf("track %d: %d rows of crates on %.0f m, %d laps\n", which, rows, track.lap_length(), Arcade::laps_for(track.lap_length()));
        check(arcade.crates().size() % Arcade::kAcross == 0 && rows >= (which == 3 ? 8 : 1), "too few crates");
        for (const Arcade::CrateSpot& it : arcade.crates()) {
            check(std::abs(it.on.lateral) < track.track_width * 0.5 - 2.0 && std::abs(it.at.y) < 1.0, "a crate that can't be reached");
            check(std::abs(track.past_crossing(it.on.along)) > 14.0, "a crate on the crossing");
        }
    }
    check(Arcade::laps_for(OvalTrack::county_loop().lap_length()) == 3, "not three laps of the long circuit");
}

void test_opening() {
    Game game(OvalTrack::county_loop(), 2);
    const Arcade::CrateSpot crate = game.arcade.crates()[2];
    game.put(0, crate.on.along - 12.0, crate.on.lateral, 20.0);
    game.put(1, crate.on.along - 60.0, 0.0, 0.0);
    game.run(1.0);
    check(game.arcade.crates()[2].back_in > 0.0 && game.arcade.crates()[1].back_in == 0.0, "driving through a crate does nothing");
    const Loot got = game.arcade.car(0).has;
    check(got != Loot::None && game.arcade.car(0).opening > 0.0 && game.arcade.car(1).has == Loot::None, "nothing in it, or it's open at once");
    check(!game.arcade.use(0, game.race), "used before it was open");
    game.run(1.0);
    check(game.arcade.car(0).opening == 0.0 && game.arcade.car(0).has == got, "it never opens");
    // With the hands full it's only smashed.
    const Arcade::CrateSpot next = game.arcade.crates()[7];
    game.put(0, next.on.along - 5.0, next.on.lateral, 20.0);
    game.hand(0, Loot::Armor);
    game.run(0.6);
    check(game.arcade.crates()[7].back_in > 0.0 && game.arcade.car(0).has == Loot::Armor, "a crate takes away what one had");
    game.run(4.0);
    check(game.arcade.crates()[2].back_in == 0.0, "crates don't come back");
}

// The one behind throws a wrench at the one ahead: once round, and on it goes.
void test_wrench() {
    Game game(OvalTrack::county_loop(), 2);
    game.put(0, 1450.0, 0.0, 20.0);
    game.put(1, 1475.0, 3.0, 20.0);
    game.racers[0].keys.throttle = game.racers[1].keys.throttle = 0.4;
    game.hand(0, Loot::Toolbox);
    check(game.arcade.use(0, game.race) && game.arcade.car(0).uses == 2 && game.arcade.car(0).has == Loot::Toolbox, "a toolbox has three in it");
    double turned = 0.0, before = game.car(1).yaw();
    bool seen = false;
    for (int i = 0; i < 360; ++i) {
        game.step();
        const double now = game.car(1).yaw();
        turned += std::remainder(now - before, 360.0);
        before = now;
        seen |= !game.arcade.things().empty();
        if (seen && game.told(Note::GotHit, 1) && !game.arcade.car(1).is(Effect::Spin)) {
            break;
        }
    }
    const Vec3 going = game.car(1).body.linear_velocity;
    const double off = std::acos(std::clamp(-going.normalized().dot(game.car(1).body.pose.back), -1.0, 1.0)) * 180.0 / kPi;
    std::printf("hit by a wrench: turned %.0f degrees, then %.1f m/s, %.0f degrees off the way it goes\n", turned, going.length(), off);
    check(game.told(Note::GotHit, 1) == 1 && game.told(Note::GotHit, 0) == 0, "the wrench missed");
    check(std::abs(std::abs(turned) - 360.0) < 40.0, "not once round");
    check(going.length() > 4.0 && going.length() < 19.0 && off < 35.0, "it comes out of the spin the wrong way");
    check(game.arcade.car(1).is(Effect::Safe), "not safe after it");
    check(std::any_of(game.orders.begin(), game.orders.end(), [](const Arcade::Order& it) { return it.kind == Arcade::Order::Hit && it.car == 1; }), "a wrench does no damage");
    // And back over the shoulder.
    game.put(0, 1475.0, 0.0, 15.0);
    game.put(1, 1455.0, 0.0, 15.0);
    game.run(2.1);
    game.put(0, 1475.0, 0.0, 15.0);
    game.put(1, 1455.0, 0.0, 15.0);
    game.arcade.use(0, game.race, true);
    game.run(0.8);
    check(game.told(Note::GotHit, 1) == 2, "thrown back it missed");
}

void test_oil_and_bombs() {
    Game game(OvalTrack::county_loop(), 3);
    game.put(0, 1460.0, 2.0, 20.0);
    game.put(1, 1435.0, 2.0, 20.0);
    game.put(2, 1300.0, -5.0, 0.0);
    game.hand(0, Loot::Oil);
    game.arcade.use(0, game.race);
    game.run(0.3);
    check(game.arcade.things().size() == 1 && game.arcade.things()[0].what == Flung::Oil, "no slick");
    game.run(1.4);
    check(game.told(Note::GotHit, 1) == 1 && game.told(Note::GotHit, 0) == 0, "nobody slips on the oil, or whoever spilled it");
    check(game.arcade.things().size() == 1 && game.arcade.things()[0].age > 10.0, "it doesn't wear off");
    // Flung at speed it stays ahead of whoever threw it.
    game.put(0, 30.0, 0.0, 38.0);
    game.put(1, 72.0, 0.0, 26.0);
    game.run(2.0);
    game.put(0, 1430.0, 0.0, 38.0);
    game.put(1, 1462.0, 0.0, 30.0);
    game.hand(0, Loot::Bomb);
    game.arcade.use(0, game.race);
    double least = 99.0;
    Vec3 banged;
    const double height = game.car(1).body.pose.origin.y;
    double highest = 0.0;
    const std::size_t from = game.events.size();
    for (int i = 0; i < 260; ++i) {
        game.step();
        for (const Arcade::Thing& it : game.arcade.things()) {
            if (it.what == Flung::Bomb) {
                least = std::min(least, -game.car(0).body.pose.to_local(it.at).z);
            }
        }
        highest = std::max(highest, game.car(1).body.pose.origin.y - height);
    }
    for (std::size_t i = from; i < game.events.size(); ++i) {
        if (game.events[i].kind == ArcadeEvent::End && game.events[i].b == static_cast<int>(Ending::Bang)) {
            banged = game.events[i].at;
        }
    }
    std::printf("the bomb was never nearer than %.1f m, and threw the other %.2f m up\n", least, highest);
    check(least > 2.5 && banged.length() > 0.0, "the bomb falls behind");
    check(game.told(Note::GotHit, 1) == 2 && highest > 0.1 && highest < 1.6, "the bomb did nothing to them");
    // The walls hold a tire, and end a wrench.
    game.put(0, 1440.0, 8.0, 10.0);
    game.put(1, 500.0, 0.0, 0.0);
    game.car(0).body.pose.back = game.car(0).body.pose.back.rotated({0.0, 1.0, 0.0}, -0.7);
    game.car(0).body.pose.right = game.car(0).body.pose.right.rotated({0.0, 1.0, 0.0}, -0.7);
    game.see(0);
    game.hand(0, Loot::Tire);
    game.arcade.use(0, game.race);
    game.put(0, 700.0, 0.0, 0.0);
    int bounces = 0;
    for (int i = 0; i < 500; ++i) {
        game.step();
        for (const Arcade::Thing& it : game.arcade.things()) {
            if (it.what == Flung::Tire) {
                bounces = std::max(bounces, it.bounces);
                check(std::abs(game.track.coords(it.at, it.along).lateral) < game.track.track_width * 0.5, "a tire goes through the wall");
            }
        }
    }
    check(bounces > 0, "a tire doesn't bounce");
}

void test_armor() {
    Game game(OvalTrack::county_loop(), 2);
    game.put(0, 1450.0, 0.0, 15.0);
    game.put(1, 1470.0, 0.0, 15.0);
    game.hand(1, Loot::Armor);
    game.arcade.use(1, game.race);
    game.hand(0, Loot::Wrench);
    game.arcade.use(0, game.race);
    game.run(1.2);
    check(game.told(Note::Blocked, 1) == 1 && game.started(Effect::Spin, 1) == 0 && !game.arcade.car(1).is(Effect::Armor), "the armor didn't stop it");
    game.run(2.0);
    game.put(0, 1450.0, 0.0, 15.0);
    game.put(1, 1470.0, 0.0, 15.0);
    game.hand(0, Loot::Wrench);
    game.arcade.use(0, game.race);
    game.run(1.2);
    check(game.started(Effect::Spin, 1) == 1, "it stops more than one");
}

void test_pulls() {
    // Nitro, against the same car without.
    double gained[2] = {};
    for (const int with : {0, 1}) {
        Game game(OvalTrack::county_loop(), 1);
        game.put(0, 1440.0, 0.0, 20.0);
        game.racers[0].keys.throttle = 1.0;
        if (with) {
            game.hand(0, Loot::Nitro);
            game.arcade.use(0, game.race);
        }
        game.run(2.4);
        gained[with] = game.car(0).body.linear_velocity.length() - 20.0;
    }
    std::printf("in 2.4 s from 20 m/s: %.1f m/s, with nitro %.1f\n", gained[0], gained[1]);
    check(gained[1] > gained[0] + 8.0 && gained[1] < 34.0, "nitro does nothing");
    // The hook brings one nearer and holds the other back.
    Game game(OvalTrack::county_loop(), 3);
    game.put(0, 1420.0, 0.0, 20.0);
    game.put(1, 1470.0, 3.0, 20.0);
    game.put(2, 700.0, 0.0, 0.0);
    game.racers[0].keys.throttle = game.racers[1].keys.throttle = 0.3;
    game.hand(0, Loot::Hook);
    check(game.arcade.use(0, game.race) && game.arcade.car(0).hooked == 1, "nobody on the hook");
    game.run(2.0);
    const double gap = (game.car(0).body.pose.origin - game.car(1).body.pose.origin).length();
    check(gap < 38.0 && game.car(0).body.linear_velocity.length() > game.car(1).body.linear_velocity.length() + 3.0, "the hook doesn't pull: " + std::to_string(gap));
    game.run(6.0);
    check(game.arcade.car(0).hooked == -1, "it never lets go");
    game.put(0, 1200.0, 0.0, 0.0);
    game.put(1, 100.0, 0.0, 0.0);
    game.hand(0, Loot::Hook);
    check(!game.arcade.use(0, game.race) && game.arcade.car(0).has == Loot::Hook, "hooked thin air");
    // Mud flies at those in front; from the front, at the one behind.
    game.run(0.1);
    game.hand(0, Loot::Mud);
    const int place = game.race.place(0);
    game.arcade.use(0, game.race);
    int muddy = 0;
    for (int id = 0; id < 3; ++id) {
        muddy += game.arcade.car(id).is(Effect::Muddy);
        check(id != 0 || !game.arcade.car(id).is(Effect::Muddy), "mud in its own eyes");
    }
    check(muddy == std::max(place - 1, 1), "mud missed");
}

void test_tow() {
    Game game(OvalTrack::county_loop(), 2);
    game.arcade.car(1).alive = false;
    game.run(1.0);
    check(game.orders.empty(), "towed before anybody saw it");
    game.run(0.5);
    check(game.orders.size() == 1 && game.orders[0].kind == Arcade::Order::Tow && game.orders[0].car == 1 && game.told(Note::Towed, 1) == 1, "nobody tows the wreck");
    game.arcade.car(1).alive = true;
    game.run(1.0);
    check(game.orders.size() == 1 && game.arcade.car(1).is(Effect::Safe), "towed twice, or not safe");
    game.arcade.car(0).condition = 0.3;
    game.hand(0, Loot::Repair);
    game.arcade.use(0, game.race);
    game.step();
    check(game.orders.size() == 2 && game.orders[1].kind == Arcade::Order::Mend && game.orders[1].car == 0, "duct tape mends nothing");
}

// Whatever happens at the host's happens at a guest's, and rubbish doesn't.
void test_guests() {
    Game host(OvalTrack::county_loop(), 6, 3, 21);
    for (Racer& it : host.racers) {
        it.drives = true;
    }
    Arcade guest(host.track, 6, 21);
    std::size_t bytes = 0, messages = 0;
    double worst = 0.0;
    int flying = 0;
    for (int i = 0; i < 120 * 50; ++i) {
        const std::size_t from = host.events.size();
        host.step();
        const std::vector<ArcadeEvent> news(host.events.begin() + static_cast<std::ptrdiff_t>(from), host.events.end());
        for (int id = 0; id < 6; ++id) {
            guest.car(id).pose = host.arcade.car(id).pose;
            guest.car(id).velocity = host.arcade.car(id).velocity;
        }
        guest.step(kStep, host.race, false);
        for (const Bytes& each : encode_arcade(5, news)) {
            check(each.size() <= kMessageMost && is_arcade(each), "news that doesn't fit");
            bytes += each.size();
            ++messages;
            std::vector<ArcadeEvent> heard;
            check(decode_arcade(each, 5, 6, heard), "news the guests don't understand");
            check(!decode_arcade(each, 6, 6, heard), "news of another round");
            for (const ArcadeEvent& it : heard) {
                guest.hear(it);
            }
        }
        check(guest.things().size() == host.arcade.things().size(), "other things at the guest's");
        for (const Arcade::Thing& it : host.arcade.things()) {
            for (const Arcade::Thing& there : guest.things()) {
                if (it.number == there.number) {
                    ++flying;
                    worst = std::max(worst, (it.at - there.at).length());
                }
            }
        }
        for (int id = 0; id < 6; ++id) {
            const Arcade::Car &a = host.arcade.car(id), &b = guest.car(id);
            check(a.has == b.has && a.uses == b.uses, "the guest thinks somebody has something else");
            check(a.is(Effect::Spin) == b.is(Effect::Spin) && a.hooked == b.hooked, "another effect at the guest's");
        }
    }
    std::printf("50 s of six bots: %zu messages, %zu bytes, %d looks at things, %.2f m apart at most\n", messages, bytes, flying, worst);
    check(messages > 25 && flying > 100 && worst < 1.0, "guests see it elsewhere");
    Dice dice{5};
    int taken = 0;
    for (int i = 0; i < 20000; ++i) {
        Bytes rubbish{5, 255};
        const int size = static_cast<int>(dice.roll(1.0, 40.0));
        for (int k = 0; k < size; ++k) {
            rubbish.push_back(static_cast<std::uint8_t>(dice.roll(0.0, 256.0)));
        }
        std::vector<ArcadeEvent> heard;
        if (decode_arcade(rubbish, 5, 6, heard)) {
            ++taken;
            for (const ArcadeEvent& it : heard) {
                guest.hear(it);
            }
            guest.step(kStep, host.race, false);
        }
        guest.take_events();
    }
    std::printf("%d of 20000 pieces of rubbish could have been meant, and did no harm\n", taken);
}

// Eight bots race for it: they find crates, use everything, and all come home.
void test_news() {
    const std::vector<std::string> names{"You", "Hoss", "Tex"};
    const auto told = [&](Note what, int car, int by, Loot with, int me) {
        ArcadeEvent it;
        it.kind = ArcadeEvent::Told;
        it.a = static_cast<int>(what);
        it.b = car;
        it.c = by;
        it.d = static_cast<int>(with);
        return arcade_news(it, me, names);
    };
    check(told(Note::GotHit, 0, 1, Loot::Oil, 0) == "Hoss got you with an oil slick!", "an oil slick");
    check(told(Note::GotHit, 0, 1, Loot::Toolbox, 0) == "Hoss got you with a wrench!", "a wrench");
    check(told(Note::GotHit, 2, 0, Loot::Bomb, 0) == "You got Tex!", "whom you got");
    check(told(Note::GotHit, 0, 0, Loot::Oil, 0) == "Your own oil slick!", "your own");
    check(told(Note::GotHit, 0, 2, Loot::Hook, 0) == "Tex hooked you!" && told(Note::GotHit, 2, 0, Loot::Hook, 0) == "You hooked Tex!", "a hook");
    check(told(Note::GotHit, 0, 2, Loot::Mud, 0) == "Tex threw mud at you!" && told(Note::GotHit, 1, 0, Loot::Mud, 0) == "Mud in their eyes!", "mud");
    check(told(Note::Blocked, 0, 1, Loot::Bomb, 0) == "Your armor stopped it!" && told(Note::Blocked, 1, 0, Loot::Bomb, 0) == "Hoss was armored", "armor");
    check(told(Note::GotHit, 1, 2, Loot::Bomb, 0).empty(), "none of your business");
}

// Another race: nothing of the last one is left, and the guests know.
void test_restart() {
    Game game(OvalTrack::county_loop(), 4, 3, 8);
    for (Racer& it : game.racers) {
        it.drives = true;
    }
    for (int i = 0; i < 120 * 25; ++i) {
        game.step();
    }
    Arcade guest(game.track, 4, 8);
    for (const Bytes& each : encode_arcade(1, game.events)) {
        std::vector<ArcadeEvent> heard;
        check(decode_arcade(each, 1, 4, heard), "news of the first race");
        for (const ArcadeEvent& it : heard) {
            guest.hear(it);
        }
    }
    game.arcade.take_events();
    game.arcade.restart();
    std::vector<ArcadeEvent> heard;
    const std::vector<Bytes> sent = encode_arcade(1, game.arcade.take_events());
    check(sent.size() == 1 && decode_arcade(sent[0], 1, 4, heard) && heard.size() == 1, "the restart isn't told");
    guest.hear(heard.at(0));
    for (const Arcade* each : {&game.arcade, &guest}) {
        check(each->things().empty(), "something's left lying about");
        for (const Arcade::CrateSpot& it : each->crates()) {
            check(it.back_in == 0.0, "a crate is still gone");
        }
        for (int id = 0; id < 4; ++id) {
            check(each->car(id).has == Loot::None && !each->car(id).is(Effect::Spin) && !each->car(id).is(Effect::Armor), "somebody kept something");
            check(each->influence(id).grip < 0.81 && !each->influence(id).any(), "something still pulls at it");
        }
    }
}

// Returns how often somebody got stuck.
int test_race(const char* name, const OvalTrack& on, std::uint32_t seed, double rough, int most_stuck = 4) {
    Game game(on, 8, Arcade::laps_for(on.lap_length()), seed);
    for (std::size_t i = 0; i < game.racers.size(); ++i) {
        game.racers[i].drives = true;
        game.racers[i].driver.pace = 0.8 + 0.15 * static_cast<double>(i) / 7.0;
        game.racers[i].driver.rough = rough;
    }
    double strayed = 0.0, seconds = 0.0;
    int stuck = 0, over = 0;
    for (; seconds < 420.0 && !game.race.finished(); seconds += kStep) {
        game.step();
        for (std::size_t i = 0; i < game.racers.size(); ++i) {
            Racer& it = game.racers[i];
            const TrackCoords at = game.track.coords(it.car.body.pose.origin, it.clock.along());
            // A pile-up throws somebody right over the wall in one race out of
            // 20 or so, whatever the ground's like. They're put back.
            const bool thrown = std::abs(at.lateral) > game.track.crest() + 1.0;
            strayed = thrown ? strayed : std::max(strayed, std::abs(at.lateral));
            over += thrown ? 1 : 0;
            if (thrown || it.driver.stuck()) {
                stuck += thrown ? 0 : 1;
                game.put(static_cast<int>(i), at.along, 0.0, 0.0);
                it.driver.was_reset();
            }
        }
    }
    int crates = 0, spins = 0;
    std::map<int, int> used;
    for (const ArcadeEvent& it : game.events) {
        crates += it.kind == ArcadeEvent::Carry && it.wait > 0.0;
        spins += it.kind == ArcadeEvent::Start && it.b == static_cast<int>(Effect::Spin);
        if (it.kind == ArcadeEvent::Carry && it.wait > 0.0) {
            ++used[it.b];
        }
    }
    const std::vector<Standing> end = game.race.standings();
    std::printf("%-8s: won in %.0f s from place %d, the last %.0f s behind; %d things found of %zu kinds, %d spins, %.1f m off the centreline, stuck %d times, %d over the wall\n", name,
                end.front().time, end.front().car + 1, end.back().time - end.front().time, crates, used.size(), spins, strayed, stuck, over);
    check(game.race.finished() && std::all_of(end.begin(), end.end(), [](const Standing& it) { return it.home; }), std::string(name) + ": not everybody comes home");
    check(crates > 30 && used.size() >= 7 && spins > 8, std::string(name) + ": the bots don't play");
    check(strayed < game.track.track_width * 0.5 + (on.eight ? 1.5 : 0.5) && stuck <= most_stuck && over <= 1, std::string(name) + ": off the track");
    return stuck;
}

// In the mud one race says little: about one in 20 has five or six cars stuck,
// and which one it is changes with the compiler. So it goes by several.
void test_races_in_mud() {
    constexpr int kRaces = 5;
    OvalTrack track = OvalTrack::county_loop(vehicle::Paving::Clay);
    track.raining = true;
    std::vector<std::future<int>> races;
    for (int i = 0; i < kRaces; ++i) {
        races.push_back(std::async(std::launch::async, [&track, i] { return test_race("wet clay", track, 4u + static_cast<std::uint32_t>(i) * 10u, 1.0, 8); }));
    }
    int stuck = 0;
    for (std::future<int>& each : races) {
        stuck += each.get();
    }
    std::printf("wet clay: stuck %.1f times a race\n", static_cast<double>(stuck) / kRaces);
    check(stuck <= 3 * kRaces, "wet clay: cars keep getting stuck");
}

}  // namespace

int main() {
    test_odds();
    test_crates();
    test_opening();
    test_wrench();
    test_oil_and_bombs();
    test_armor();
    test_pulls();
    test_tow();
    test_guests();
    test_news();
    test_restart();
    const auto county = [](vehicle::Paving paving, bool raining) {
        OvalTrack track = OvalTrack::county_loop(paving);
        track.raining = raining;
        return track;
    };
    test_race("clay", county(vehicle::Paving::Clay, false), 1, 0.35);
    test_race("asphalt", county(vehicle::Paving::Asphalt, false), 2, 0.7);
    test_race("snow", county(vehicle::Paving::Snow, false), 3, 0.35);
    test_races_in_mud();
    test_race("oval", OvalTrack(), 5, 0.35);
    test_race("eight", OvalTrack::figure_eight(), 6, 0.35);
    test_race("road", OvalTrack::road_course(), 7, 0.35);
    test_race("own one", OvalTrack::own(OwnTrack::examples()[0]), 8, 0.35);
    test_race("own two", OvalTrack::own(OwnTrack::examples()[1]), 9, 0.35);
    std::printf(failures ? "%d checks failed\n" : "passed\n", failures.load());
    return failures ? 1 : 0;
}
