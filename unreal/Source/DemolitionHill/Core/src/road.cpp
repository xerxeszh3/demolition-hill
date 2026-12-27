// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/road.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

constexpr double kLineRoom = 4.5;     // m either side of the centreline that the racing line keeps to
constexpr double kCountyRoom = 6.0;   // the same where there's more of it
constexpr double kWallRoom = 4.5;     // m from the edge that it keeps on one that somebody has drawn
constexpr double kSharedBank = 40.0;  // m of straight, at most, between two bends on one bank
constexpr double kLongestLead = 30.0;
constexpr double kMostInTurn = 20.0;
constexpr double kCrest = 0.0035;   // 1/m, how sharp a brow the middle of a drawn road has at most
constexpr double kEasyRamp = 24.0;  // m; a bank with less than that to rise in stays lower

double wrap(double value, double length) {
    const double r = std::fmod(value, length);
    return r < 0.0 ? r + length : r;
}

Vec3 right_of(const Vec3& ahead) { return {-ahead.z, 0.0, ahead.x}; }

}  // namespace

const Road& Road::course(int which) {
    if (which == kCounty) {
        static const Road county({{192.0, -158.0, 48.0}, {84.0, -158.0, 40.0}, {38.0, -62.0, 40.0}, {-62.0, -62.0, 40.0}, {-104.0, -160.0, 42.0}, {-194.0, -152.0, 45.0},
                                  {-198.0, 128.0, 55.0}, {-84.0, 162.0, 45.0}, {-36.0, 60.0, 42.0}, {66.0, 56.0, 42.0}, {98.0, 162.0, 42.0}, {192.0, 152.0, 45.0}},
                                 {192.0, 0.0, -12.0}, kCountyRoom);
        return county;
    }
    static const Road road({{68.0, -78.0, 27.0}, {8.0, -78.0, 22.0}, {8.0, -18.0, 20.0}, {-60.0, -18.0, 24.0}, {-60.0, 68.0, 21.0}, {4.0, 38.0, 34.0}, {68.0, 68.0, 23.0}},
                           {68.0, 0.0, -12.0}, kLineRoom);
    return road;
}

std::shared_ptr<const Road> Road::make(const std::vector<Corner>& corners, const Vec3& start, double width, double banking, int scenery, std::vector<Placed> placed) {
    // A wide road that leans a lot takes longer to do so, or cars would take off where it ends.
    const double easy = kPi * std::sqrt(width * std::tan(banking * kPi / 180.0) * 0.25 / kCrest);
    std::shared_ptr<Road> it(new Road(corners, start, width * 0.5 - kWallRoom, std::max(easy, kEasyRamp)));
    it->scenery_ = scenery;
    it->placed_ = std::move(placed);
    it->look_round(width);
    return it;
}

bool Road::clear(double x, double z, double radius) const {
    return std::none_of(placed_.begin(), placed_.end(), [&](const Placed& it) { return std::hypot(it.at.x - x, it.at.z - z) < it.radius + radius; });
}

