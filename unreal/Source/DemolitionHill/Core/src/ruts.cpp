// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/ruts.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "dh/port/line_driver.hpp"

namespace dh::port {
namespace {
using vehicle::Surface;

constexpr double kQuarter = 4600.0;  // N, about a quarter of a car
// The same load again goes less far in each time: after n of them it's as deep
// as the first one times n^(1/3). Published fits for soft soil have the root
// between 2 and 3, for firm soil 3 and up.
constexpr double kPasses = 3.0;
// Bekker's plate goes in with the load, a round wheel with its power of 2/3.
constexpr double kByLoad = 2.0 / 3.0;
constexpr double kMostLoad = 3.0;     // quarters: what lands on its wheels isn't digging a well
constexpr double kDigs = 1.2;         // times deeper than rolling, sliding or spinning
constexpr double kHeaps = 0.5;        // of what's pushed out goes up beside the tyre; the rest is packed
constexpr double kHeapMost = 0.4;     // of the deepest a rut gets there
constexpr double kHeapWide = 0.16;    // m
constexpr double kCrumbles = 1.2;     // how fast a heap goes flat under a tyre, per pass
constexpr double kHalfTyre = kWheelWidth * 0.5;
constexpr double kSteepest = 0.45;    // rise over run that earth stands at next to a tyre
// A wheel and its share of the axle on the tyre's spring, 200 N per mm: that
// bounces ten times a second, and the car's dampers take 0.4 of what would stop it dead.
constexpr double kWheelMass = 48.0;  // kg
constexpr double kHops = 2.0 * kPi * 10.0, kHopDamping = 0.4;
constexpr int kHopSteps = 4;          // to a step of the game's
constexpr double kMostPress = 2.0;    // times its load
constexpr double kPacked = 0.05, kPolished = 0.03, kCrumbs = 0.03;  // m deep or high that's all the way
constexpr double kPacksTo = 0.6, kPolishesTo = 0.25, kCrumblesTo = 0.6;
// A wheel's rolling resistance from what it presses in: Bekker's for a rigid
// one is 0.75 sqrt(sinkage / diameter), and a tyre flattens out a bit.
constexpr double kSinkDrag = 0.5;
constexpr double kFirmDrag = 0.5;     // of the table's, which has the sinking in it, that's left on ground that no longer gives
// Mud, worked through by wheels, is slicker, and doesn't get easier to roll through.
constexpr double kChurned = 0.08;     // m deep that's all the way
constexpr double kChurnCosts = 0.15;  // of its grip
constexpr double kMudStands = 0.2;    // rise over run that wet mud stays at
constexpr double kSlides = 45.0;      // s until what's steeper than that has gone down by 2/3
constexpr double kSettleEvery = 2.0;  // s between two looks at the same row
// Rain in a rut is pushed away: half its density times speed squared, times what the
// tyre shows of itself to it, times this (NASA's and the FAA's for one wheel in standing water).
constexpr double kWaterDrag = 0.75, kWaterWeighs = 1000.0;
constexpr double kFills = 0.3;        // of a rut's depth, in rain
constexpr double kClearFrom = 9.0, kClearTo = 14.0;  // m past the eight's crossing, where two pieces of the lap share the ground
constexpr double kEarlier = 0.35;     // of the deepest, from the rounds before
constexpr int kWorthTelling = 2;      // steps

double smooth(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double hashed(int x, int y) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (h ^ (h >> 16)) / 4294967295.0;
}
// 0..1, `turns`: how many of its steps along go once round.
double noise(double x, double y, int turns) {
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const double u = smooth(0.0, 1.0, x - x0), v = smooth(0.0, 1.0, y - y0);
    const auto at = [&](int dx, int dy) { return hashed(x0 + dx, ((y0 + dy) % turns + turns) % turns); };
    return std::lerp(std::lerp(at(0, 0), at(1, 0), u), std::lerp(at(0, 1), at(1, 1), u), v);
}

// Which way a straight line across the map goes in the world.
struct Ways {
    Vec3 out, on;
};
Ways ways_of(const OvalTrack& track, const Pose& there) {
    if (!track.arena) {
        return {there.right, -there.back};
    }
    const auto flat = [&](const Vec3& way) { return (way - there.up * way.dot(there.up)).normalized(); };
    return {flat({1.0, 0.0, 0.0}), flat({0.0, 0.0, -1.0})};
}
}  // namespace

Give give_of(int surface) {
    switch (static_cast<Surface>(surface)) {
        case Surface::PackedDirt: return {0.004, 0.045};
        case Surface::LooseDirt: return {0.015, 0.10};
        case Surface::Mud: return {0.028, 0.12};
        case Surface::Grass: return {0.006, 0.06};
        case Surface::Snow: return {0.004, 0.04};
        case Surface::DeepSnow: return {0.045, 0.13};
        case Surface::Ice: return {0.0002, 0.004};
        default: return {};
    }
}

bool is_ruts(const Bytes& news) { return news.size() > 1 && news[1] == kRutNews; }

Ruts::Ruts(const OvalTrack& track) : track_(track), arena_(track.arena), snowy_(track.paving == vehicle::Paving::Snow) {
    if (track.paving == vehicle::Paving::Asphalt) {
        return;
    }
    wide_ = arena_ ? 2.0 * track.track_width : track.track_width;
    long_ = arena_ ? 2.0 * track.track_width + track.straight_length : track.lap_length();
    columns_ = static_cast<int>(std::ceil(wide_ / (arena_ ? kArenaCell : kAcross)));
    // Whole pieces of them.
    rows_ = static_cast<int>(std::ceil(long_ / (arena_ ? kArenaCell : kAlong) / kRowsAPiece)) * kRowsAPiece;
    cell_across_ = wide_ / columns_;
    cell_along_ = long_ / rows_;
    const std::size_t cells = static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_);
    depth_.assign(cells, 0.0f);
    first_ = most_ = loose_ = wet_ = depth_;
    known_.assign(cells, 0);
    changed_.assign(static_cast<std::size_t>(rows_), 1);
    stale_.assign(static_cast<std::size_t>(rows_ / kRowsAPiece), 0);

