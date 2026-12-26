// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/glass.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace dh::port {
namespace {

// In health that a hit right on it costs the car.
constexpr double kWindowHolds = 15.0;
constexpr double kScreenCracks = 7.0;
constexpr double kScreenHolds = 62.0;
constexpr double kFaintest = 3.0;   // lighter ones it doesn't feel
constexpr double kCloseBy = 0.3;    // m, as good as on it
constexpr double kReach = 2.1;      // m beyond that, where the last of it is felt

double dice(std::uint32_t seed) {
    seed ^= seed >> 16;
    seed *= 0x7feb352dU;
    seed ^= seed >> 15;
    seed *= 0x846ca68bU;
    seed ^= seed >> 16;
    return seed / 4294967296.0;
}

Vec3 to_vec(const damage::Float3& p) { return {p.x, p.y, p.z}; }

}  // namespace

Glazing::Glazing(const SheetShape& shape, std::uint32_t seed) {
    points_.reserve(shape.points.size());
    for (const damage::Float3& p : shape.points) {
        points_.push_back(to_vec(p));
    }
    // What touches is one pane.
    std::vector<int> parent(points_.size());
    std::iota(parent.begin(), parent.end(), 0);
    const auto top = [&parent](int a) {
        while (parent[static_cast<std::size_t>(a)] != a) {
            a = parent[static_cast<std::size_t>(a)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(a)])];
        }
        return a;
    };
    for (std::size_t i = 0; i + 2 < shape.triangles.size(); i += 3) {
        parent[static_cast<std::size_t>(top(shape.triangles[i + 1]))] = top(shape.triangles[i]);
        parent[static_cast<std::size_t>(top(shape.triangles[i + 2]))] = top(shape.triangles[i]);
    }
    std::vector<int> number(points_.size(), -1);
    pane_of_.resize(points_.size());
    for (std::size_t i = 0; i < points_.size(); ++i) {
        int& mine = number[static_cast<std::size_t>(top(shape.first[i]))];
        if (mine < 0) {
            mine = static_cast<int>(panes_.size());
            panes_.emplace_back();
        }
        pane_of_[i] = mine;
        panes_[static_cast<std::size_t>(mine)].corners.push_back(static_cast<int>(i));
    }
    // The foremost that goes right across the car is the windscreen.
    Pane* screen = nullptr;
    for (std::size_t k = 0; k < panes_.size(); ++k) {
        Pane& pane = panes_[k];
        Vec3 facing;
        double left = 0.0, right = 0.0;
        for (const int corner : pane.corners) {
            const std::size_t i = static_cast<std::size_t>(corner);
            pane.middle += points_[i] * (1.0 / static_cast<double>(pane.corners.size()));
            facing += to_vec(shape.normals[i]);
            left = std::min(left, points_[i].x);
            right = std::max(right, points_[i].x);
        }
        facing = facing.normalized();
        pane.right = Vec3{0.0, 1.0, 0.0}.cross(facing).normalized();
        if (pane.right.length() < 0.5) {
            pane.right = {1.0, 0.0, 0.0};
        }
        pane.up = facing.cross(pane.right).normalized();
        pane.holds = kWindowHolds * (0.7 + 0.6 * dice(seed * 31u + static_cast<std::uint32_t>(k) * 977u));
        if (left < -0.35 && right > 0.35 && pane.middle.z < 0.0 && (!screen || pane.middle.z < screen->middle.z)) {
            screen = &pane;
        }
    }
    if (screen) {
        screen->screen = true;
        screen->holds *= kScreenHolds / kWindowHolds;
    }
}

std::vector<int> Glazing::hit(const Impact& impact) {
    std::vector<int> changed;
    if (impact.damage < kFaintest) {
        return changed;
    }
    for (std::size_t k = 0; k < panes_.size(); ++k) {
        Pane& pane = panes_[k];
        if (pane.state == State::Gone) {
            continue;
        }
        double nearest = std::numeric_limits<double>::infinity();
        Vec3 at;
        for (const int corner : pane.corners) {
            const Vec3& point = points_[static_cast<std::size_t>(corner)];
            const double away = (point - impact.point).length();
            if (away < nearest) {
                nearest = away;
                at = point;
            }
        }
        pane.strain += impact.damage * std::clamp(1.0 - (nearest - kCloseBy) / kReach, 0.0, 1.0);
        const State before = pane.state;
        if (pane.strain >= pane.holds) {
            pane.state = State::Gone;
        } else if (pane.screen && pane.strain >= kScreenCracks && pane.state == State::Whole) {
            pane.state = State::Cracked;
            pane.crack_at = at + (pane.middle - at) * 0.3;
        }
        if (pane.state != before) {
            changed.push_back(static_cast<int>(k));
        }
    }
    return changed;
}

int Glazing::nearest(const Vec3& point) const {
    int found = -1;
    double away = std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < panes_.size(); ++k) {
        const double here = (panes_[k].middle - point).length();
        if (!panes_[k].screen && here < away) {
            away = here;
            found = static_cast<int>(k);
        }
    }
    return found;
}

std::vector<int> Glazing::smash() {
    std::vector<int> changed;
    for (std::size_t k = 0; k < panes_.size(); ++k) {
        if (panes_[k].state != State::Gone) {
            panes_[k].state = State::Gone;
            changed.push_back(static_cast<int>(k));
        }
    }
    return changed;
}

void Glazing::repair() {
    for (Pane& pane : panes_) {
        pane.state = State::Whole;
        pane.strain = 0.0;
    }
}

double Glazing::cracked(int pane) const {
    const Pane& it = panes_[static_cast<std::size_t>(pane)];
    if (it.state != State::Cracked) {
        return 0.0;
    }
    return std::clamp(0.35 + 0.65 * (it.strain - kScreenCracks) / std::max(it.holds - kScreenCracks, 1.0), 0.0, 1.0);
}

std::array<double, 2> Glazing::from_crack(std::size_t corner) const {
    const Pane& it = panes_[static_cast<std::size_t>(pane_of_[corner])];
    const Vec3 off = points_[corner] - it.crack_at;
    return {off.dot(it.right), off.dot(it.up)};
}

}  // namespace dh::port