// Where there's room for what a fair has, on a road nobody has seen before.
void Road::look_round(double width) {
    // The stand is beside the first straight, clear of the bends at its ends.
    const double ahead = pieces_.front().length, behind = pieces_.back().length;
    stand_length_ = std::clamp(ahead + behind - 10.0, 20.0, 50.0);
    const double from = pieces_.front().start.z + behind - 5.0 - stand_length_ * 0.5, to = pieces_.front().start.z - ahead + 5.0 + stand_length_ * 0.5;
    stand_at_ = std::clamp(pieces_.front().start.z - 8.0, std::min(to, from), std::max(to, from));

    constexpr double kStep = 6.0;
    constexpr double kWheelRoom = 24.0, kYardRoom = 46.0;  // m
    std::vector<Vec3> line;
    double left = 0.0, back = 0.0;
    for (double along = 0.0; along < lap_; along += 4.0) {
        line.push_back(point(along, 0.0));
        left = std::min(left, line.back().x);
        back = std::max(back, line.back().z);
    }
    // Another stretch may come close behind it, with a bank of its own.
    constexpr double kStandDepth = 12.0, kBehindStand = 11.0;  // m
    for (double at = -0.5; at <= 0.5 && stand_length_ > 0.0; at += 0.1) {
        const Vec3 behind_it{pieces_.front().start.x + width * 0.5 + kStandDepth, 0.0, stand_at_ + at * stand_length_};
        if (coords(behind_it).lateral < width * 0.5 + kStandDepth - 0.1 ||
            std::any_of(line.begin(), line.end(), [&](const Vec3& each) { return (each - behind_it).length() < width * 0.5 + kBehindStand; })) {
            stand_length_ = 0.0;
        }
    }
    const double edge = pieces_.front().start.x + width * 0.5;
    for (const Placed& each : placed_) {
        const double across = std::max({edge - each.at.x, each.at.x - edge - kStandDepth, 0.0}), beside = std::max(std::abs(each.at.z - stand_at_) - stand_length_ * 0.5, 0.0);
        if (std::hypot(across, beside) < each.radius) {
            stand_length_ = 0.0;
            break;
        }
    }
    struct Open {
        Vec3 at;
        double room;
    };
    std::vector<Open> all;
    for (double z = -reach_ahead_; z <= back; z += kStep) {
        for (double x = left; x <= furthest_right_; x += kStep) {
            double least = 1e18;
            for (const Vec3& each : line) {
                least = std::min(least, (each.x - x) * (each.x - x) + (each.z - z) * (each.z - z));
            }
            const double room = std::sqrt(least) - width * 0.5;
            if (room >= kWheelRoom && coords({x, 0.0, z}).lateral < 0.0 && clear(x, z, 19.0)) {
                all.push_back({{x, 0.0, z}, room});
            }
        }
    }
    // The big wheel where they see it as they set off, or behind it all.
    wheel_ = {0.0, 0.0, -reach_ahead_ - width * 0.5 - 36.0};
    while (!clear(wheel_.x, wheel_.z, 19.0)) {
        wheel_.z -= 10.0;
    }
    const Vec3 seen = point(60.0, -70.0);
    double nearest = 1e18;
    for (const Open& each : all) {
        const double off = std::hypot(each.at.x - seen.x, each.at.z - seen.z);
        if (off < nearest) {
            nearest = off;
            wheel_ = each.at;
        }
    }
    double most = kYardRoom;
    for (const Open& each : all) {
        if (each.room > most && clear(each.at.x, each.at.z, 36.0) && std::hypot(each.at.x - wheel_.x, each.at.z - wheel_.z) > 62.0) {
            most = each.room;
            yard_ = each.at;
            has_yard_ = true;
        }
    }
}

