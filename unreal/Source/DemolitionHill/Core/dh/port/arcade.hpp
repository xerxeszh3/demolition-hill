// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/link.hpp"
#include "dh/port/oval_track.hpp"
#include "dh/port/race.hpp"
#include "dh/port/rig.hpp"

// Arcade races: crates across the track, what comes out of them, and what that
// does to the cars. The items, the rules and their numbers are those of Jim
// Smith's Demolition Hill (game/scripts/arcade, github.com/benzmac16v/demolition-hill,
// GPL-3.0-or-later).
namespace dh::port {

enum class Loot : int { None, Nitro, Oil, Wrench, Toolbox, Bomb, Tire, Hook, Mud, Armor, Repair, Count };
struct LootInfo {
    const char* name;
    const char* about;
    int uses;
    double first, last;  // how likely in first place, and in last
};
const LootInfo& loot(Loot what);
// What somebody finds. rank: 0 leading .. 1 last, battered: 0..1, how far gone
// the car is, dice: 0..1.
Loot open_crate(double rank, double battered, double dice);

// What's thrown or spilled.
enum class Flung : int { Wrench, Tire, Bomb, Oil, Count };
// What a car can be going through.
enum class Effect : int { Spin, Nitro, Hooked, Muddy, Armor, Safe, Count };
double lasts(Effect effect);  // s
constexpr double kOilLasts = 30.0;  // s
enum class Ending : int { Gone, Hit, Bang, Count };
enum class Note : int { GotHit, Blocked, Towed, Count };

// Livelier than the real thing, and there's room for the nitro's grip on top:
// what the Arcade says of the grip goes with it.
void make_arcade(CarSetup& car);
constexpr double kArcadePower = 1.3, kArcadeGrip = 1.25, kNitroGrip = 1.25;
constexpr double kArcadeFrailty = 1.0 / 1.6;

// Everything that happens in one, in order. The host makes them up, everybody
// goes by them.
struct ArcadeEvent {
    enum Kind : std::uint8_t { Crate = 1, Carry, Appear, End, Start, Told, Fresh, Count };
    Kind kind = Crate;
    // Crate: its number. Carry: car, Loot, uses. Appear: number, Flung, owner, target or -1.
    // End: number, Ending. Start: car, Effect, who's on the hook or which way it spins.
    // Told: Note, car, by whom, with what Loot. Fresh: everything's as it was before the start.
    int a = 0, b = 0, c = 0, d = 0;
    double wait = 0.0;  // Carry: s until it's open
    Vec3 at, velocity;
    bool operator==(const ArcadeEvent&) const;
};
// What Told tells player `me`; empty if it's none of their business.
std::string arcade_news(const ArcadeEvent& told, int me, const std::vector<std::string>& names);
// Each fits a message; they start with the round and a byte no knocks have.
std::vector<Bytes> encode_arcade(std::uint8_t round, const std::vector<ArcadeEvent>& events);
bool is_arcade(const Bytes& news);
// False for anything that makes no sense in a round with so many cars.
bool decode_arcade(const Bytes& data, std::uint8_t round, int cars, std::vector<ArcadeEvent>& events);

class Arcade {
public:
    static constexpr double kDistance = 4500.0;  // m, about, whatever the lap
    static constexpr double kReachAcross = 1.9, kReachAlong = 2.6;  // m, of a crate
    static constexpr double kCrateBack = 4.0;    // s
    static constexpr double kOpening = 1.0;      // s
    static constexpr int kAcross = 5;
    static constexpr double kHookReach = 70.0;   // m
    static constexpr double kBangReach = 9.0;    // m
    static int laps_for(double lap_length);

    struct CrateSpot {
        TrackCoords on;
        Vec3 at;             // on the ground
        double back_in = 0.0;  // s, 0 while it's there
    };
    struct Thing {
        int number = 0;
        Flung what = Flung::Wrench;
        int owner = 0;
        int target = -1;
        Vec3 at, was, velocity;
        double along = 0.0;
        double age = 0.0;
        int bounces = 0;  // below 0: that was the last one
    };
    // How it is about a car. The game fills in the first half before every step.
    struct Car {
        Pose pose;
        Vec3 velocity;
        bool alive = true;
        bool bot = false;
        double condition = 1.0;   // 0..1, of the worst part it needs to go on
        double half_width = 1.0, half_length = 2.7;