    const TrackGround ground = track.ground();
    const Give firm = give_of(static_cast<int>(snowy_ ? Surface::Snow : Surface::PackedDirt));
    const Give loose = give_of(static_cast<int>(snowy_ ? Surface::DeepSnow : Surface::LooseDirt));
    const Give slick = give_of(static_cast<int>(snowy_ ? Surface::Ice : Surface::Mud));
    const int bends = std::max(static_cast<int>(long_ / 45.0), 1);
    for (int row = 0; row < rows_; ++row) {
        const double along = (row + 0.5) * cell_along_;
        const double open = track.eight ? smooth(kClearFrom, kClearTo, std::abs(track.past_crossing(along))) : 1.0;
        for (int column = 0; column < columns_; ++column) {
            const double lateral = (column + 0.5) * cell_across_ - wide_ * 0.5;
            TrackCoords here{along, lateral};
            if (arena_) {
                here = track.coords({lateral, 0.0, long_ * 0.5 - along});
                if (std::abs(here.lateral) > track.track_width * 0.5) {
                    continue;
                }
            }
            const TrackCoords there = ground.on_oval(here);
            const double off = std::clamp((std::abs(there.lateral - ground.groove_center) - ground.groove_half_width) / std::max(ground.groove_fade, 1e-6), 0.0, 1.0);
            const double looseness = off * off * (3.0 - 2.0 * off);
            const double wet = ground.dampness(there.along, there.lateral);
            const auto blend = [&](double Give::*of) { return open * std::lerp(std::lerp(firm.*of, loose.*of, looseness), slick.*of, wet); };
            const std::size_t i = index(row, column);
            first_[i] = static_cast<float>(blend(&Give::first));
            most_[i] = static_cast<float>(blend(&Give::most));
            loose_[i] = static_cast<float>(looseness * (1.0 - wet));
            wet_[i] = static_cast<float>(snowy_ ? 0.0 : open * wet);
            const double worn = arena_ ? noise(lateral / 2.2 + 300.0, along / 2.2, 1 << 20) : noise(lateral / 0.7 + 300.0 + 2.0 * noise(7.5, along / long_ * bends, bends), along / long_ * bends, bends);
            depth_[i] = static_cast<float>(most_[i] * kEarlier * smooth(0.35, 0.85, worn));
            known_[i] = static_cast<std::int8_t>(told(row, column));
        }
    }
    built_ = known_;
}

TrackCoords Ruts::spot(const Vec3& point) const {
    return arena_ ? TrackCoords{long_ * 0.5 - point.z, point.x} : track_.coords(point);
}

