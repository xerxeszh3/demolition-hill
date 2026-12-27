// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/road.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

constexpr double kLineRoom = 4.5;     // m either side of the centreline that the racing line keeps to
constexpr double kCountyRoom = 6.0;   // the same where there's more of it
constexpr double kSharedBank = 40.0;  // m of straight, at most, between two bends on one bank
constexpr double kLongestLead = 30.0;
constexpr double kMostInTurn = 20.0;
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

Road::Road(const std::vector<Corner>& corners, const Vec3& start, double most_off) {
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
        add((here - cursor).length() - cut, 0.0, 0.0, in);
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
        bank.share = std::min(ramp / kEasyRamp, 1.0);
    }
    find_line(most_off);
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

double Road::reach_ahead() const {
    double most = 0.0;
    for (double along = 0.0; along < lap_; along += 1.0) {
        most = std::max(most, std::abs(point(along, 0.0).z));
    }
    return most;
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