        TrackCoords on;
        Loot has = Loot::None;
        int uses = 0;
        double opening = 0.0;      // s
        std::array<double, static_cast<std::size_t>(Effect::Count)> left{};  // s
        int hooked = -1;
        double spins = 1.0;        // which way
        double holding = 0.0;      // s a bot has had it
        double dead_for = 0.0;     // s
        bool is(Effect effect) const { return left[static_cast<std::size_t>(effect)] > 0.0; }
    };
    // What it does to a car this step.
    struct Influence {
        double grip = 1.0 / kNitroGrip;  // for HandlingModifiers
        bool spinning = false;
        double spin_rate = 0.0;  // rad/s about its own up
        Vec3 pull;               // m/s², with a wheel on the ground
        Vec3 kick;               // m/s, once
        // Changes the speed and the spin of a car that has a wheel on the ground or not.
        void on(BodyState& body, bool grounded, double dt) const;
        bool any() const { return spinning || pull.length() > 0.0 || kick.length() > 0.0; }
    };
    // For the game to carry out on the cars themselves.
    struct Order {
        enum Kind { Hit, Mend, Tow } kind;
        int car;
        Vec3 at;  // Hit: in the world
        double impulse = 0.0;  // N s
    };

    Arcade() = default;
    Arcade(const OvalTrack& track, int cars, std::uint32_t seed);

    bool on() const { return !cars_.empty(); }
    Car& car(int id) { return cars_[static_cast<std::size_t>(id)]; }
    const Car& car(int id) const { return cars_[static_cast<std::size_t>(id)]; }
    int count() const { return static_cast<int>(cars_.size()); }
    const std::vector<CrateSpot>& crates() const { return crates_; }
    const std::vector<Thing>& things() const { return things_; }

    // One step of everything, once the race is on. `decides`: this is the host,
    // or nobody else plays; a guest only carries on with what it was told.
    void step(double dt, const RaceRound& race, bool decides);
    // Car `id` uses what it has. `back`: over the shoulder. False if it can't.
    bool use(int id, const RaceRound& race, bool back = false);
    void give(int id, Loot what);
    // Another race.
    void restart();
    // It happens. For a guest these are the host's.
    void hear(const ArcadeEvent& event);

    Influence influence(int id) const { return influences_[static_cast<std::size_t>(id)]; }
    std::vector<ArcadeEvent> take_events();  // since the last time, for whoever shows them or tells the others
    std::vector<Order> take_orders();

    // Where a bot should be `here` on its way: at a crate or round a slick, m
    // off the centreline. nan if it's all the same.
    double bot_lane(int id) const;
    int next_ahead(int id, double reach) const { return nearest(id, reach, 1.0); }
    int next_behind(int id, double reach) const { return nearest(id, reach, -1.0); }

private:
    void place_crates();
    void carry(int id, Loot what, int uses, double wait);
    void start(int id, Effect effect, int other = 0);
    void note(Note what, int id, int by, Loot with);
    void open_crates(const RaceRound& race);
    void throw_it(int id, Flung what, bool back);
    void throw_mud(int id, const RaceRound& race);
    bool blocked(int id, int by, Loot with);
    bool spin_out(int id, int by, Loot with);
    void go_through_effects(double dt);
    void reel_in(int id, double dt);
    void stop(Car& car, Effect effect);
    void fly(Thing& it, double dt) const;
    void keep_on_track(Thing& it) const;
    int car_at(const Thing& it) const;
    void move_things(double dt, bool decides);
    void end(int number, Ending how, const Vec3& at);
    int nearest(int id, double reach, double way) const;
    int bot_uses(int id) const;  // 1 now, -1 back, 0 wait
    bool in_line(int id, int other, double way) const;

    OvalTrack track_;
    double lap_ = 1.0;
    std::vector<Car> cars_;
    std::vector<bool> done_;
    std::vector<Influence> influences_;
    std::vector<Vec3> kicks_;  // for the next step
    std::vector<CrateSpot> crates_;
    std::vector<Thing> things_;
    std::vector<ArcadeEvent> events_;
    std::vector<Order> orders_;
    Dice dice_;
    int next_ = 1;
};

}  // namespace dh::port
