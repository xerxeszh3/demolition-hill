// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/derby.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dh::port {
namespace {

constexpr double kChooseSeconds = 2.5;
constexpr double kGoodHit = 1.8;         // m/s knocked off its speed: worth backing off for another run
constexpr double kNotice = 0.1;          // s it takes to notice
constexpr double kReverseCone = 0.6;     // rad: somebody this close to straight behind gets the boot
constexpr double kReverseReach = 24.0;   // m
constexpr double kSteerGain = 2.0;
constexpr double kTailGain = 1.8;
constexpr double kWallRoom = 4.5;        // m to the wall that it stops backing away at
constexpr double kAimRoom = 2.0;         // m from the wall that it aims at most
constexpr double kBlockedSeconds = 1.4;  // s of getting nowhere while backing off before it tries the other way
constexpr double kRunUp = 13.0;          // m from its victim: far enough
constexpr double kHurry = 30.0;          // s left, when any hit will do
constexpr double kAtLeast = 3.0;         // m from where it was, or it isn't clear of anything
constexpr double kDugIn = 2.5;           // s on the same spot before it rocks itself free
constexpr double kRockSeconds = 0.7;     // s it drives one way at least
constexpr double kPushSeconds = 1.3;     // s locked together before it lets go
constexpr double kCircleSeconds = 1.0;   // s of trying to turn onto somebody too close beside
constexpr double kTightest = 6.5;        // m, about the smallest circle a car can drive
constexpr double kTopSpeed = 17.0;       // m/s, flat out
constexpr double kPlayerBonus = 7.0;     // m closer that a player looks to the meanest

constexpr double kStartLateral = 5.0;  // m off the centreline: 8 from the wall
constexpr double kStandRoom = 3.4;     // m from the wall to the middle of a car put back

constexpr double kCameraRoom = 0.8;  // m
constexpr double kCameraRise = 0.45;  // m up for each metre it can't go back

double mix(double a, double b, double t) { return a + (b - a) * t; }

// Metres it could go ahead (`way` 1) or back (-1) before the wall or somebody.
double room(const OvalTrack& arena, const BodyState& body, const std::vector<SeenCar>& others, double way) {
    double far = 3.0;
    for (; far < 16.0; far += 1.0) {
        const Vec3 at = body.pose.origin - body.pose.back * (way * far);
        if (arena.coords(at).lateral > arena.track_width * 0.5 - 1.5 ||
            std::any_of(others.begin(), others.end(), [&](const SeenCar& o) { return (o.pose.origin - at).length() < 2.3; })) {
            break;
        }
    }
    return far - 3.0;
}

}  // namespace

// --- The round ------------------------------------------------------------------

void DerbyRound::start(int cars) {
    cars_.assign(static_cast<std::size_t>(std::max(cars, 0)), {});
    time_ = 0.0;
    gone_ = 0;
    finished_ = false;
}

void DerbyRound::note_hit(int car) {
    if (car < 0 || static_cast<std::size_t>(car) >= cars_.size() || finished_ || out(car)) {
        return;
    }
    Car& me = cars_[static_cast<std::size_t>(car)];
    me.since_hit = 0.0;
    ++me.hits;
}

double DerbyRound::patience() const {
    return mix(kPatience, kLeastPatience, std::clamp((time_ - kClosing) / (kStrictest - kClosing), 0.0, 1.0));
}

double DerbyRound::left(int car) const {
    if (car < 0 || static_cast<std::size_t>(car) >= cars_.size() || cars_.size() < 2) {
        return kPatience;
    }
    return std::max(patience() - cars_[static_cast<std::size_t>(car)].since_hit, 0.0);
}

bool DerbyRound::warned(int car) const { return !finished_ && !out(car) && left(car) <= kWarning; }

bool DerbyRound::out(int car) const {
    return car >= 0 && static_cast<std::size_t>(car) < cars_.size() && cars_[static_cast<std::size_t>(car)].went > 0;
}

int DerbyRound::running() const {
    return static_cast<int>(std::count_if(cars_.begin(), cars_.end(), [](const Car& c) { return c.went == 0; }));
}

