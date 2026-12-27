// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/own_track.hpp"

#include <algorithm>
#include <cmath>

#include "dh/port/road.hpp"
#include "dh/port/session.hpp"

namespace dh::port {
namespace {

constexpr double kRoomInside = 10.0;    // m from a bend's middle to the edge of the track, at least
constexpr double kApart = 14.0;         // m between the edges of two stretches: walls, banks, lights and the stand go there
constexpr double kStraightEnough = 1.0;  // degrees; less is no bend at all
constexpr double kDoublesBack = 160.0;   // degrees
constexpr double kStartStraight = 60.0;  // m
constexpr double kStartShare = 0.6;      // of that straight's behind the line, for the grid
constexpr double kShortest = 300.0, kLongest = 2600.0;  // m
constexpr double kLineStep = 3.0;        // m
constexpr std::size_t kMostUndo = 200;
constexpr std::size_t kMostSpots = 3;

struct Way {
    double x, z;
    double dot(const Way& o) const { return x * o.x + z * o.z; }
    double cross(const Way& o) const { return x * o.z - z * o.x; }  // + = o is to the right on the map
};

double apart(const MapPoint& a, const MapPoint& b) { return std::hypot(b.x - a.x, b.z - a.z); }
Way way(const MapPoint& a, const MapPoint& b) {
    const double length = std::max(apart(a, b), 1e-9);
    return {(b.x - a.x) / length, (b.z - a.z) / length};
}
MapPoint on(const MapPoint& from, const Way& along, double by) { return {from.x + along.x * by, from.z + along.z * by}; }
MapPoint place(const OwnTrack::Corner& c) { return {static_cast<double>(c.x), static_cast<double>(c.z)}; }

std::string metres(double value) { return std::to_string(static_cast<int>(std::lround(value))) + " m"; }

}  // namespace

void OwnTrack::tidy() {
    name = clean_name(name.empty() ? "My track" : name);
    width = std::clamp(width, kLeastWidth, kMostWidth);
    banking = std::clamp(banking, 0, kMostBanking);
    scenery = std::clamp(scenery, 0, kSceneries - 1);
    if (corners.size() > static_cast<std::size_t>(kMostCorners)) {
        corners.resize(kMostCorners);
    }
    for (Corner& it : corners) {
        it.x = std::clamp(it.x, -kReach, kReach);
        it.z = std::clamp(it.z, -kReach, kReach);
        it.radius = std::clamp(it.radius, kLeastRadius, kMostRadius);
    }
    if (start < 0 || start > static_cast<int>(corners.size())) {
        start = 0;
    }
}

OwnTrack OwnTrack::fresh(const std::string& name) {
    return {name, 18, 5, 0, 0, {{100, 110, 45}, {100, -110, 45}, {-100, -110, 45}, {-100, 110, 45}}};
}

const std::vector<OwnTrack>& OwnTrack::examples() {
    static const std::vector<OwnTrack> all = {
        {"Lucky Horseshoe", 20, 6, 0, 1, {{165, 150, 42}, {165, -150, 55}, {-165, -150, 55}, {-165, 150, 42}, {-75, 150, 42}, {-75, -40, 40}, {75, -40, 40}, {75, 150, 42}}},
        {"Rattlesnake", 18, 4, 1, 1, {{170, 160, 40}, {170, -165, 45}, {75, -165, 38}, {60, -50, 36}, {-20, -50, 36}, {-45, -165, 38}, {-170, -150, 42}, {-165, -20, 40}, {-60, 45, 40}, {-150, 160, 38}}},
        {"Timberline", 18, 7, 2, 1, {{150, 120, 40}, {150, -130, 60}, {20, -175, 45}, {-50, -70, 40}, {-175, -80, 40}, {-150, 110, 50}, {-30, 60, 45}, {40, 165, 40}}},
    };
    return all;
}

TrackLook look_over(const OwnTrack& track) {
    TrackLook it;
    const int all = static_cast<int>(track.corners.size());
    it.narrow = std::max<double>(OwnTrack::kLeastRadius, track.width * 0.5 + kRoomInside);
    it.radii.assign(static_cast<std::size_t>(all), 0.0);
    const auto trouble = [&it](const std::string& text, std::vector<int> corners = {}) { it.troubles.push_back({text, std::move(corners), false, {}}); };
    for (const OwnTrack::Corner& each : track.corners) {
        it.into.push_back(place(each));
        it.out.push_back(place(each));
    }
    if (all < OwnTrack::kLeastCorners) {
        trouble("A track takes at least three corners.");
        return it;
    }
    const auto at = [&](int i) { return place(track.corners[static_cast<std::size_t>((i % all + all) % all)]); };

    // Those that bend it. One that lies on a straight line, or on top of the next, doesn't.
    std::vector<int> bends;
    std::vector<double> turned;  // radians, + = to the right on the map
    for (int i = 0; i < all; ++i) {
        int before = i - 1;
        while (before > i - all && apart(at(before), at(i)) < 0.5) {
            --before;
        }
        if (apart(at(i), at(i + 1)) < 0.5) {
            trouble("Corners " + std::to_string(i + 1) + " and " + std::to_string((i + 1) % all + 1) + " are on top of each other.", {i, (i + 1) % all});
            continue;
        }
        const Way in = way(at(before), at(i)), out = way(at(i), at(i + 1));
        const double turn = std::atan2(in.cross(out), in.dot(out));
        if (std::abs(turn) < kStraightEnough * kPi / 180.0) {
            continue;
        }
        if (std::abs(turn) > kDoublesBack * kPi / 180.0) {
            trouble("Corner " + std::to_string(i + 1) + " doubles back on itself: open it up.", {i});
        }
        bends.push_back(i);
        turned.push_back(std::clamp(turn, -kDoublesBack * kPi / 180.0, kDoublesBack * kPi / 180.0));
    }
    const int n = static_cast<int>(bends.size());
    if (n < OwnTrack::kLeastCorners) {
        trouble("It doesn't go round anything yet: pull its corners apart.");
        for (int i = 0; i < all; ++i) {
            it.line.push_back(at(i));
        }
        return it;
    }
    const auto next = [n](int k) { return static_cast<std::size_t>((k + 1) % n); };
    const auto corner = [&](int k) { return place(track.corners[static_cast<std::size_t>(bends[static_cast<std::size_t>(k % n)])]); };

    // From one to the next, past those that don't.
    for (int k = 0; k < n; ++k) {
        const Way in = way(corner(k + n - 1), corner(k)), out = way(corner(k), corner(k + 1));
        turned[static_cast<std::size_t>(k)] = std::clamp(std::atan2(in.cross(out), in.dot(out)), -kDoublesBack * kPi / 180.0, kDoublesBack * kPi / 180.0);
    }

    // Each as round as was asked, or as there's room for between its neighbours.
    std::vector<double> wanted, share(bends.size(), 1.0), length(bends.size());
    for (std::size_t k = 0; k < bends.size(); ++k) {
        wanted.push_back(std::max<double>(track.corners[static_cast<std::size_t>(bends[k])].radius, it.narrow) * std::tan(std::abs(turned[k]) * 0.5));
    }
    for (int k = 0; k < n; ++k) {
        const auto one = static_cast<std::size_t>(k);
        const double have = length[one] = apart(corner(k), corner(k + 1)), need = wanted[one] + wanted[next(k)];
        if (need > have) {
            share[one] = std::min(share[one], have / need);
            share[next(k)] = std::min(share[next(k)], have / need);
        }
    }
    std::vector<double> cut(bends.size());
    for (int k = 0; k < n; ++k) {
        const auto one = static_cast<std::size_t>(k);
        const int which = bends[one];
        const double radius = std::floor(std::max<double>(track.corners[static_cast<std::size_t>(which)].radius, it.narrow) * share[one] * 10.0) / 10.0;
        it.radii[static_cast<std::size_t>(which)] = radius;
        cut[one] = radius * std::tan(std::abs(turned[one]) * 0.5);
        if (radius < it.narrow - 0.11) {
            trouble("Corner " + std::to_string(which + 1) + " has no room: its bend would be " + metres(radius) + ", and this wide it takes " + metres(it.narrow) + ". Move its neighbours away.", {which});
        }
    }

    // Down the middle, in the order it was drawn.
    std::vector<double> after(bends.size());  // m along where each bend is over
    for (int k = 0; k < n; ++k) {
        const auto one = static_cast<std::size_t>(k);
        const auto which = static_cast<std::size_t>(bends[one]);
        const Way in = way(corner(k + n - 1), corner(k)), out = way(corner(k), corner(k + 1));
        const MapPoint from = it.into[which] = on(corner(k), in, -cut[one]);
        it.out[which] = on(corner(k), out, cut[one]);
        const double side = turned[one] > 0.0 ? 1.0 : -1.0, radius = it.radii[which];
        const MapPoint middle = on(from, {-in.z * side, in.x * side}, radius);
        const double arc = std::abs(turned[one]) * radius;
        const int steps = std::max(1, static_cast<int>(std::ceil(arc / kLineStep)));
        for (int s = 0; s <= steps; ++s) {
            const double angle = turned[one] * s / steps, c = std::cos(angle), sn = std::sin(angle);
            const double ox = from.x - middle.x, oz = from.z - middle.z;
            it.line.push_back({middle.x + ox * c - oz * sn, middle.z + ox * sn + oz * c});
        }
        const double straight = std::max(length[one] - cut[one] - cut[next(k)], 0.0);
        const int parts = static_cast<int>(straight / kLineStep);
        for (int s = 1; s < parts; ++s) {
            it.line.push_back(on(it.out[which], out, straight * s / parts));
        }
        it.lap += arc + straight;
        after[one] = straight;
    }

    // Anticlockwise, whichever way it was drawn.
    double area = 0.0;
    for (int k = 0; k < n; ++k) {
        area += corner(k).x * corner(k + 1).z - corner(k + 1).x * corner(k).z;
    }
    it.turned_round = area > 0.0;

    // The straight with the line.
    int first = 0;
    if (track.start > 0) {
        for (int k = 0; k < n; ++k) {
            first = bends[static_cast<std::size_t>(k)] <= track.start - 1 ? k : first;
        }
        first = bends.front() > track.start - 1 ? n - 1 : first;
    } else {
        first = static_cast<int>(std::max_element(after.begin(), after.end(), [](double a, double b) { return a < b - 0.01; }) - after.begin());
    }
    const auto start = static_cast<std::size_t>(first);
    it.straight = bends[start];
    const Way out = way(corner(first), corner(first + 1));
    it.ahead = it.turned_round ? MapPoint{-out.x, -out.z} : MapPoint{out.x, out.z};
    it.line_at = on(it.out[static_cast<std::size_t>(it.straight)], out, after[start] * (it.turned_round ? 1.0 - kStartShare : kStartShare));
    if (after[start] < kStartStraight - 0.05) {
        const int one = it.straight, other = bends[next(first)];
        trouble("The start needs a straight of " + metres(kStartStraight) + ", and the one after corner " + std::to_string(one + 1) + " is only " + metres(after[start]) + ".", {one, other});
    }
    if (it.lap < kShortest || it.lap > kLongest) {
        trouble("A lap of " + metres(it.lap) + (it.lap < kShortest ? " is too short: it takes " + metres(kShortest) + "." : " is too long: " + metres(kLongest) + " is the most."));
    }

    // Nowhere may it come near itself. Closer along the lap than this it's the same bend.
    const double room = track.width + kApart;
    const double same = 2.0 * it.narrow * std::asin(std::min(room / (2.0 * it.narrow), 1.0)) + 4.0 * kLineStep;
    std::vector<double> along{0.0};
    for (std::size_t i = 1; i < it.line.size(); ++i) {
        along.push_back(along.back() + apart(it.line[i - 1], it.line[i]));
    }
    std::vector<MapPoint> met;
    for (std::size_t i = 0; i < it.line.size() && met.size() < kMostSpots; ++i) {
        for (std::size_t j = i + 1; j < it.line.size(); ++j) {
            const double gap = apart(it.line[i], it.line[j]);
            if (gap >= room) {
                j += static_cast<std::size_t>((gap - room) / (kLineStep * 1.5));
                continue;
            }
            const double between = along[j] - along[i];
            if (std::min(between, it.lap - between) < same) {
                continue;
            }
            const MapPoint spot{(it.line[i].x + it.line[j].x) * 0.5, (it.line[i].z + it.line[j].z) * 0.5};
            if (std::none_of(met.begin(), met.end(), [&](const MapPoint& known) { return apart(known, spot) < 60.0; })) {
                met.push_back(spot);
                it.troubles.push_back({"It comes too near itself where the ring is: leave " + metres(kApart) + " between the edges.", {}, true, spot});
            }
            break;
        }
    }
    return it;
}

std::shared_ptr<const Road> build_road(const OwnTrack& track) {
    const TrackLook look = look_over(track);
    if (!look.good()) {
        return nullptr;
    }
    // In the order they're driven, from the one at the end of the first straight.
    std::vector<int> bends;
    for (int i = 0; i < static_cast<int>(look.radii.size()); ++i) {
        if (look.radii[static_cast<std::size_t>(i)] > 0.0) {
            bends.push_back(i);
        }
    }
    const auto first = std::find(bends.begin(), bends.end(), look.straight) + 1;
    std::rotate(bends.begin(), first == bends.end() ? bends.begin() : first, bends.end());
    if (look.turned_round) {
        // That's the one before it, going the other way.
        std::reverse(bends.begin(), bends.end());
    }
    // Turned until they set off along -z, like everywhere else, and put in the middle.
    const double c = -look.ahead.z, s = -look.ahead.x;
    const auto turn = [c, s](const MapPoint& p) { return MapPoint{p.x * c - p.z * s, p.x * s + p.z * c}; };
    MapPoint least{1e9, 1e9}, most{-1e9, -1e9};
    for (const MapPoint& each : look.line) {
        const MapPoint p = turn(each);
        least = {std::min(least.x, p.x), std::min(least.z, p.z)};
        most = {std::max(most.x, p.x), std::max(most.z, p.z)};
    }
    const MapPoint middle{(least.x + most.x) * 0.5, (least.z + most.z) * 0.5};
    const auto set = [&](const MapPoint& p) {
        const MapPoint there = turn(p);
        return MapPoint{there.x - middle.x, there.z - middle.z};
    };
    std::vector<Road::Corner> corners;
    for (const int each : bends) {
        const MapPoint p = set(place(track.corners[static_cast<std::size_t>(each)]));
        corners.push_back({p.x, p.z, look.radii[static_cast<std::size_t>(each)]});
    }
    const MapPoint line = set(look.line_at);
    return Road::make(corners, {line.x, 0.0, line.z}, track.width, track.banking, track.scenery);
}

// --- Drawing it ----------------------------------------------------------------------

TrackDrawing::TrackDrawing(const OwnTrack& track) : track_(track) {
    track_.tidy();
    changed();
}

void TrackDrawing::remember(const std::string& kind) {
    const bool same = !kind.empty() && kind == last_ && !before_.empty();
    last_ = kind;
    if (same) {
        return;
    }
    before_.push_back(track_);
    if (before_.size() > kMostUndo) {
        before_.erase(before_.begin());
    }
    after_.clear();
}

bool TrackDrawing::undo() {
    if (before_.empty()) {
        return false;
    }
    after_.push_back(track_);
    track_ = before_.back();
    before_.pop_back();
    last_.clear();
    changed();
    return true;
}

bool TrackDrawing::redo() {
    if (after_.empty()) {
        return false;
    }
    before_.push_back(track_);
    track_ = after_.back();
    after_.pop_back();
    last_.clear();
    changed();
    return true;
}

void TrackDrawing::take_back() {
    if (!before_.empty()) {
        track_ = before_.back();
        before_.pop_back();
        last_.clear();
        changed();
    }
}

void TrackDrawing::move(int corner, double x, double z) {
    if (corner < 0 || corner >= static_cast<int>(track_.corners.size())) {
        return;
    }
    OwnTrack::Corner& it = track_.corners[static_cast<std::size_t>(corner)];
    const double most = OwnTrack::kReach;
    it.x = static_cast<int>(std::lround(std::clamp(x, -most, most)));
    it.z = static_cast<int>(std::lround(std::clamp(z, -most, most)));
    changed();
}

int TrackDrawing::side_near(double x, double z) const {
    int best = 0;
    double least = 1e18;
    const int n = static_cast<int>(track_.corners.size());
    for (int i = 0; i < n; ++i) {
        const MapPoint a = place(track_.corners[static_cast<std::size_t>(i)]), b = place(track_.corners[static_cast<std::size_t>((i + 1) % n)]);
        const double dx = b.x - a.x, dz = b.z - a.z, square = dx * dx + dz * dz;
        const double t = square > 0.0 ? std::clamp(((x - a.x) * dx + (z - a.z) * dz) / square, 0.0, 1.0) : 0.0;
        const double off = std::hypot(a.x + dx * t - x, a.z + dz * t - z);
        if (off < least) {
            least = off;
            best = i;
        }
    }
    return best;
}

int TrackDrawing::corner_near(double x, double z, double reach) const {
    int best = -1;
    for (std::size_t i = 0; i < track_.corners.size(); ++i) {
        const double off = apart(place(track_.corners[i]), {x, z});
        if (off < reach) {
            reach = off;
            best = static_cast<int>(i);
        }
    }
    return best;
}

int TrackDrawing::add(double x, double z) {
    if (static_cast<int>(track_.corners.size()) >= OwnTrack::kMostCorners) {
        return -1;
    }
    const int at = side_near(x, z) + 1;
    track_.corners.insert(track_.corners.begin() + at, OwnTrack::Corner{});
    renumber(at, 1);
    move(at, x, z);
    return at;
}

bool TrackDrawing::remove(int corner) {
    if (corner < 0 || corner >= static_cast<int>(track_.corners.size()) || static_cast<int>(track_.corners.size()) <= OwnTrack::kLeastCorners) {
        return false;
    }
    track_.corners.erase(track_.corners.begin() + corner);
    renumber(corner, -1);
    changed();
    return true;
}

// The straight with the line goes by its corner's number: that follows it. `at` is the place, from 0.
void TrackDrawing::renumber(int at, int by) {
    if (track_.start > at + (by < 0 ? 1 : 0)) {
        track_.start += by;
    } else if (by < 0 && track_.start == at + 1) {
        track_.start = 0;
    }
}

void TrackDrawing::widen_bend(int corner, int by) {
    if (corner < 0 || corner >= static_cast<int>(track_.corners.size())) {
        return;
    }
    const auto it = static_cast<std::size_t>(corner);
    const double now = look_.radii[it] > 0.0 ? look_.radii[it] : track_.corners[it].radius;
    track_.corners[it].radius = std::clamp(static_cast<int>(std::lround(now)) + by, static_cast<int>(std::ceil(look_.narrow)), OwnTrack::kMostRadius);
    changed();
}

void TrackDrawing::start_near(double x, double z) {
    track_.start = side_near(x, z) + 1;
    changed();
}

void TrackDrawing::set(const std::string& name, int width, int banking, int scenery) {
    track_.name = name;
    track_.width = std::clamp(width, OwnTrack::kLeastWidth, OwnTrack::kMostWidth);
    track_.banking = std::clamp(banking, 0, OwnTrack::kMostBanking);
    track_.scenery = std::clamp(scenery, 0, OwnTrack::kSceneries - 1);
    changed();
}

}  // namespace dh::port