double Ruts::at(double row, double column) const {
    const int r = static_cast<int>(std::floor(row)), c = static_cast<int>(std::floor(column));
    const double v = row - r, u = column - c;
    const int c0 = std::clamp(c, 0, columns_ - 1), c1 = std::clamp(c + 1, 0, columns_ - 1);
    const int r0 = wrapped(r), r1 = wrapped(r + 1);
    return std::lerp(std::lerp(depth(r0, c0), depth(r0, c1), u), std::lerp(depth(r1, c0), depth(r1, c1), u), v);
}

Ruts::Under Ruts::under(const TrackCoords& where) const {
    Under out;
    if (!any() || std::abs(where.lateral) > wide_ * 0.5) {
        return out;
    }
    const double column = (where.lateral + wide_ * 0.5) / cell_across_ - 0.5, row = where.along / cell_along_ - 0.5;
    // Across the tread, and the same a bit to each side and ahead for the slope.
    const double side = kHalfTyre / cell_across_, on = kHalfTyre / cell_along_;
    const double left = at(row, column - side), middle = at(row, column), right = at(row, column + side);
    out.depth = 0.25 * left + 0.5 * middle + 0.25 * right;
    out.outward = std::clamp((left - right) / (2.0 * kHalfTyre), -kSteepest, kSteepest);
    out.ahead = std::clamp((at(row - on, column) - at(row + on, column)) / (2.0 * kHalfTyre), -kSteepest, kSteepest);
    const std::size_t i = index(wrapped(static_cast<int>(std::lround(row))), std::clamp(static_cast<int>(std::lround(column)), 0, columns_ - 1));
    const double first = first_[i], deep = std::max(out.depth, 0.0);
    out.sinks = deep >= most_[i] ? 0.0 : std::min(std::cbrt(deep * deep * deep + first * first * first), static_cast<double>(most_[i])) - deep;
    const double driven = std::clamp(deep / kPacked, 0.0, 1.0);
    out.packs = kPacksTo * loose_[i] * driven;
    out.polish = snowy_ ? kPolishesTo * (1.0 - loose_[i]) * std::clamp(deep / kPolished, 0.0, 1.0) : 0.0;
    out.crumbs = kCrumblesTo * std::clamp(-out.depth / kCrumbs, 0.0, 1.0);
    out.wet = wet_[i];
    out.churned = out.wet * std::clamp(deep / kChurned, 0.0, 1.0);
    out.water = track_.raining ? kFills * deep * out.wet : 0.0;
    return out;
}

void Ruts::press(const TrackCoords& where, double out, double on, double travel, double load, double slide) {
    if (!any() || travel <= 0.0 || load <= 0.0 || std::abs(where.lateral) > wide_ * 0.5) {
        return;
    }
    const double sinks = std::pow(std::min(load / kQuarter, kMostLoad), kByLoad) * (1.0 + kDigs * std::clamp(slide, 0.0, 1.0));
    // A line is at least as wide as the cells it goes over can show.
    const double half = kHalfTyre + 0.25 * (std::abs(on) * cell_across_ + std::abs(out) * cell_along_);
    const double soft = 0.5 * (std::abs(on) * cell_across_ + std::abs(out) * cell_along_);
    const double length = std::max(std::abs(on) * cell_along_ + std::abs(out) * cell_across_, 0.15);
    const double wide = half + soft + kHeapWide;
    const double reach_out = std::abs(on) * wide + std::abs(out) * length, reach_on = std::abs(out) * wide + std::abs(on) * length;
    const int c0 = std::max(static_cast<int>(std::ceil((where.lateral - reach_out + wide_ * 0.5) / cell_across_ - 0.5)), 0);
    const int c1 = std::min(static_cast<int>(std::floor((where.lateral + reach_out + wide_ * 0.5) / cell_across_ - 0.5)), columns_ - 1);
    const int r0 = static_cast<int>(std::ceil((where.along - reach_on) / cell_along_ - 0.5));
    const int r1 = static_cast<int>(std::floor((where.along + reach_on) / cell_along_ - 0.5));

    double moved = 0.0, room = 0.0;
    for (const bool heaping : {false, true}) {
        if (heaping && (moved <= 0.0 || room <= 0.0)) {
            break;
        }
        for (int row = r0; row <= r1; ++row) {
            const int r = wrapped(row);
            for (int column = c0; column <= c1; ++column) {
                const double dx = (column + 0.5) * cell_across_ - wide_ * 0.5 - where.lateral, dy = (row + 0.5) * cell_along_ - where.along;
                const double aside = std::abs(dx * on - dy * out);
                const double share = std::max(1.0 - std::abs(dx * out + dy * on) / length, 0.0);  // adds up to one pass
                if (share <= 0.0 || aside >= wide) {
                    continue;
                }
                const std::size_t i = index(r, column);
                const double under = 1.0 - smooth(half - soft * 0.5, half + soft * 0.5, aside);
                const double beside = (1.0 - under) * (1.0 - smooth(half + soft * 0.5, wide, aside));
                double now = depth_[i];
                if (!heaping) {
                    room += beside * share;
                    const double pass = under * share * travel / length;
                    if (pass <= 0.0) {
                        continue;
                    }
                    if (now < 0.0) {
                        now *= std::exp(-kCrumbles * pass);
                    }
                    const double before = std::max(now, 0.0), sunk = first_[i] * sinks;
                    if (before < most_[i]) {
                        const double after = std::min(std::cbrt(before * before * before + sunk * sunk * sunk * pass), static_cast<double>(most_[i]));
                        moved += after - before;
                        now += after - before;
                    }
                } else {
                    const double least = -kHeapMost * most_[i];
                    now = now <= least ? now : std::max(now - moved * kHeaps * beside * share / room, least);
                }
                if (now != depth_[i]) {
                    depth_[i] = static_cast<float>(now);
                    changed_[static_cast<std::size_t>(r)] = 1;
                    stale_[static_cast<std::size_t>(r / kRowsAPiece)] = 1;
                }
            }
        }
    }
}