std::vector<int> DerbyRound::step(double dt, const std::vector<bool>& alive, const std::vector<double>& health) {
    std::vector<int> idle;
    if (finished_ || cars_.empty() || alive.size() != cars_.size() || health.size() != cars_.size()) {
        return idle;
    }
    time_ += dt;
    const bool alone = cars_.size() == 1;  // nobody to beat, or to hit: drives until it dies
    std::vector<int> gone;
    for (std::size_t i = 0; i < cars_.size(); ++i) {
        Car& me = cars_[i];
        if (me.went > 0) {
            continue;
        }
        me.since_hit += dt;
        me.lasted = time_;
        const bool waited = !alone && me.since_hit >= patience();
        if (alive[i] && waited) {
            me.idle = true;
            idle.push_back(static_cast<int>(i));
        }
        if (!alive[i] || waited) {
            gone.push_back(static_cast<int>(i));
        }
    }
    // Who dies in the same moment places by the shape it's in.
    const auto worse = [&health](int a, int b) { return health[static_cast<std::size_t>(a)] < health[static_cast<std::size_t>(b)]; };
    if (time_ >= kLimit && !alone) {
        for (std::size_t i = 0; i < cars_.size(); ++i) {
            if (cars_[i].went == 0 && std::find(gone.begin(), gone.end(), static_cast<int>(i)) == gone.end()) {
                gone.push_back(static_cast<int>(i));
            }
        }
        std::stable_sort(gone.begin(), gone.end(), worse);
        if (!gone.empty()) {
            gone.pop_back();
        }
    } else {
        std::stable_sort(gone.begin(), gone.end(), worse);
    }
    for (const int car : gone) {
        cars_[static_cast<std::size_t>(car)].went = ++gone_;
    }
    finished_ = running() <= (alone ? 0 : 1);
    return idle;
}

std::vector<int> DerbyRound::order() const {
    std::vector<int> all;
    for (std::size_t i = 0; i < cars_.size(); ++i) {
        all.push_back(static_cast<int>(i));
    }
    std::stable_sort(all.begin(), all.end(), [this](int a, int b) {
        const int mine = cars_[static_cast<std::size_t>(a)].went, theirs = cars_[static_cast<std::size_t>(b)].went;
        return (mine == 0) != (theirs == 0) ? mine == 0 : mine > theirs;
    });
    return all;
}

void DerbyRound::tell(double time, const std::vector<Car>& cars) {
    if (cars.size() == cars_.size()) {
        time_ = time;
        cars_ = cars;
        gone_ = static_cast<int>(cars_.size()) - running();
    }
}

// --- The bots -------------------------------------------------------------------

void DerbyDriver::was_reset() {
    choose_left_ = clear_left_ = pushing_for_ = circling_for_ = blocked_for_ = 0.0;
    back_pedal_ = pedal_ = 1.0;
    tipped_for_ = still_for_ = rock_way_ = 0.0;
    started_ = false;
}

// Somebody near, preferably side-on; never the same choice for everyone, or
// they'd all pile onto one car.
void DerbyDriver::choose(const BodyState& body, const std::vector<SeenCar>& others) {
    choose_left_ = kChooseSeconds;
    circling_for_ = 0.0;
    double best = std::numeric_limits<double>::infinity();
    const int before = victim_;
    const SeenCar* found = nullptr;
    const double mean = std::clamp((rough - 0.85) / 0.15, 0.0, 1.0);
    for (const SeenCar& other : others) {
        if (!other.alive) {
            continue;
        }
        const Vec3 to = other.pose.origin - body.pose.origin;
        const double away = to.length();
        const bool hurry = left < kHurry;
        double cost = away * (hurry ? 1.0 : dice_.roll(0.7, 1.4)) - (hurry ? 0.0 : 6.0) * std::abs(to.normalized().dot(other.pose.right));
        cost -= other.id == before ? 5.0 : 0.0;
        cost -= other.id >= 0 && other.id < humans ? kPlayerBonus * mean : 0.0;
        // Not through a wreck.
        for (const SeenCar& wreck : others) {
            const Vec3 at = wreck.pose.origin - body.pose.origin;
            const double along = at.dot(to.normalized());
            if (!wreck.alive && along > 0.0 && along < away && (at - to.normalized() * along).length() < 2.6) {
                cost += 9.0;
            }
        }
        if (cost < best) {
            best = cost;
            found = &other;
        }
    }
    victim_ = found ? found->id : -1;
    if (found) {
        const Vec3 at = body.pose.to_local(found->pose.origin);
        backwards_ = at.z > 0.0 && std::abs(std::atan2(at.x, at.z)) < kReverseCone && at.length() < kReverseReach;
    }
}

