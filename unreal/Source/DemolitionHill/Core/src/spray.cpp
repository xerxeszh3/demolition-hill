// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/spray.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

using vehicle::Surface;

constexpr double kFastestThrow = 17.0;  // m/s; the body stops most of what comes off faster
constexpr double kClodsPerSecond = 230.0;  // a wheel at full throw
constexpr double kPuffsPerSecond = 24.0;
constexpr double kSmokePerSecond = 40.0;
constexpr double kMistPerSecond = 9.0;
constexpr double kWaterPerSecond = 26.0;
constexpr double kDropsPerSecond = 150.0;
constexpr double kLieFor = 9.0;           // s a lump stays where it fell
constexpr double kLiesAbove = 0.018;      // m; anything smaller is gone on landing
constexpr double kOwnGrime = 1.0 / 75.0;  // per second at full throw
constexpr double kHitGrime = 1.0 / 5000.0;  // per 2 cm lump
constexpr double kSplintersLie = 25.0;    // s
constexpr double kSparksFrom = 6000.0;    // N*s
constexpr double kWallSlack = 0.05;

double smoothstep(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

Muck muck_of(Surface surface) {
    switch (surface) {
        case Surface::Snow:
        case Surface::DeepSnow:
        case Surface::Ice:
            return Muck::Snow;
        case Surface::LooseDirt:
            return Muck::Dirt;
        default:
            return Muck::Mud;
    }
}

double sliding(const WheelTrace& wheel, double spin, double skid) {
    return std::clamp(std::abs(wheel.slip_ratio) * spin + std::abs(wheel.slip_angle) * skid, 0.0, 1.0);
}

}  // namespace

Thrown thrown_up(int surface, double speed, double slip_ratio, double slip_angle, double water) {
    const double slide = std::abs(slip_ratio) * 0.8 + std::abs(slip_angle) * 1.8;
    if (water > 0.0) {
        // Rain lays the dust, and keeps the rubber cool.
        Thrown wet = thrown_up(surface, speed, slip_ratio, slip_angle);
        wet.dust = 0.0;
        wet.smoke *= 1.0 - 0.8 * std::min(water * 1.5, 1.0);
        const bool hard = static_cast<Surface>(surface) == Surface::Asphalt;
        wet.water = std::clamp((speed - 3.0) / 17.0 + slide * 0.25 * std::min(speed / 8.0, 1.0), 0.0, 1.0) * water * (hard ? 1.0 : 0.45);
        return wet;
    }
    double muddy = 0.0, dusty = 0.0;
    switch (static_cast<Surface>(surface)) {
        case Surface::Asphalt:
            // Rubber only smokes when it's really sliding.
            return {0.0, 0.0, speed > 1.0 ? std::clamp((slide - 0.35) * 1.4, 0.0, 1.0) : 0.0};
        case Surface::LooseDirt: muddy = 0.4; dusty = 1.0; break;
        case Surface::PackedDirt: muddy = 0.85; break;
        case Surface::Mud: muddy = 1.0; break;
        case Surface::Snow: muddy = 0.7; dusty = 0.5; break;
        case Surface::DeepSnow: muddy = 1.0; dusty = 1.0; break;
        case Surface::Ice: muddy = 0.15; break;
        default: return {};
    }
    const double work = std::clamp(speed / 22.0, 0.0, 0.7) + std::clamp(slide, 0.0, 1.0) * 0.7;
    return {std::min(work * muddy, 1.0), std::min(work * dusty, 1.0) * 0.6, 0.0};
}

