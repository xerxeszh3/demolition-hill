// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "dh/port/oval_track.hpp"
#include "dh/vehicle/vehicle_sim.hpp"

namespace dh::port {

// What one tyre throws up, each 0..1. The same rules and numbers as
// thrown_up in game/scripts/vehicle/car_effects.gd.
struct Thrown {
    double mud = 0.0;
    double dust = 0.0;
    double smoke = 0.0;
    double water = 0.0;
};
// `water` as in TrackGround::water.
Thrown thrown_up(int surface, double speed, double slip_ratio, double slip_angle, double water = 0.0);

// One wheel on the ground, for everything it leaves behind.
struct WheelTrace {
    bool down = false;
    Vec3 at;  // where the tyre meets the ground
    int surface = 0;
    double slip_ratio = 0.0;
    double slip_angle = 0.0;  // rad
    double water = 0.0;       // 0..1 of rain on the ground
};

struct SprayCar {
    Pose pose;
    Vec3 velocity;       // m/s
    double speed = 0.0;  // m/s over the ground, + ahead
    double burning = 0.0;  // 0..1, black smoke from a hurt engine
    bool boiling = false;  // steam from a broken radiator
    std::array<WheelTrace, vehicle::kWheelCount> wheels;
};

// How a tyre marks the ground it just rolled or slid over.
struct TyreMark {
    double depth = 0.0;    // 0 = leaves the ground as it is, 1 = as deep as it gets
    double slide = 0.0;    // 0 rolling .. 1 sliding
    double cover = 0.0;    // share of whatever was there before that it wipes out
    double half_width = 0.11;  // m; a tyre going sideways scrubs a wider line
};
TyreMark mark_left(const WheelTrace& wheel);

enum class Muck : std::uint8_t { Mud, Dirt, Snow, Smoke, Steam, Soot, Spark, Splinter, Glass, Water, Wood };

// A lump of mud, a stone or a bit of snow in the air, or lying where it fell.
struct Clod {
    Vec3 at;
    Vec3 before;  // a step ago
    Vec3 velocity;
    double size = 0.01;  // m, radius
    double age = 0.0;
    double life = 1.0;  // s
    float shade = 0.5f;  // 0..1, which of its colours
    std::uint8_t owner = 0;
    Muck muck = Muck::Mud;
    bool lying = false;
};

// Dust, powder snow, mist off wet clay, or tyre smoke.
struct Puff {
    Vec3 at;
    Vec3 velocity;
    double size = 0.3;    // m, radius
    double growth = 1.0;  // m/s
    double lift = 0.0;    // m/s it keeps rising at
    double age = 0.0;
    double life = 1.0;
    float strength = 0.5f;
    float seed = 0.0f;
    Muck muck = Muck::Dirt;
};

// What a car picked up since last asked, 0..1 being as filthy as it gets.
struct Grime {
    double low = 0.0;    // off its own wheels, along the sills
    double front = 0.0;  // thrown at it by the cars ahead
};

// Everything the wheels of all cars throw up. Looks only: nothing here pushes
// on a car.
class Spray {
public:
    static constexpr std::size_t kMostClods = 9000;
    static constexpr std::size_t kMostPuffs = 1400;

    void step(const OvalTrack& track, const std::vector<SprayCar>& cars, double dt);

    // Metal on metal: sparks away from the car, and splinters if it did damage.
    // `carry` is how fast the car is going.
    void crash(const Vec3& at, const Vec3& away, const Vec3& carry, double impulse, double damage);
    // A window that had its corners here is crumbs now.
    void shatter(const std::vector<Vec3>& corners, const Vec3& carry);
    // Bits of something fly apart: sparks, splinters, wood or mud, of up to `size` (m).
    void burst(Muck of, const Vec3& at, const Vec3& carry, double speed, double size, int count);
    // And what's left hanging in the air.
    void cloud(Muck of, const Vec3& at, double speed, double size, double life, double strength, int count);
    // Something hanging off a car scrapes along.
    void drag(const Vec3& at, const Vec3& carry);

    const std::vector<Clod>& clods() const { return clods_; }
    const std::vector<Puff>& puffs() const { return puffs_; }
    Grime take_grime(std::size_t car);

private:
    double roll(double from = 0.0, double to = 1.0);
    bool chance(double expected, int& count);
    void sparks(const Vec3& at, const Vec3& away, const Vec3& carry, int count);
    void burn(const SprayCar& car, double dt);
    void throw_up(const SprayCar& car, std::uint8_t index, double dt);
    void fly(const OvalTrack& track, const std::vector<SprayCar>& cars, double dt);

    std::vector<Clod> clods_;
    std::vector<Puff> puffs_;
    std::vector<Grime> grime_;
    std::uint32_t dice_ = 2463534242u;
};

}  // namespace dh::port