// Off to where there's room for another run-up: back the way it came if that
// will do.
void DerbyDriver::back_off(const OvalTrack& arena, const BodyState& body, const std::vector<SeenCar>& others) {
    const double back = backwards_ ? 1.0 : -1.0;
    clear_way_ = room(arena, body, others, back) + 5.0 >= room(arena, body, others, -back) ? back : -back;
    clear_drift_ = dice_.roll(-0.5, 0.5);
    clear_left_ = (dice_.roll(2.4, 4.0) - 0.6 * rough) * (left < kHurry ? 0.7 : 1.0);
    clear_from_ = body.pose.origin;
    pushing_for_ = circling_for_ = blocked_for_ = 0.0;
}

vehicle::DriverInput DerbyDriver::get_clear(const OvalTrack& arena, const BodyState& body, double speed, const std::vector<SeenCar>& others, double dt) {
    state_ = "back off";
    // On a slippery floor it takes longer to get as far.
    clear_left_ -= dt * (arena.paving == vehicle::Paving::Snow ? 0.7 : 1.0);
    Vec3 away;
    for (const SeenCar& other : others) {
        const Vec3 from = body.pose.origin - other.pose.origin;
        if (other.id == victim_ && from.length() > (left < kHurry ? 0.6 : 1.0) * (arena.paving == vehicle::Paving::Snow ? 1.3 : 1.0) * kRunUp && (body.pose.origin - clear_from_).length() > kAtLeast) {
            clear_left_ = 0.0;
        }
        away += from * ((other.id == victim_ ? 30.0 : 12.0) / std::max(from.dot(from), 4.0));
    }
    const Vec3 heading = -body.pose.back * clear_way_;
    const double soon = arena.coords(body.pose.origin + heading * 3.5).lateral;
    if (soon > arena.track_width * 0.5 - kWallRoom + 3.0 && body.linear_velocity.dot(heading) > 0.0) {
        clear_left_ = 0.0;  // no room to go on
    }
    blocked_for_ = body.linear_velocity.length() < 0.8 ? blocked_for_ + dt : 0.0;
    if (blocked_for_ > kBlockedSeconds) {
        clear_way_ = -clear_way_;  // somebody's there; the other way, then
        clear_drift_ = dice_.roll(-0.9, 0.9);
        clear_left_ = std::max(clear_left_, 1.8);
        blocked_for_ = 0.0;
    }
    // Away from them all and from the wall.
    const Vec3 middle{0.0, 0.0, std::clamp(body.pose.origin.z, -0.5 * arena.straight_length, 0.5 * arena.straight_length)};
    const Vec3 way = body.pose.to_local_direction(heading * 6.0 + away + (middle - body.pose.origin) * 0.3);
    vehicle::DriverInput out;
    if (clear_way_ < 0.0) {
        out.steer = std::clamp((std::atan2(way.x, way.z) + clear_drift_) * kTailGain, -1.0, 1.0);
        out.brake = back_pedal_;  // the brake backs up, once it has stopped
    } else {
        out.steer = std::clamp((std::atan2(way.x, -way.z) + clear_drift_) * kSteerGain, -1.0, 1.0);
        out.throttle = speed < 9.0 ? std::min(0.8, pedal_) : 0.0;
    }
    return out;
}

// Dug in: wheels straight, since turned ones plough, and to and fro, each time
// until it comes to rest, so that it swings out of its holes.
vehicle::DriverInput DerbyDriver::rock_free(const OvalTrack& arena, const BodyState& body, double dt) {
    state_ = "rock free";
    if (rock_way_ == 0.0) {
        const double nose = arena.coords(body.pose.origin - body.pose.back * 3.0).lateral, tail = arena.coords(body.pose.origin + body.pose.back * 3.0).lateral;
        rock_way_ = nose < tail ? 1.0 : -1.0;
        rocking_for_ = 0.0;
    }
    rocking_for_ += dt;
    if (rocking_for_ > kRockSeconds && -body.linear_velocity.dot(body.pose.back) * rock_way_ < 0.15) {
        rock_way_ = -rock_way_;
        rocking_for_ = 0.0;
    }
    vehicle::DriverInput out;
    (rock_way_ > 0.0 ? out.throttle : out.brake) = rock_way_ > 0.0 ? pedal_ : back_pedal_;
    return out;
}