TyreMark mark_left(const WheelTrace& wheel) {
    TyreMark mark;
    if (!wheel.down) {
        return mark;
    }
    const double skid = std::min(std::abs(wheel.slip_angle), kPi * 0.5);
    mark.half_width = 0.11 * std::cos(skid) + 0.13 * std::sin(skid);
    mark.slide = sliding(wheel, 0.6, 1.5);
    switch (static_cast<Surface>(wheel.surface)) {
        case Surface::Asphalt:
            // Rolling tyres leave next to nothing on tarmac; sliding ones, black lines.
            mark.slide = smoothstep(0.22, 0.8, mark.slide);
            mark.slide *= 1.0 - 0.7 * std::min(wheel.water * 1.5, 1.0);  // and hardly any in the wet
            mark.cover = mark.slide * 0.45;
            return mark;
        case Surface::PackedDirt: mark.depth = 0.35; mark.cover = 0.45; break;
        case Surface::LooseDirt: mark.depth = 0.75; mark.cover = 0.75; break;
        case Surface::Mud: mark.depth = 0.9; mark.cover = 0.7; break;
        case Surface::Snow: mark.depth = 0.6; mark.cover = 0.6; break;
        case Surface::DeepSnow: mark.depth = 1.0; mark.cover = 0.85; break;
        case Surface::Ice: mark.depth = 0.08; mark.cover = 0.3; break;
        default: return mark;
    }
    // A sliding tyre digs.
    mark.depth = std::min(mark.depth * (1.0 + 0.5 * mark.slide), 1.0);
    return mark;
}

double Spray::roll(double from, double to) {
    dice_ ^= dice_ << 13;
    dice_ ^= dice_ >> 17;
    dice_ ^= dice_ << 5;
    return from + (to - from) * (dice_ / 4294967296.0);
}

// How many of something that happens `expected` times on average.
bool Spray::chance(double expected, int& count) {
    count = static_cast<int>(expected + roll());
    return count > 0;
}

void Spray::throw_up(const SprayCar& car, std::uint8_t index, double dt) {
    const double speed = car.velocity.length();
    const double way = car.speed < -0.5 ? -1.0 : 1.0;
    for (int w = 0; w < vehicle::kWheelCount; ++w) {
        const WheelTrace& wheel = car.wheels[static_cast<std::size_t>(w)];
        if (!wheel.down) {
            continue;
        }
        const Thrown thrown = thrown_up(wheel.surface, speed, wheel.slip_ratio, wheel.slip_angle, wheel.water);
        const Muck muck = muck_of(static_cast<Surface>(wheel.surface));
        const bool front = w < 2;
        grime_[index].low += thrown.mud * kOwnGrime * dt * 0.25;
        // Mud leaves the tread at the speed the tread is turning.
        const double spin = std::abs(wheel.slip_ratio);
        const double tread = std::clamp(std::max(speed * (1.0 + std::min(spin, 1.0)), std::min(spin, 1.5) * 6.0), 1.5, kFastestThrow);
        const auto fling = [&](double rate, Muck of) {
            int count = 0;
            for (chance(rate * (front ? 0.6 : 1.2) * dt, count); count > 0 && clods_.size() < kMostClods; --count) {
                Clod c;
                const double turn = roll(0.4, 1.4);  // round the back of the tyre from the ground up
                c.at = wheel.at + car.pose.right * roll(-0.11, 0.11) + car.pose.back * (way * std::sin(turn) * 0.34) +
                       car.pose.up * (0.05 + (1.0 - std::cos(turn)) * 0.34);
                const Vec3 out = (car.pose.back * way + car.pose.up * roll(0.05, 0.62) + car.pose.right * (roll(-0.24, 0.24) + roll(-0.1, 0.1))).normalized();
                c.velocity = car.velocity + out * (tread * roll(0.15, 0.75));
                c.size = of == Muck::Water ? roll(0.003, 0.008) : 0.006 + (of == Muck::Dirt ? 0.02 : 0.034) * std::pow(roll(), 3.5);
                c.life = 3.0;
                c.shade = static_cast<float>(roll());
                c.owner = index;
                c.muck = of;
                // Spread over the step, or they'd fly in clumps.
                const double since = roll() * dt;
                c.at += (c.velocity - car.velocity) * since;
                c.before = c.at;
                clods_.push_back(c);
            }
        };
        if (thrown.mud > 0.05) {
            fling(thrown.mud * kClodsPerSecond, muck);
        }
        if (thrown.water > 0.05) {
            fling(thrown.water * kDropsPerSecond, Muck::Water);
        }
        const auto cloud = [&](double rate, Muck of, double strength, double size, double growth, double life) {
            int puffs = 0;
            chance(rate * dt, puffs);
            for (; puffs > 0 && puffs_.size() < kMostPuffs; --puffs) {
                Puff p;
                p.at = wheel.at + car.pose.back * (way * roll(0.1, 0.6)) + car.pose.right * roll(-0.15, 0.15) + car.pose.up * roll(0.05, 0.3);
                p.velocity = car.velocity * roll(0.15, 0.45) + car.pose.up * roll(0.3, 1.2) + car.pose.right * roll(-0.6, 0.6);
                p.size = size * roll(0.7, 1.3);
                p.growth = growth * roll(0.7, 1.3);
                p.life = life * roll(0.7, 1.3);
                p.strength = static_cast<float>(strength * roll(0.6, 1.0));
                p.seed = static_cast<float>(roll());
                p.muck = of;
                puffs_.push_back(p);
            }
        };
        if (thrown.smoke > 0.05) {
            cloud(kSmokePerSecond * thrown.smoke, Muck::Smoke, 0.3 * thrown.smoke, 0.3, 1.5, 2.2);
        }
        if (thrown.water > 0.05) {
            cloud(kWaterPerSecond * (0.4 + 0.6 * thrown.water), Muck::Water, 0.05 + 0.3 * thrown.water, 0.26, 1.7, 0.9);
        }
        if (thrown.dust > 0.05) {
            cloud(kPuffsPerSecond * thrown.dust, muck, 0.34 * thrown.dust + 0.05, 0.3, 1.4, 1.5);
        }
        if (thrown.mud > 0.2) {
            cloud(kMistPerSecond * thrown.mud, muck, 0.16 * thrown.mud, 0.22, 0.9, 0.7);
        }
    }
}

