// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "dh/damage/damage_model.hpp"
#include "dh/net/snapshot_codec.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/derby.hpp"
#include "dh/port/driving_aids.hpp"
#include "dh/port/hill.hpp"
#include "dh/port/link.hpp"
#include "dh/port/race.hpp"
#include "dh/port/wreck.hpp"

// What the host tells the others about a round, 30 times a second, and what
// they tell it, 60 times a second.
namespace dh::port {

constexpr double kTicksPerSecond = 120.0;
constexpr int kTicksPerSnapshot = 4;
constexpr int kWearEvery = 10;  // snapshots; the health of the cars, and halfway between how the race stands
constexpr double kInputEvery = 1.0 / 60.0;  // s
constexpr double kInputStale = 0.5;         // s without any before a car lets go of its controls

// A turn as a unit quaternion.
struct Quat {
    double x = 0.0, y = 0.0, z = 0.0, w = 1.0;

    Quat operator*(const Quat& o) const;
    Quat inverse() const { return {-x, -y, -z, w}; }
    Quat normalized() const;
    double angle() const;  // rad, 0..pi
    // `share` of the way from no turn at all to this one.
    Quat part(double share) const;
    static Quat about(const Vec3& turn);  // axis times angle
};
Quat turn_of(const Pose& pose);
Pose pose_from(const Vec3& origin, const Quat& turn);

// A car, the truck or the trailer at one moment, with its pedals.
struct BodyNow {
    BodyState state;
    vehicle::DriverInput input;
    bool horn = false;
};

struct CarNews {
    double hold = 0.0;  // 0..1
    bool holding = false;
    bool lapped = false;
    bool alive = true;
    bool aboard = false;
    std::uint8_t resets = 0;   // counts up whenever it's put somewhere else...
    std::uint8_t repairs = 0;  // ... or made whole again
};
using Health = std::array<std::uint8_t, damage::kZoneCount>;

constexpr std::uint32_t kNotYet = 0xffffffffu;

struct Snapshot {
    std::uint8_t round = 0;
    std::uint32_t tick = 0;       // of the host's physics
    std::uint32_t go = kNotYet;   // the tick the cars are let go at; not known while somebody's still loading
    std::uint16_t heard = 0;      // the last input that came from whoever this is for...
    double heard_ago = 0.0;       // s, ... and how long before this was sent
    HillNews hill;                // with a trailer; the cars' share of it is in `cars`
    bool flagged = false;         // without
    bool finished = false;
    std::vector<CarNews> cars;
    std::vector<BodyNow> bodies;  // the cars, then the truck and the trailer if there are any
    std::vector<Health> health;             // now and then
    std::vector<RaceRound::Progress> race;  // likewise
    std::vector<DerbyRound::Car> derby;     // or this
    double derby_time = 0.0;                // s, with it
};
Bytes encode_snapshot(const Snapshot& shot);
// `centers`: where every body has its centre of mass, in its own space. False
// for anything that doesn't fit the round.
bool decode_snapshot(const Bytes& data, const std::vector<Vec3>& centers, int cars, Snapshot& shot);

struct InputNews {
    std::uint8_t round = 0;
    std::uint16_t number = 0;
    vehicle::DriverInput input;
    bool horn = false;
    std::uint8_t resets = 0;  // counts up when the player wants to be put back on the track
    std::uint8_t uses = 0;    // and when what's in the box is used, in an arcade race...
    bool back = false;        // ... over the shoulder
    Help help = Help::Pedals;  // the host drives the car as well, and has to do it alike
};
Bytes encode_input(const InputNews& news);
bool decode_input(const Bytes& data, InputNews& news);

// One knock on one car, the truck being one past the last of them.
struct KnockNews {
    int car = 0;
    Impact impact;
    std::uint8_t repairs = 0;
    Health health{};  // after it
};
std::vector<Bytes> encode_knocks(std::uint8_t round, const std::vector<KnockNews>& knocks);
bool decode_knocks(const Bytes& data, std::uint8_t round, int cars, std::vector<KnockNews>& knocks);

// The game thread's half of the clock: how long it takes there and back.
class RoundTrip {
public:
    void sent(std::uint16_t number, double now);
    void heard(std::uint16_t number, double held, double now);
    double seconds() const { return seconds_; }

private:
    std::array<double, 256> at_{};
    std::array<std::uint16_t, 256> number_{};
    int samples_ = 0;
    std::uint16_t last_ = 0;
    double seconds_ = 0.06;
};

// A guest's idea of the host's tick, from when its snapshots arrive. The
// quickest of the last few seconds count; older ones don't, because a host
// that stutters falls behind for good. game/scripts/net/snapshot_clock.gd.
class SnapshotClock {
public:
    bool ready() const { return !samples_.empty(); }
    void add(std::uint32_t tick, double now);
    // One physics step on. Evenly, and only nudged toward the estimate.
    double advance(double now);

private:
    double estimate(double now) const { return (now - offset_) * kTicksPerSecond; }
    std::vector<double> samples_;
    double offset_ = 0.0;
    int late_ = 0;
    double tick_ = 0.0;
};

// Where a guest has everybody: at the moment the host will be at when what the
// guest does now gets there. Its own car runs on its own physics and is only
// corrected; all others are carried on from where the host last had them.
class GuestView {
public:
    GuestView() = default;
    GuestView(int me, int cars, std::vector<Vec3> centers);