Road::Road(const std::vector<Corner>& corners, const Vec3& start, double most_off, double easy_ramp) {
    Vec3 cursor = start;
    const auto add = [&](double length, double side, double radius, const Vec3& ahead) {
        Piece piece{lap_, length, side, radius, cursor, ahead, right_of(ahead), {}};
        piece.middle = cursor - piece.right * (side * radius);
        lap_ += length;
        pieces_.push_back(piece);
    };
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Corner& next_corner = corners[(i + 1) % corners.size()];
        const Vec3 here{corners[i].x, 0.0, corners[i].z}, next{next_corner.x, 0.0, next_corner.z};
        const Vec3 in = (here - cursor).normalized(), out = (next - here).normalized();
        const double turned = std::atan2(in.cross(out).y, in.dot(out));  // + = left
        const double cut = corners[i].radius * std::tan(std::abs(turned) * 0.5);
        add(std::max((here - cursor).length() - cut, 0.0), 0.0, 0.0, in);
        cursor = here - in * cut;
        turns_.push_back({lap_, corners[i].radius * std::abs(turned), corners[i].radius, turned > 0.0 ? 1.0 : -1.0});
        add(turns_.back().length, turns_.back().side, corners[i].radius, in);
        cursor = here + out * cut;
    }
    add((start - cursor).length(), 0.0, 0.0, (start - cursor).normalized());

    for (const OvalTrack::Turn& turn : turns_) {
        if (!banks_.empty() && banks_.back().side == turn.side && turn.from - banks_.back().from - banks_.back().length < kSharedBank) {
            banks_.back().length = turn.from + turn.length - banks_.back().from;
        } else {
            banks_.push_back({turn.from, turn.length, turn.side, 0.0, 0.0, 1.0});
        }
    }
    for (std::size_t i = 0; i < banks_.size(); ++i) {
        Bank& bank = banks_[i];
        Bank& after = banks_[(i + 1) % banks_.size()];
        bank.lead_out = after.lead_in = std::min(kLongestLead, 0.5 * wrap(after.from - bank.from - bank.length, lap_));
    }
    for (Bank& bank : banks_) {
        const double ramp = std::min(bank.lead_in, bank.lead_out) + std::min(kMostInTurn, bank.length * 0.25);
        // Less than its share again on a drawn one: there's no end to how short its bends can be.
        bank.share = std::min(easy_ramp > 0.0 ? std::pow(ramp / easy_ramp, 2.0) : ramp / kEasyRamp, 1.0);
    }
    find_line(most_off);
    furthest_right_ = start.x;
    for (double along = 0.0; along < lap_; along += 1.0) {
        const Vec3 at = point(along, 0.0);
        reach_ahead_ = std::max(reach_ahead_, std::abs(at.z));
        furthest_right_ = std::max(furthest_right_, at.x);
    }
}

Vec3 Road::point(double along, double lateral) const {
    along = wrap(along, lap_);
    std::size_t i = pieces_.size() - 1;
    while (i > 0 && pieces_[i].from > along) {
        --i;
    }
    const Piece& piece = pieces_[i];
    const double on = along - piece.from;
    if (piece.side == 0.0) {
        return piece.start + piece.ahead * on + piece.right * lateral;
    }
    const double turned = on / piece.radius;
    const Vec3 right = piece.right * std::cos(turned) + piece.ahead * (piece.side * std::sin(turned));
    return piece.middle + right * (piece.side * piece.radius + lateral);
}

TrackCoords Road::coords(const Vec3& point) const {
    constexpr double kSlack = 1e-7;  // the pieces join up, but for rounding
    TrackCoords best{0.0, 1e9};
    for (const Piece& piece : pieces_) {
        const Vec3 off{point.x - (piece.side == 0.0 ? piece.start : piece.middle).x, 0.0, point.z - (piece.side == 0.0 ? piece.start : piece.middle).z};
        if (piece.side == 0.0) {
            const double on = off.dot(piece.ahead), lateral = off.dot(piece.right);
            if (on >= -kSlack && on <= piece.length + kSlack && std::abs(lateral) < std::abs(best.lateral)) {
                best = {piece.from + std::clamp(on, 0.0, piece.length), lateral};
            }
            continue;
        }
        const double lateral = piece.side * (off.length() - piece.radius);
        if (std::abs(lateral) >= std::abs(best.lateral)) {
            continue;
        }
        const double on = std::atan2(off.dot(piece.ahead), piece.side * off.dot(piece.right)) * piece.radius;
        if (on >= -kSlack && on <= piece.length + kSlack) {
            best = {piece.from + std::clamp(on, 0.0, piece.length), lateral};
        }
    }
    best.along = wrap(best.along, lap_);
    return best;
}

// The bank whose ground this is, and how far into it: - before or after.
const Road::Bank& Road::bank_near(double along, double& into) const {
    const Bank* nearest = &banks_.front();
    into = -1e9;
    for (const Bank& bank : banks_) {
        const double past = std::remainder(along - bank.from - bank.length * 0.5, lap_);
        const double inside = bank.length * 0.5 - std::abs(past);
        if (inside > into) {
            into = inside;
            nearest = &bank;
        }
    }
    return *nearest;
}