void Spray::sparks(const Vec3& at, const Vec3& away, const Vec3& carry, int count) {
    for (; count > 0 && clods_.size() < kMostClods; --count) {
        Clod c;
        c.at = c.before = at + Vec3{roll(-0.2, 0.2), roll(-0.1, 0.1), roll(-0.2, 0.2)};
        const Vec3 out = (away + Vec3{0.0, 0.8, 0.0} + Vec3{roll(-1, 1), roll(-0.6, 1), roll(-1, 1)} * 0.9).normalized();
        c.velocity = carry * 0.5 + out * roll(3.0, 11.0);
        c.size = roll(0.002, 0.004);
        c.life = roll(0.25, 0.8);
        c.shade = static_cast<float>(roll());
        c.muck = Muck::Spark;
        clods_.push_back(c);
    }
}

void Spray::crash(const Vec3& at, const Vec3& away, const Vec3& carry, double impulse, double damage) {
    if (impulse >= kSparksFrom) {
        sparks(at, away, carry, static_cast<int>(50.0 * std::clamp(impulse / 30000.0, 0.3, 1.0)));
    }
    for (int left = static_cast<int>(std::min(damage, 60.0) * 1.2); left > 0 && clods_.size() < kMostClods; --left) {
        Clod c;
        c.at = c.before = at + Vec3{roll(-0.4, 0.4), roll(-0.2, 0.3), roll(-0.4, 0.4)};
        c.velocity = carry * roll(0.3, 0.9) + away * roll(0.5, 4.0) + Vec3{roll(-2.5, 2.5), roll(0.5, 4.5), roll(-2.5, 2.5)};
        c.size = 0.005 + 0.022 * std::pow(roll(), 3.0);
        c.life = 4.0;
        c.shade = static_cast<float>(roll());
        c.muck = Muck::Splinter;
        clods_.push_back(c);
    }
}