vehicle::DriverInput DerbyDriver::attack(const OvalTrack& arena, const Chassis& car, const BodyState& body, double speed, const SeenCar& them) {
    // Where they'll be when it gets there, but not in the wall.
    const double gap = (them.pose.origin - body.pose.origin).length();
    const double arrive = std::clamp(gap / std::max(body.linear_velocity.length(), 6.0), 0.0, 1.5);
    Vec3 aim = them.pose.origin + them.velocity * arrive;
    const TrackCoords there = arena.coords(aim);
    aim = arena.point_at(there.along, std::min(there.lateral, arena.track_width * 0.5 - kAimRoom));
    const Vec3 at = body.pose.to_local(aim);
    const double pedal = mix(0.7, 1.0, rough);
    vehicle::DriverInput out;
    if (backwards_) {
        state_ = "reverse in";
        out.brake = std::min(pedal, back_pedal_);
        // Backing up, the tail goes the way the wheel is turned.
        out.steer = std::clamp(std::atan2(at.x, at.z) * kTailGain, -1.0, 1.0);
        return out;
    }
    state_ = "ram";
    const double angle = std::atan2(at.x, -at.z);
    const double distance = std::max(std::hypot(at.x, at.z), 2.0);
    // As fast as the bend that leads there allows.
    const double bend = 2.0 * std::sin(std::min(std::abs(angle), 0.5 * kPi)) / distance;
    const double grip = arena.paving == vehicle::Paving::Snow ? 4.0 : (arena.paving == vehicle::Paving::Asphalt ? 7.0 : 5.2) * arena.weather_grip();
    const double hold = grip * tyre_gain(car.tyres, arena.paving, arena.raining);
    const double desired = std::clamp(std::sqrt(hold / std::max(bend, 1e-3)), 4.0, kTopSpeed * mix(0.6, 1.0, rough));
    out.steer = std::clamp(angle * kSteerGain, -1.0, 1.0);
    out.throttle = std::clamp((desired - speed) * 0.6, 0.0, std::min(pedal, pedal_));
    out.brake = speed > 4.0 && speed > desired + 2.5 ? std::min((speed - desired) * 0.12, 0.6) : 0.0;
    return out;
}

vehicle::DriverInput DerbyDriver::update(const OvalTrack& arena, const Chassis& car, const BodyState& body,
                                         const std::vector<SeenCar>& others, double dt) {
    const double speed = car.ground_speed();
    if (!started_) {
        started_ = true;
        lately_ = body.linear_velocity;
        stood_at_ = body.pose.origin;
    }
    const double knocked = (body.linear_velocity - lately_).length();
    lately_ += (body.linear_velocity - lately_) * std::min(dt / kNotice, 1.0);
    tipped_for_ = body.pose.up.y > 0.4 ? 0.0 : tipped_for_ + dt;
    if ((body.pose.origin - stood_at_).length() > 1.5) {
        stood_at_ = body.pose.origin;
        still_for_ = 0.0;
    } else {
        still_for_ += dt;
    }

    double spin = 0.0;
    for (const int wheel : {vehicle::kRearLeft, vehicle::kRearRight}) {
        spin = std::max(spin, std::abs(car.sim().wheels()[static_cast<std::size_t>(wheel)].slip_ratio));
    }
    const bool reverse = car.sim().telemetry().gear < 0;
    back_pedal_ = std::clamp(back_pedal_ + (reverse && spin > 0.35 ? -3.0 : 1.5) * dt, 0.3, 1.0);
    pedal_ = std::clamp(pedal_ + (!reverse && spin > 0.6 ? -2.0 : 1.5) * dt, 0.35, 1.0);

    const auto find = [&] {
        const auto found = std::find_if(others.begin(), others.end(), [this](const SeenCar& o) { return o.id == victim_ && o.alive; });
        return found == others.end() ? nullptr : &*found;
    };
    if (still_for_ > kDugIn && std::any_of(others.begin(), others.end(), [](const SeenCar& o) { return o.alive; })) {
        return rock_free(arena, body, dt);
    }
    rock_way_ = 0.0;
    choose_left_ -= dt;
    if (clear_left_ > 0.0) {
        const vehicle::DriverInput out = get_clear(arena, body, speed, others, dt);
        if (clear_left_ <= 0.0) {
            choose(body, others);
        }
        return out;
    }
    const SeenCar* them = find();
    if (!them || choose_left_ <= 0.0) {
        choose(body, others);
        them = find();
    }
    if (!them) {
        state_ = "alone";
        still_for_ = 0.0;
        vehicle::DriverInput out;
        out.handbrake = true;
        return out;
    }
    if (knocked > kGoodHit) {
        back_off(arena, body, others);
        return get_clear(arena, body, speed, others, dt);
    }
    // Locked together, or against the wall: enough of that.
    pushing_for_ = body.linear_velocity.length() < 1.5 ? pushing_for_ + dt : 0.0;
    if (pushing_for_ > kPushSeconds) {
        back_off(arena, body, others);
        return get_clear(arena, body, speed, others, dt);
    }
    // Too close beside to turn onto: the nose comes round going the other way.
    const Vec3 at = body.pose.to_local(them->pose.origin);
    const bool beside = !backwards_ && std::abs(std::atan2(at.x, -at.z)) > 0.6 && std::hypot(std::abs(at.x) - kTightest, at.z) < kTightest;
    circling_for_ = beside ? circling_for_ + dt : 0.0;
    if (circling_for_ > kCircleSeconds) {
        back_off(arena, body, others);
        return get_clear(arena, body, speed, others, dt);
    }
    return attack(arena, car, body, speed, *them);
}

