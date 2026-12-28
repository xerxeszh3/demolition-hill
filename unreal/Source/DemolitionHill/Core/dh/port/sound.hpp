// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "dh/port/mixer.hpp"
#include "dh/port/oval_track.hpp"
#include "dh/port/rig.hpp"
#include "dh/port/spray.hpp"
#include "dh/port/wreck.hpp"

namespace dh::port {

// What everything sounds like and when: game/scripts/audio/. Decides what
// should be heard; the Mixer makes it heard.

// The recordings (credited in ASSETS.md), by file name without its ending.
class SoundBank {
public:
    static const std::vector<std::string>& names();
    void add(const std::string& name, Clip clip);
    std::shared_ptr<const Clip> find(const std::string& name) const;  // null if it isn't there
    // One of several takes of the same thing, counted from 0, round and round.
    std::shared_ptr<const Clip> take(const std::string& kind, int index) const;
    static int takes(const std::string& kind);

private:
    std::map<std::string, std::shared_ptr<const Clip>> clips_;
};

// Rain on the ground all round, and on a car's roof: a few seconds that go on
// for ever. There's no recording of it, so add it to the bank as kRain.
constexpr const char* kRain = "rain";
Clip rain_noise();

// Car horns, likewise: a second each of what goes on for as long as it's pressed.
// There's no recording of these either; add them all to the bank.
enum class Horn : int { None, Meep, Pair, Deep, Truck, Count };
Horn horn_of(BodyStyle style);
std::string horn_name(Horn which);
Clip horn_noise(Horn which);

// And what an arcade race's items sound like.
const std::vector<std::string>& item_noises();
Clip item_noise(const std::string& name);

// The same seed always gives the same engine. It idles and revs out where the
// car's own does.
EngineMake engine_for(BodyStyle style, std::uint32_t seed);
EngineMake truck_engine(std::uint32_t seed);

// How hard the engine is working, 0..1, whoever does the shifting: the pedal
// that drives (backwards, an automatic's brake), less while it shifts and
// nothing at the rev limit.
double engine_load(const vehicle::DriverInput& pedals, const vehicle::VehicleTelemetry& now, const vehicle::EngineParams& engine);
// How rough an engine of this health runs: hardly at first, badly from half dead.
double engine_roughness(double health);

// Which recordings a hit calls for, null when it's too soft for any, how loud
// (dB) and how deep it sounds.
const char* impact_kind(double impulse);
double impact_db(double impulse);
double impact_pitch(double impulse);

// One car, this frame.
struct CarNoise {
    Pose pose;
    Vec3 velocity;
    double rpm = 0.0;
    double throttle = 0.0;  // engine_load
    double engine = 1.0;    // health
    bool alive = true;
    bool yours = false;  // the camera follows it
    std::array<WheelTrace, vehicle::kWheelCount> wheels;
    std::vector<Impact> knocks;  // since the last frame
    int pieces_off = 0;          // since the last frame
    std::vector<Vec3> glass;     // where a window cracked or broke since then, car space
    bool dragging = false;       // something hangs down to the ground
    Horn horn = Horn::None;      // while somebody leans on it
};

// Something of an arcade race's items goes off, once.
struct ItemNoise {
    std::string kind;
    Vec3 at;
    double db = 0.0;
    int car = -1;        // goes along with this one
    bool plain = false;  // only in your own ears, wherever you are
};

struct RoundNoise {
    bool racing = false;
    bool finished = false;
    std::vector<double> holds;  // 0..1 per car; not on the trailer = below 0
    double last_lap = 0.0;      // 0..1 of a race's
    double rain = 0.0;          // 0..1
    std::vector<ItemNoise> items;  // since the last frame
};

// 0..1, as the sliders have it.
struct Volumes {
    double master = 0.8;
    double own = 1.0;
    double pack = 1.0;
    double effects = 1.0;
    double crowd = 1.0;
};

std::vector<Vec3> grandstand_seats(const OvalTrack& track);

class SoundScene {
public:
    SoundScene(std::shared_ptr<const SoundBank> bank, std::vector<double> gearings, std::vector<Vec3> seats, std::uint32_t seed);

    MixCue update(double dt, const Ear& ear, const std::vector<CarNoise>& cars, const RoundNoise& round, const Volumes& volumes);
    // 0..1, how worked up the crowd is.
    double excitement() const { return excitement_; }

private:
    struct Loop {
        double db = -60.0;
        double pitch = 1.0;
        double start = 0.0;
    };
    struct Car {
        enum { Roll, Slide, Gravel, Squeal, Deck, Scrape, Hiss, Loops };
        std::array<Loop, Loops> loops;
        double engine_db = -40.0;
        double pack_db = 0.0;
        bool close = false;
        double scraping = 0.0;
        double since_hit = 1e9;
        double last_hit = 0.0;
        Horn horn = Horn::None;  // the last one that was heard
        double horn_db = -80.0;
        double load_db = 0.0;
        double stumbles_in = 1.0;  // s of pulling
        double stumbles_for = 0.0;
    };
    struct Shot {
        std::uint32_t id = 0;
        std::shared_ptr<const Clip> clip;
        int car = -1;  // it goes along with, or none
        Vec3 at;       // in the car's space or the world's
        double db = 0.0;
        double pitch = 1.0;
        double left = 0.0;  // s
    };

    void rank(const Ear& ear, const std::vector<CarNoise>& cars);
    void tyres(Car& car, const CarNoise& now, double dt);
    void drive(Loop& loop, double level, double trim, double dt);
    void stumble(Car& car, const CarNoise& now, double dt);
    void hit(int index, Car& car, const CarNoise& now, const Impact& impact);
    void shoot(const std::string& kind, int car, const Vec3& at, double db, double pitch);
    void watch(double dt, const std::vector<CarNoise>& cars, const RoundNoise& round);
    void react(const std::string& kind, double strength, bool force = false);
    std::shared_ptr<const Clip> any(const std::string& kind);

    std::shared_ptr<const SoundBank> bank_;
    std::vector<double> gearings_;
    std::vector<Vec3> seats_;
    Dice dice_;
    std::vector<Car> cars_;
    std::vector<Shot> shots_;
    std::uint32_t next_shot_ = 0;
    std::map<std::string, int> last_take_;
    double since_rank_ = 1e9;

    double excitement_ = 0.0;
    double since_reaction_ = 1e9;
    std::size_t next_seat_ = 0;
    std::vector<double> held_;
    bool raced_ = false;
    bool over_ = false;
};

}  // namespace dh::port