    // `round_trip` in seconds.
    void heard(Snapshot shot, double now, double round_trip);

    // Once per physics step, before anything moves. `mine` is our own car as
    // our physics has it.
    void step(const BodyState& mine, double now);

    bool ready() const { return !newest_.bodies.empty(); }
    double present() const { return present_; }  // the host's tick
    // Our own car is the host's to move: on the trailer, or wrecked.
    bool riding() const { return riding_; }
    // Any body but our own, unless riding.
    BodyNow shown(int body) const;

    // What to do to our own car this step.
    struct Fix {
        bool any = false;
        bool jump = false;  // it was moved, not driven
        BodyState to;
    };
    const Fix& fix() const { return fix_; }
    const Snapshot& newest() const { return newest_; }

    // How far off it all is, m.
    struct Errors {
        double sum = 0.0;
        double worst = 0.0;
        double worst_at = 0.0;  // tick
        int worst_who = -1;     // body
        int count = 0;
        void add(double error, double at, int who);
        double mean() const { return count > 0 ? sum / count : 0.0; }
    };
    Errors own, others;
    Vec3 strayed;  // m, all of our own car's errors: to the right, up and behind, as it stands
    int jumps = 0;
    double lifted = 0.0;  // m, the most our own car was above where the host had it

private:
    struct Moment {
        double at = 0.0;
        Vec3 center;
        Quat turn;
        Vec3 velocity;
        Vec3 spin;
    };
    struct Ease {
        Vec3 off;
        Quat turn;
    };
    double lead(const Snapshot& shot, int body) const;  // s
    Moment carried(const Snapshot& shot, int body) const;
    BodyState state(int body, const Moment& at) const;
    void take(Snapshot shot, const BodyState& mine);
    void correct(const BodyState& mine);

    int me_ = 0;
    int cars_ = 0;
    std::vector<Vec3> centers_;
    SnapshotClock clock_;
    double round_trip_ = 0.06;
    double present_ = 0.0;
    std::vector<Snapshot> waiting_;
    Snapshot newest_;
    std::vector<Ease> eases_;
    std::vector<Moment> history_;  // of our own car
    std::vector<std::vector<Vec3>> shown_;  // the others lately, to see how far off they were
    std::vector<double> shown_at_;
    std::vector<double> placed_at_;  // when we heard that somebody was put elsewhere
    bool riding_ = false;
    int tipped_for_ = 0;  // snapshots that had it at another height or angle
    int off_for_ = 0;
    Fix fix_;
};

}  // namespace dh::port