void Spray::shatter(const std::vector<Vec3>& corners, const Vec3& carry) {
    if (corners.empty()) {
        return;
    }
    Vec3 low = corners[0], high = corners[0];
    for (const Vec3& at : corners) {
        low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
        high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
    }
    const auto any = [&] { return corners[std::min(static_cast<std::size_t>(roll() * static_cast<double>(corners.size())), corners.size() - 1)]; };
    for (int left = static_cast<int>(std::clamp((high - low).length() * 80.0, 20.0, 140.0)); left > 0 && clods_.size() < kMostClods; --left) {
        Clod c;
        const Vec3 one = any();
        c.at = c.before = one + (any() - one) * roll();
        c.velocity = carry * roll(0.6, 1.0) + Vec3{roll(-1.8, 1.8), roll(-0.5, 2.2), roll(-1.8, 1.8)};
        c.size = roll(0.004, 0.009);
        c.life = 5.0;
        c.shade = static_cast<float>(roll());
        c.muck = Muck::Glass;
        clods_.push_back(c);
    }
}

void Spray::burst(Muck of, const Vec3& at, const Vec3& carry, double speed, double size, int count) {
    for (; count > 0 && clods_.size() < kMostClods; --count) {
        Clod c;
        const Vec3 out = Vec3{roll(-1, 1), roll(-0.25, 1), roll(-1, 1)}.normalized();
        c.at = c.before = at + out * roll(0.05, 0.4);
        c.velocity = carry + out * speed * roll(0.3, 1.0);
        c.size = size * roll(0.35, 1.0);
        c.life = of == Muck::Spark ? roll(0.25, 0.8) : roll(3.0, 6.0);
        c.shade = static_cast<float>(roll());
        c.muck = of;
        clods_.push_back(c);
    }
}

void Spray::cloud(Muck of, const Vec3& at, double speed, double size, double life, double strength, int count) {
    for (; count > 0 && puffs_.size() < kMostPuffs; --count) {
        Puff p;
        const Vec3 out = Vec3{roll(-1, 1), roll(-0.1, 1), roll(-1, 1)}.normalized();
        p.at = at + out * size * roll();
        p.velocity = out * speed * roll(0.3, 1.0);
        p.size = size * roll(0.7, 1.3);
        p.growth = size * 1.4 * roll(0.7, 1.3);
        p.life = life * roll(0.7, 1.3);
        p.lift = of == Muck::Soot || of == Muck::Smoke ? 1.3 : 0.0;
        p.strength = static_cast<float>(strength * roll(0.6, 1.0));
        p.seed = static_cast<float>(roll());
        p.muck = of;
        puffs_.push_back(p);
    }
}

void Spray::drag(const Vec3& at, const Vec3& carry) {
    sparks(at, {0.0, 1.0, 0.0}, carry, 7);
}

void Spray::burn(const SprayCar& car, double dt) {
    const Vec3 hood = car.pose.to_world({0.0, 0.45, -1.9});
    const auto rise = [&](Muck of, double rate, double strength, double size, double life) {
        int count = 0;
        chance(rate * dt, count);
        for (; count > 0 && puffs_.size() < kMostPuffs; --count) {
            Puff p;
            p.at = hood + car.pose.right * roll(-0.45, 0.45) + car.pose.back * roll(-0.3, 0.4);
            p.velocity = car.velocity * roll(0.5, 0.75) + Vec3{roll(-0.4, 0.4), roll(1.0, 2.4), roll(-0.4, 0.4)};
            p.size = size * roll(0.7, 1.3);
            p.growth = size * 3.2 * roll(0.7, 1.3);
            p.life = life * roll(0.7, 1.3);
            p.lift = 1.6;
            p.strength = static_cast<float>(strength * roll(0.6, 1.0));
            p.seed = static_cast<float>(roll());
            p.muck = of;
            puffs_.push_back(p);
        }
    };
    if (car.burning > 0.01) {
        rise(Muck::Soot, 8.0 + 14.0 * car.burning, 0.15 + 0.45 * car.burning, 0.28, 2.6);
    }
    if (car.boiling) {
        rise(Muck::Steam, 14.0, 0.35, 0.2, 1.3);
    }
}