// --- Where things stand -----------------------------------------------------------

Pose derby_slot(const OvalTrack& arena, int slot, int count) {
    const Vec3 at = arena.point_at(arena.lap_length() * (slot + 0.25) / std::max(count, 1), kStartLateral);
    const Vec3 middle{0.0, 0.0, std::clamp(at.z, -0.25 * arena.straight_length, 0.25 * arena.straight_length)};
    Pose out;
    out.back = (at - middle).normalized();
    out.right = out.up.cross(out.back);
    out.origin = at + out.up * kRideHeight;
    return out;
}

Pose tipped_back(const OvalTrack& arena, const Pose& pose, const std::vector<SeenCar>& others) {
    Pose out;
    const Vec3 flat{pose.back.x, 0.0, pose.back.z};
    if (flat.length() > 0.1) {
        out.back = flat.normalized();
        out.right = out.up.cross(out.back);
    }
    const auto stand = [&](const Vec3& at) {
        const TrackCoords here = arena.coords(at);
        out.origin = arena.point_at(here.along, std::min(here.lateral, arena.track_width * 0.5 - kStandRoom)) + out.up * kRideHeight;
    };
    for (int ring = 0; ring <= 8; ++ring) {
        const int around = ring == 0 ? 1 : 8 + 2 * ring;
        for (int i = 0; i < around; ++i) {
            const double angle = 2.0 * kPi * i / around;
            stand(pose.origin + Vec3{std::cos(angle), 0.0, std::sin(angle)} * (1.5 * ring));
            if (std::none_of(others.begin(), others.end(), [&](const SeenCar& o) { return std::abs(o.pose.origin.y - out.origin.y) < 3.0 && touching(out, {{o.pose.origin.x, out.origin.y, o.pose.origin.z}, o.pose.right, o.pose.up, o.pose.back}); })) {
                return out;
            }
        }
    }
    stand(pose.origin);
    return out;
}

Vec3 inside_the_wall(const OvalTrack& arena, const Vec3& car, const Vec3& from) {
    const double most = arena.track_width * 0.5 - kCameraRoom;
    if (arena.coords(from).lateral <= most) {
        return from;
    }
    // The floor has no hollows, so there's one spot on the way where it's too far.
    double near = 0.0, far = 1.0;
    for (int i = 0; i < 12; ++i) {
        const double middle = 0.5 * (near + far);
        (arena.coords(car + (from - car) * middle).lateral <= most ? near : far) = middle;
    }
    const Vec3 back{from.x - car.x, 0.0, from.z - car.z};
    return {car.x + back.x * near, from.y + kCameraRise * back.length() * (1.0 - near), car.z + back.z * near};
}

}  // namespace dh::port