void Ruts::settle(double dt) {
    if (!any() || snowy_) {
        return;
    }
    settled_ += rows_ * dt / kSettleEvery;
    // Half the difference levels two cells; no more than half of that at once, as
    // each has another beside it.
    const double share = 0.5 * std::min(1.0 - std::exp(-kSettleEvery / kSlides), 0.5);
    const auto slide = [&](std::size_t a, std::size_t b, double apart) {
        const double wet = std::min(wet_[a], wet_[b]);
        const double lower = static_cast<double>(depth_[b]) - depth_[a], steep = std::abs(lower) - kMudStands * apart;
        if (wet < 0.05 || steep <= kStep) {
            return false;
        }
        const float by = static_cast<float>(std::copysign(steep * share * wet, lower));
        depth_[a] += by;
        depth_[b] -= by;
        return true;
    };
    for (; settled_ >= 1.0; settled_ -= 1.0) {
        const int row = settling_, next = wrapped(row + 1);
        settling_ = next;
        for (int column = 0; column < columns_; ++column) {
            const std::size_t here = index(row, column);
            bool moved = column + 1 < columns_ && slide(here, here + 1, cell_across_);
            if (slide(here, index(next, column), cell_along_)) {
                moved = true;
                changed_[static_cast<std::size_t>(next)] = 1;
                stale_[static_cast<std::size_t>(next / kRowsAPiece)] = 1;
            }
            if (moved) {
                changed_[static_cast<std::size_t>(row)] = 1;
                stale_[static_cast<std::size_t>(row / kRowsAPiece)] = 1;
            }
        }
    }
}

std::vector<int> Ruts::take_changed() {
    std::vector<int> all;
    for (int row = 0; row < rows_; ++row) {
        if (changed_[static_cast<std::size_t>(row)]) {
            changed_[static_cast<std::size_t>(row)] = 0;
            all.push_back(row);
        }
    }
    return all;
}

int Ruts::told(int row, int column) const { return std::clamp(static_cast<int>(std::lround(depth(row, column) / kStep)), -127, 127); }