void Spray::fly(const OvalTrack& track, const std::vector<SprayCar>& cars, double dt) {
    const double wall = track.track_width * 0.5;
    for (std::size_t i = 0; i < clods_.size();) {
        Clod& c = clods_[i];
        c.age += dt;
        c.before = c.at;
        bool gone = c.age > c.life;
        const bool hard = c.muck == Muck::Spark || c.muck == Muck::Splinter || c.muck == Muck::Glass;
        if (!c.lying && !gone) {
            c.velocity.y -= kGravity * dt;
            // The smaller, the sooner the air stops it.
            c.velocity = c.velocity * std::max(1.0 - dt * 0.012 / c.size, 0.0);
            c.at += c.velocity * dt;
            const TrackCoords here = track.coords(c.at);
            const double ground = track.height_at(here.along, here.lateral);
            if (!hard && track.walled(here.along) && std::abs(here.lateral) > wall - kWallSlack && std::abs(here.lateral) < wall + track.wall_thickness &&
                c.at.y < ground + track.wall_height) {
                gone = true;  // stuck to the wall
            } else if (c.at.y < ground + c.size * 0.4) {
                c.at.y = ground + c.size * 0.4;
                if (c.muck == Muck::Spark) {
                    c.velocity = {c.velocity.x * 0.7, std::abs(c.velocity.y) * 0.35, c.velocity.z * 0.7};
                } else if (c.size < kLiesAbove && !hard) {
                    gone = true;
                } else if (c.velocity.length() > 2.5) {
                    c.velocity = {c.velocity.x * 0.45, std::abs(c.velocity.y) * 0.22, c.velocity.z * 0.45};
                } else {
                    c.lying = true;
                    c.velocity = {};
                    c.life = c.age + (hard ? kSplintersLie : kLieFor);
                }
            }
            for (std::size_t k = 0; k < cars.size() && !gone && !hard; ++k) {
                const Vec3 off = c.at - cars[k].pose.origin;
                if (k == c.owner || off.dot(off) > 9.0) {
                    continue;
                }
                const Vec3 in = cars[k].pose.to_local_direction(off);
                if (std::abs(in.x) < 0.92 && std::abs(in.z) < 2.45 && in.y > -0.45 && in.y < 0.75) {
                    grime_[k].front += c.muck == Muck::Water ? 0.0 : kHitGrime * std::pow(c.size / 0.02, 2.0);
                    gone = true;
                }
            }
        }
        if (gone) {
            c = clods_.back();
            clods_.pop_back();
        } else {
            ++i;
        }
    }
    for (std::size_t i = 0; i < puffs_.size();) {
        Puff& p = puffs_[i];
        p.age += dt;
        if (p.age > p.life) {
            p = puffs_.back();
            puffs_.pop_back();
            continue;
        }
        p.size += p.growth * dt;
        const double drag = std::max(1.0 - dt * 2.2, 0.0);
        p.velocity = p.velocity * drag;
        p.at += (p.velocity + Vec3{0.0, p.lift, 0.0}) * dt;
        ++i;
    }
}

void Spray::step(const OvalTrack& track, const std::vector<SprayCar>& cars, double dt) {
    dt = std::clamp(dt, 0.0, 0.05);
    grime_.resize(std::max(grime_.size(), cars.size()));
    fly(track, cars, dt);
    for (std::size_t i = 0; i < cars.size(); ++i) {
        throw_up(cars[i], static_cast<std::uint8_t>(i), dt);
        burn(cars[i], dt);
    }
}

Grime Spray::take_grime(std::size_t car) {
    Grime taken;
    if (car < grime_.size()) {
        std::swap(taken, grime_[car]);
    }
    return taken;
}

}  // namespace dh::port