double Road::banked(double along) const {
    double into = 0.0;
    const Bank& bank = bank_near(along, into);
    const double lead = std::remainder(along - bank.from - bank.length * 0.5, lap_) < 0.0 ? bank.lead_in : bank.lead_out;
    const double t = std::clamp((into + lead) / (lead + std::min(kMostInTurn, bank.length * 0.25)), 0.0, 1.0);
    return bank.share * (0.5 - 0.5 * std::cos(kPi * t));
}

double Road::side(double along) const {
    double into = 0.0;
    return bank_near(along, into).side;
}

double Road::to_turn(double along) const {
    along = wrap(along, lap_);
    for (const OvalTrack::Turn& turn : turns_) {
        if (along <= turn.from + turn.length) {
            return std::max(turn.from - along, 0.0);
        }
    }
    return lap_ - along + turns_.front().from;
}

double Road::turn_side(double along) const {
    along = wrap(along, lap_);
    for (const OvalTrack::Turn& turn : turns_) {
        if (along <= turn.from + turn.length) {
            return turn.side;
        }
    }
    return turns_.front().side;
}

double Road::radius(double along) const {
    along = wrap(along, lap_);
    for (const OvalTrack::Turn& turn : turns_) {
        if (along <= turn.from + turn.length) {
            return turn.radius;
        }
    }
    return turns_.front().radius;
}

double Road::at(const std::vector<double>& table, double along) const {
    const std::size_t count = table.size();
    const double place = wrap(along, lap_) / lap_ * static_cast<double>(count);
    const std::size_t i = std::min(static_cast<std::size_t>(place), count - 1);
    const double on = place - static_cast<double>(i);
    return table[i] * (1.0 - on) + table[(i + 1) % count] * on;
}

// The way round that bends least: every point moves across the road until the
// path is as straight there as its neighbours let it. First with few points,
// far apart, or it would take for ever to get anywhere.
void Road::find_line(double most_off) {
    const std::size_t fine = 8 * static_cast<std::size_t>(std::lround(lap_ / 8.0));
    line_.assign(fine / 8, 0.0);
    std::vector<Vec3> path;
    for (std::size_t count = fine / 8, rounds = 4000;; count *= 2, rounds /= 2) {
        std::vector<Vec3> middle(count), right(count);
        path.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            const double along = lap_ * static_cast<double>(i) / static_cast<double>(count);
            middle[i] = point(along, 0.0);
            right[i] = point(along, 1.0) - middle[i];
            path[i] = middle[i] + right[i] * line_[i];
        }
        const auto bent = [&](std::size_t i) { return path[(i + count - 1) % count] - path[i] * 2.0 + path[(i + 1) % count]; };
        for (std::size_t round = 0; round < rounds; ++round) {
            for (std::size_t i = 0; i < count; ++i) {
                const Vec3 pull = bent((i + count - 1) % count) - bent(i) * 2.0 + bent((i + 1) % count);
                line_[i] = std::clamp(line_[i] - pull.dot(right[i]) / 6.0, -most_off, most_off);
                path[i] = middle[i] + right[i] * line_[i];
            }
        }
        if (count == fine) {
            break;
        }
        std::vector<double> finer(count * 2);
        for (std::size_t i = 0; i < count; ++i) {
            finer[i * 2] = line_[i];
            finer[i * 2 + 1] = 0.5 * (line_[i] + line_[(i + 1) % count]);
        }
        line_ = finer;
    }
    constexpr std::size_t kReach = 3;
    std::vector<double> raw(fine);
    for (std::size_t i = 0; i < fine; ++i) {
        const Vec3 in = path[i] - path[(i + fine - kReach) % fine], out = path[(i + kReach) % fine] - path[i];
        raw[i] = in.cross(out).y / (in.length() * out.length()) * 2.0 / (in.length() + out.length());
    }
    bend_.resize(fine);
    for (std::size_t i = 0; i < fine; ++i) {
        double sum = 0.0;
        for (std::size_t k = 0; k < 2 * kReach + 1; ++k) {
            sum += raw[(i + fine + k - kReach) % fine];
        }
        bend_[i] = sum / (2.0 * kReach + 1.0);
    }
}

}  // namespace dh::port