// Round, piece, then runs of columns, row after row: how many are as they were,
// how many aren't, and those.
Bytes Ruts::tell(std::uint8_t round) {
    int worst = 0, piece = -1;
    for (int p = 0; p < static_cast<int>(stale_.size()); ++p) {
        if (!stale_[static_cast<std::size_t>(p)]) {
            continue;
        }
        int off = 0;
        for (int row = p * kRowsAPiece; row < (p + 1) * kRowsAPiece; ++row) {
            for (int column = 0; column < columns_; ++column) {
                const int by = std::abs(told(row, column) - known_[index(row, column)]);
                off += by >= kWorthTelling ? by : 0;
            }
        }
        if (off == 0) {
            stale_[static_cast<std::size_t>(p)] = 0;
        } else if (off > worst) {
            worst = off;
            piece = p;
        }
    }
    if (piece < 0) {
        return {};
    }
    Writer out;
    out.u8(round);
    out.u8(kRutNews);
    out.u16(static_cast<std::uint16_t>(piece));
    const std::size_t from = index(piece * kRowsAPiece, 0), cells = static_cast<std::size_t>(columns_) * kRowsAPiece;
    const auto news = [&](std::size_t i) {
        const int row = piece * kRowsAPiece + static_cast<int>(i) / columns_, column = static_cast<int>(i) % columns_;
        return std::abs(told(row, column) - known_[from + i]) >= kWorthTelling;
    };
    std::size_t i = 0;
    // The rest goes next time.
    while (i < cells && out.bytes().size() + 2 + 255 < kMessageMost) {
        std::size_t same = 0, other = 0;
        while (i + same < cells && same < 255 && !news(i + same)) {
            ++same;
        }
        while (i + same + other < cells && other < 255 && news(i + same + other)) {
            ++other;
        }
        out.u8(static_cast<std::uint8_t>(same));
        out.u8(static_cast<std::uint8_t>(other));
        for (std::size_t k = i + same; k < i + same + other; ++k) {
            const int now = told(piece * kRowsAPiece + static_cast<int>(k) / columns_, static_cast<int>(k) % columns_);
            known_[from + k] = static_cast<std::int8_t>(now);
            out.u8(static_cast<std::uint8_t>(now + 128));
        }
        i += same + other;
    }
    return out.bytes();
}

void Ruts::tell_anew() {
    known_ = built_;
    std::fill(stale_.begin(), stale_.end(), std::uint8_t{1});
}

bool Ruts::hear(const Bytes& news, std::uint8_t round) {
    Reader in(news);
    std::uint8_t kind = 0, which = 0;
    std::uint16_t piece = 0;
    if (!any() || !in.u8(which) || which != round || !in.u8(kind) || kind != kRutNews || !in.u16(piece) || piece >= stale_.size()) {
        return false;
    }
    const std::size_t from = index(piece * kRowsAPiece, 0), cells = static_cast<std::size_t>(columns_) * kRowsAPiece;
    std::vector<std::pair<std::size_t, float>> heard;
    std::size_t i = 0;
    while (in.remaining() > 0) {
        std::uint8_t same = 0, other = 0;
        if (!in.u8(same) || !in.u8(other) || i + same + other > cells) {
            return false;
        }
        i += same;
        for (int k = 0; k < other; ++k, ++i) {
            std::uint8_t is = 0;
            if (!in.u8(is) || is == 0) {
                return false;
            }
            heard.push_back({from + i, static_cast<float>((is - 128) * kStep)});
        }
    }
    for (const auto& [where, is] : heard) {
        // Nothing gets deeper than it does here.
        depth_[where] = std::clamp(is, static_cast<float>(-kHeapMost) * most_[where], most_[where]);
        changed_[where / static_cast<std::size_t>(columns_)] = 1;
    }
    return true;
}

WheelHit land_on(const OvalTrack& track, const TrackGround& ground, const Ruts& ruts, const Chassis& chassis, int wheel, const Pose& pose, RutFeel& feel, double dt) {
    const Vec3 mount = pose.to_world(chassis.mount(wheel));
    const TrackCoords at = track.coords(mount);
    const Pose there = track.pose_at(at.along, at.lateral);
    if (!ruts.any()) {
        WheelHit hit = chassis.land(wheel, pose, there.origin, there.up);
        hit.ground = ground.sample(mount.x, mount.z, chassis.tyres, chassis.ground_speed());
        return hit;
    }
    // Where the tyre is, not the top of its spring: they're apart when it leans.
    const Vec3 foot = mount - pose.up * std::max((mount - there.origin).dot(there.up), 0.0);
    const Ruts::Under under = ruts.under(track.arena ? ruts.spot(foot) : track.coords(foot));
    const double height = -under.depth;
    if (!feel.on) {
        feel = {false, height, 0.0, 1.0};
    }
    const double before = feel.speed;
    for (int i = 0; i < kHopSteps; ++i) {
        const double step = dt / kHopSteps;
        feel.speed += (kHops * kHops * (height - feel.height) - 2.0 * kHopDamping * kHops * feel.speed) * step;
        feel.height += feel.speed * step;
    }
    WheelHit hit = chassis.land(wheel, pose, there.origin + there.up * feel.height, there.up);
    feel.on = hit.hit;
    hit.on_track = true;
    hit.ground = ground.sample(mount.x, mount.z, chassis.tyres, chassis.ground_speed());
    if (!hit.hit) {
        return hit;
    }
    const Ways ways = ways_of(track, there);
    hit.uphill = ways.out * under.outward + ways.on * under.ahead;
    hit.rising = feel.speed;
    // Throwing the wheel up takes a push from the ground, and the tyre holds by what it's pressed with.
    const double carried = std::max(chassis.sim().wheels()[static_cast<std::size_t>(wheel)].suspension_force, kWheelMass * kGravity);
    feel.load = dt > 0.0 ? std::clamp(1.0 + kWheelMass * (feel.speed - before) / dt / carried, 0.0, kMostPress) : 1.0;

    const bool snowy = track.paving == vehicle::Paving::Snow;
    vehicle::SurfaceGrip& grip = hit.ground.grip;
    // Tall lugs and wide gaps go through mud as easily whether it's in the table or here.
    const double usual = chassis.tyres == Tyres::AllTerrain ? 1.0 : grip.rolling_resistance / ground.sample(mount.x, mount.z).grip.rolling_resistance;
    const auto towards = [&](Surface to, double share) {
        if (share > 0.0) {
            grip = vehicle::blend_grip(grip, on_tyres(chassis.tyres, static_cast<int>(to), vehicle::surface_grip(static_cast<int>(to))), share);
        }
    };
    towards(snowy ? Surface::Snow : Surface::PackedDirt, under.packs);
    towards(Surface::Ice, under.polish);
    const double firm = grip.mu;
    towards(snowy ? Surface::DeepSnow : Surface::LooseDirt, under.crumbs);
    grip.mu = std::min(grip.mu, firm);  // a heap of mud or ice is no better than what it came from
    grip.mu *= 1.0 - kChurnCosts * under.churned;
    // Pressed harder a tyre holds better, but not by as much: what it loses going
    // light over a bump it doesn't get back.
    const vehicle::TireParams& tyre = chassis.params().tire;
    grip.mu *= feel.load * std::max(1.0 - tyre.load_sensitivity * carried / tyre.nominal_load * (feel.load - 1.0), 0.5);
    const double speed = chassis.ground_speed();
    const double water = 0.5 * kWaterWeighs * speed * speed * kWaterDrag * kWheelWidth * under.water / std::max(carried, kQuarter * 0.5);
    grip.rolling_resistance = std::lerp(kFirmDrag, 1.0, under.wet) * grip.rolling_resistance + kSinkDrag * usual * std::sqrt(under.sinks / (2.0 * chassis.params().wheel_radius)) + water;
    return hit;
}

void press_in(Ruts& ruts, const Chassis& chassis, const BodyState& body, const std::array<WheelHit, vehicle::kWheelCount>& hits, double dt) {
    if (!ruts.any()) {
        return;
    }
    for (int i = 0; i < vehicle::kWheelCount; ++i) {
        const WheelHit& hit = hits[static_cast<std::size_t>(i)];
        const bool earth = hit.ground.surface != static_cast<int>(Surface::Steel) && hit.ground.surface != static_cast<int>(Surface::Wood);
        if (!hit.hit || !hit.on_track || !earth) {
            continue;
        }
        const vehicle::WheelOutput& wheel = chassis.sim().wheels()[static_cast<std::size_t>(i)];
        const Vec3 over = body.velocity_at(hit.point);
        const Vec3 flat = over - hit.normal * over.dot(hit.normal);
        const double speed = flat.length();
        // A wheel that spins on the spot digs with its tread, but not a well.
        const double tread = std::abs(wheel.omega) * chassis.params().wheel_radius;
        const double spun = std::clamp(tread - speed, 0.0, 4.0) * 0.25;
        const double travel = (speed + spun) * dt;
        if (travel < 1e-5) {
            continue;
        }
        const Vec3 way = speed > 0.2 ? flat * (1.0 / speed) : -body.pose.back;
        const Ways ways = ways_of(ruts.track(), ruts.track().arena ? Pose{hit.point, {1.0, 0.0, 0.0}, hit.normal, {0.0, 0.0, 1.0}} : ruts.track().pose_at(ruts.spot(hit.point).along, 0.0));
        double out = way.dot(ways.out), on = way.dot(ways.on);
        const double size = std::hypot(out, on);
        if (size < 1e-6) {
            continue;
        }
        const double slide = std::max(std::clamp((std::abs(wheel.slip_ratio) - 0.3) / 0.7, 0.0, 1.0), speed > 1.0 ? std::clamp((std::abs(std::sin(wheel.slip_angle)) - 0.2) / 0.6, 0.0, 1.0) : 0.0);
        ruts.press(ruts.spot(hit.point), out / size, on / size, travel, wheel.suspension_force, slide);
    }
}

}  // namespace dh::port
