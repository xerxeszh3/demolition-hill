// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/gear.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

#include "dh/damage/damage_model.hpp"
#include "dh/port/letters.hpp"
#include "dh/port/wreck.hpp"

namespace dh::port {
namespace {

// Where things go on each of our cars, in m.
struct GearSpots {
    struct Roof {
        double y, from, to, wide;
    } roof;
    struct Lid {
        double y, z, length, wide, rise;  // rise: per metre to the back
    } hood, trunk;  // no length: there's no flat trunk to put things on
    struct End {
        double y, z;
    } front, rear;
    struct Sides {
        double x, sill;
    } sides;
};
constexpr GearSpots kSpots[] = {
#include "gear_spots.inc"
};
static_assert(std::size(kSpots) == static_cast<std::size_t>(BodyStyle::Count));

// The room accessories are drawn for. Where there's less they come smaller.
constexpr double kRoofWide = 1.45, kRoofLong = 1.5, kHoodWide = 1.6, kHoodLong = 1.3, kTrunkWide = 1.6, kTrunkLong = 0.8, kEndWide = 1.9, kSideLong = 2.1;
constexpr double kNoDeck = 0.25, kTailgate = 0.35, kGlass = 0.5;  // m; behind a roof without a trunk
constexpr double kSmallest = 0.35, kSmallestOnTrunk = 0.75;
constexpr double kOffLid = 0.035, kOffEnd = 0.02, kUpSides = 0.3;  // m
constexpr double kWellLong = 0.42;                                 // of a wheel arch, from the axle

constexpr double kTextDeep = 0.012;   // m
constexpr double kPlainer = 0.004;    // how far a letter's outline may be off, of its height
constexpr int kRound = 20, kBallRows = 10, kPipeRound = 10;

constexpr double kMostGearShare = 1.0;    // it carries no more than it weighs itself
constexpr double kSoftUntil = 1.15;       // up to here its springs just give way
constexpr double kMostUneven = 0.15;      // as mods.cpp has it, of the wheelbase

// Out of the space a thing is drawn in into the car's.
struct Frame {
    Pose pose;
    Vec3 scale{1.0, 1.0, 1.0};
    bool left = false;  // the other way round
    bool high = false;  // on the back of the roof for want of a trunk

    Vec3 point(Vec3 p) const {
        p = {p.x * scale.x, p.y * scale.y, p.z * scale.z};
        p.x = left ? -p.x : p.x;
        return pose.to_world(p);
    }
    Vec3 normal(Vec3 n) const {
        n = Vec3{n.x / scale.x, n.y / scale.y, n.z / scale.z}.normalized();
        n.x = left ? -n.x : n.x;
        return pose.turn(n);
    }
};

Frame frame_for(const CarSetup& car, Mount mount, bool left, bool stretch) {
    const GearSpots& spots = kSpots[std::clamp(car.built_on, 0, static_cast<int>(std::size(kSpots)) - 1)];
    const BodyFit& fit = car.fit;
    Frame out;
    double wide = 1.0, tall = 1.0;  // its room, of what it's drawn for
    double least = kSmallest;
    const auto on_lid = [&](const GearSpots::Lid& lid, double drawn_wide, double drawn_long) {
        const double half = lid.length / 2.0;
        const Vec3 ahead = fit.at({0.0, lid.y - lid.rise * half, lid.z - half}), behind = fit.at({0.0, lid.y + lid.rise * half, lid.z + half});
        out.pose.back = (behind - ahead).normalized();
        out.pose.up = out.pose.back.cross(out.pose.right);
        out.pose.origin = (ahead + behind) * 0.5 + out.pose.up * kOffLid;
        wide = lid.wide * fit.wide / drawn_wide;
        tall = (behind - ahead).length() / drawn_long;
    };
    const double roof_wide = spots.roof.wide * fit.wide;
    const Vec3 roof_from = fit.at({0.0, spots.roof.y, spots.roof.from}), roof_to = fit.at({0.0, spots.roof.y, spots.roof.to});
    switch (mount) {
        case Mount::Roof:
            out.pose.origin = (roof_from + roof_to) * 0.5;
            wide = roof_wide / kRoofWide;
            tall = (roof_to.z - roof_from.z) / kRoofLong;
            break;
        case Mount::Hood: on_lid(spots.hood, kHoodWide, kHoodLong); break;
        case Mount::Trunk:
            least = kSmallestOnTrunk;
            if (spots.trunk.length > 0.0) {
                on_lid(spots.trunk, kTrunkWide, kTrunkLong);
            } else {
                out.high = true;
                out.pose.origin = roof_to + Vec3{0.0, 0.0, -0.2};
                wide = roof_wide / kTrunkWide;
            }
            break;
        case Mount::Front:
            out.pose.origin = fit.at({0.0, spots.front.y, spots.front.z}) + Vec3{0.0, 0.0, -kOffEnd};
            wide = 2.0 * fit.wide / kEndWide;
            break;
        case Mount::Rear:
            out.pose.origin = fit.at({0.0, spots.rear.y, spots.rear.z}) + Vec3{0.0, 0.0, kOffEnd};
            wide = 2.0 * fit.wide / kEndWide;
            break;
        case Mount::Sides:
            out.pose.origin = fit.at({left ? -spots.sides.x : spots.sides.x, spots.sides.sill + kUpSides, 0.0});
            out.left = left;
            tall = (car.params.wheelbase - 2.0 * kWellLong * fit.wheel) / kSideLong;
            break;
    }
    const double same = std::clamp(std::min(wide, tall), least, 1.0);
    out.scale = {same, same, same};
    if (stretch) {
        (mount == Mount::Sides ? out.scale.z : out.scale.x) = std::max(mount == Mount::Sides ? tall : wide, kSmallest);
    }
    return out;
}

// --- Shapes -------------------------------------------------------------------------

struct Lump {
    std::vector<Vec3> points, normals;
    std::vector<int> triangles;  // round to the left seen from outside

    int corner(const Vec3& point, const Vec3& normal) {
        points.push_back(point);
        normals.push_back(normal);
        return static_cast<int>(points.size()) - 1;
    }
    void tri(int a, int b, int c) { triangles.insert(triangles.end(), {a, b, c}); }
    // Either way round: `out` says which is outside.
    void quad(int a, int b, int c, int d, const Vec3& out) {
        const auto at = [&](int i) { return points[static_cast<std::size_t>(i)]; };
        if ((at(c) - at(a)).cross(at(d) - at(b)).dot(out) < 0.0) {
            std::swap(b, d);
        }
        tri(a, b, c);
        tri(a, c, d);
    }
};

// With its edges taken off, or it looks like cardboard.
Lump box(const Vec3& size) {
    Lump out;
    const Vec3 half = size * 0.5;
    const double off = std::min(0.2 * std::min({size.x, size.y, size.z}), 0.012);
    int at[8][3];
    const auto sign = [](int corner, int axis) { return corner >> axis & 1 ? 1.0 : -1.0; };
    for (int corner = 0; corner < 8; ++corner) {
        for (int face = 0; face < 3; ++face) {
            const Vec3 way{sign(corner, 0), sign(corner, 1), sign(corner, 2)};
            const Vec3 normal{face == 0 ? way.x : 0.0, face == 1 ? way.y : 0.0, face == 2 ? way.z : 0.0};
            const Vec3 in{face == 0 ? half.x : half.x - off, face == 1 ? half.y : half.y - off, face == 2 ? half.z : half.z - off};
            at[corner][face] = out.corner({way.x * in.x, way.y * in.y, way.z * in.z}, normal);
        }
    }
    for (int face = 0; face < 3; ++face) {
        const int u = 1 << (face + 1) % 3, v = 1 << (face + 2) % 3, up = 1 << face;
        for (const int side : {0, up}) {
            out.quad(at[side][face], at[side | u][face], at[side | u | v][face], at[side | v][face], out.normals[static_cast<std::size_t>(at[side][face])]);
        }
        // The edges along this way.
        for (const int edge : {0, u, v, u | v}) {
            const int a = (face + 1) % 3, b = (face + 2) % 3;
            const Vec3 way = out.normals[static_cast<std::size_t>(at[edge][a])] + out.normals[static_cast<std::size_t>(at[edge][b])];
            out.quad(at[edge][a], at[edge | up][a], at[edge | up][b], at[edge][b], way);
        }
    }
    for (int corner = 0; corner < 8; ++corner) {
        const bool odd = (((corner & 1) + (corner >> 1 & 1) + (corner >> 2 & 1)) & 1) != 0;
        out.tri(at[corner][0], at[corner][odd ? 1 : 2], at[corner][odd ? 2 : 1]);
    }
    return out;
}

Lump ball(const Vec3& size) {
    Lump out;
    const Vec3 half = size * 0.5;
    for (int row = 0; row <= kBallRows; ++row) {
        const double up = kPi * row / kBallRows;
        for (int i = 0; i <= kRound; ++i) {
            const double round = 2.0 * kPi * i / kRound;
            const Vec3 n{std::sin(up) * std::cos(round), std::cos(up), std::sin(up) * std::sin(round)};
            out.corner({n.x * half.x, n.y * half.y, n.z * half.z}, Vec3{n.x / half.x, n.y / half.y, n.z / half.z}.normalized());
        }
    }
    for (int row = 0; row < kBallRows; ++row) {
        for (int i = 0; i < kRound; ++i) {
            const int a = row * (kRound + 1) + i, b = a + kRound + 1;
            if (row > 0) {
                out.tri(a, a + 1, b + 1);
            }
            if (row < kBallRows - 1) {
                out.tri(a, b + 1, b);
            }
        }
    }
    return out;
}

Lump cylinder(double radius, double top, double height) {
    Lump out;
    const double half = height * 0.5;
    const double lean = (radius - top) / height;
    for (int i = 0; i <= kRound; ++i) {
        const double round = 2.0 * kPi * i / kRound, x = std::cos(round), z = std::sin(round);
        const Vec3 n = Vec3{x, lean, z}.normalized();
        out.corner({x * radius, -half, z * radius}, n);
        out.corner({x * top, half, z * top}, n);
    }
    for (int i = 0; i < kRound; ++i) {
        const int a = i * 2;
        out.tri(a, a + 1, a + 3);
        out.tri(a, a + 3, a + 2);
    }
    for (const double end : {-1.0, 1.0}) {
        const double r = end < 0.0 ? radius : top;
        if (r < 1e-6) {
            continue;
        }
        const int middle = out.corner({0.0, end * half, 0.0}, {0.0, end, 0.0});
        for (int i = 0; i <= kRound; ++i) {
            const double round = 2.0 * kPi * i / kRound;
            const int at = out.corner({std::cos(round) * r, end * half, std::sin(round) * r}, {0.0, end, 0.0});
            if (i > 0) {
                end < 0.0 ? out.tri(middle, at - 1, at) : out.tri(middle, at, at - 1);
            }
        }
    }
    return out;
}

Lump pipe(const std::vector<Vec3>& points, double radius) {
    Lump out;
    const std::size_t count = points.size();
    const auto along = [&](std::size_t i) { return (points[i + 1] - points[i]).normalized(); };
    const Vec3 first = along(0);
    Vec3 side = first.cross(std::abs(first.y) < 0.9 ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0}).normalized();
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3 before = along(i == 0 ? 0 : i - 1), after = along(i + 1 == count ? i - 1 : i);
        Vec3 way = (before + after).normalized();
        way = way.length() < 0.5 ? after : way;  // straight back on itself
        // The ring lies on the mitre, seen from the pipe before it.
        side = (side - before * side.dot(before)).normalized();
        const Vec3 other = before.cross(side);
        const double lean = std::max(before.dot(way), 0.5);
        for (int k = 0; k <= kPipeRound; ++k) {
            const double round = 2.0 * kPi * k / kPipeRound;
            const Vec3 n = side * std::cos(round) + other * std::sin(round);
            out.corner(points[i] + (n - before * (n.dot(way) / lean)) * radius, (n - way * n.dot(way)).normalized());
        }
        if (i > 0) {
            for (int k = 0; k < kPipeRound; ++k) {
                const int b = static_cast<int>(i) * (kPipeRound + 1) + k, a = b - kPipeRound - 1;
                out.tri(a, a + 1, b + 1);
                out.tri(a, b + 1, b);
            }
        }
        // Turned the way the pipe turns.
        const Vec3 turn = before.cross(after);
        if (turn.length() > 1e-9) {
            side = side.rotated(turn.normalized(), std::atan2(turn.length(), before.dot(after)));
        }
    }
    return out;
}

// Which corners matter, of a loop.
std::vector<Flat> plainer(const std::vector<Flat>& loop, double off) {
    std::vector<Flat> out = loop;
    for (bool again = true; again && out.size() > 3;) {
        again = false;
        for (std::size_t i = 0; i < out.size() && out.size() > 3; ++i) {
            const Flat &a = out[(i + out.size() - 1) % out.size()], &b = out[i], &c = out[(i + 1) % out.size()];
            const double dx = c.x - a.x, dy = c.y - a.y, length = std::hypot(dx, dy);
            if (length < 1e-9 || std::abs((b.x - a.x) * dy - (b.y - a.y) * dx) / length < off) {
                out.erase(out.begin() + static_cast<std::ptrdiff_t>(i));
                again = true;  // and leave the next one alone this time round
            }
        }
    }
    return out;
}

int winding(const std::vector<std::vector<Flat>>& loops, const Flat& at) {
    int round = 0;
    for (const auto& loop : loops) {
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Flat &a = loop[i], &b = loop[(i + 1) % loop.size()];
            if ((a.y <= at.y) != (b.y <= at.y) && a.x + (at.y - a.y) / (b.y - a.y) * (b.x - a.x) > at.x) {
                round += b.y > a.y ? 1 : -1;
            }
        }
    }
    return round;
}

// Flat things: what's inside the loops, so thick, about the plane of x and y.
Lump slab(const std::vector<std::vector<Flat>>& loops, double thick) {
    Lump out;
    std::vector<double> levels;
    for (const auto& loop : loops) {
        for (const Flat& p : loop) {
            levels.push_back(p.y);
        }
    }
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end(), [](double a, double b) { return b - a < 1e-7; }), levels.end());
    struct Crossing {
        double low, high;  // x
        int way;
    };
    const double half = thick * 0.5;
    for (std::size_t i = 0; i + 1 < levels.size(); ++i) {
        const double low = levels[i], high = levels[i + 1], middle = (low + high) * 0.5;
        std::vector<Crossing> across;
        for (const auto& loop : loops) {
            for (std::size_t k = 0; k < loop.size(); ++k) {
                const Flat &a = loop[k], &b = loop[(k + 1) % loop.size()];
                if ((a.y <= middle) != (b.y <= middle)) {
                    const double per = (b.x - a.x) / (b.y - a.y);
                    across.push_back({a.x + (low - a.y) * per, a.x + (high - a.y) * per, b.y > a.y ? 1 : -1});
                }
            }
        }
        std::sort(across.begin(), across.end(), [](const Crossing& a, const Crossing& b) { return a.low + a.high < b.low + b.high; });
        int round = 0;
        std::size_t from = 0;
        for (std::size_t k = 0; k < across.size(); ++k) {
            const int before = round;
            round += across[k].way;
            if (before == 0) {
                from = k;
            } else if (round == 0) {
                for (const double face : {1.0, -1.0}) {
                    const Vec3 n{0.0, 0.0, face};
                    const int a = out.corner({across[from].low, low, face * half}, n), b = out.corner({across[k].low, low, face * half}, n);
                    const int c = out.corner({across[k].high, high, face * half}, n), d = out.corner({across[from].high, high, face * half}, n);
                    if (face > 0.0) {
                        out.tri(a, b, c);
                        out.tri(a, c, d);
                    } else {
                        out.tri(a, c, b);
                        out.tri(a, d, c);
                    }
                }
            }
        }
    }
    for (const auto& loop : loops) {
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Flat &a = loop[i], &b = loop[(i + 1) % loop.size()];
            const double length = std::hypot(b.x - a.x, b.y - a.y);
            if (length < 1e-7) {
                continue;
            }
            Vec3 n{(b.y - a.y) / length, (a.x - b.x) / length, 0.0};
            const Flat middle{(a.x + b.x) * 0.5, (a.y + b.y) * 0.5};
            const double by = length * 0.01;
            const bool here = winding(loops, {middle.x + n.x * by, middle.y + n.y * by}) != 0, there = winding(loops, {middle.x - n.x * by, middle.y - n.y * by}) != 0;
            if (here == there) {
                continue;
            }
            n = here ? -n : n;
            const int p = out.corner({a.x, a.y, -half}, n), q = out.corner({b.x, b.y, -half}, n), r = out.corner({b.x, b.y, half}, n), s = out.corner({a.x, a.y, half}, n);
            out.quad(p, q, r, s, n);
        }
    }
    return out;
}

Lump plate(const std::vector<Vec3>& points, double thick) {
    Vec3 n, middle;
    for (std::size_t i = 0; i < points.size(); ++i) {
        n += (points[i] - points[0]).cross(points[(i + 1) % points.size()] - points[0]);
        middle += points[i] * (1.0 / static_cast<double>(points.size()));
    }
    n = n.normalized();
    if (n.length() < 0.5) {
        return {};
    }
    Vec3 u;
    for (std::size_t i = 1; i < points.size() && u.length() < 0.5; ++i) {
        u = points[i] - points[0];
        u = (u - n * n.dot(u)).normalized();
    }
    const Vec3 v = n.cross(u);
    std::vector<Flat> loop;
    for (const Vec3& p : points) {
        loop.push_back({(p - middle).dot(u), (p - middle).dot(v)});
    }
    Lump out = slab({loop}, thick);
    for (Vec3& p : out.points) {
        p = middle + u * p.x + v * p.y + n * p.z;
    }
    for (Vec3& p : out.normals) {
        p = u * p.x + v * p.y + n * p.z;
    }
    return out;
}

Lump text(std::string say, double height, int racing_number) {
    if (const std::size_t at = say.find("{number}"); at != std::string::npos) {
        say.replace(at, 8, std::to_string(racing_number));
    }
    double wide = 0.0;
    for (const char each : say) {
        wide += letter(0, each).wide;
    }
    std::vector<std::vector<Flat>> loops;
    double x = -wide * 0.5;
    for (const char each : say) {
        const Letter& it = letter(0, each);
        for (const auto& loop : it.loops) {
            auto& mine = loops.emplace_back(plainer(loop, kPlainer));
            for (Flat& p : mine) {
                p = {(p.x + x) * height, (p.y - 0.5) * height};
            }
        }
        x += it.wide;
    }
    // One by one, or the heights of all their corners cut up every letter.
    Lump out;
    std::size_t from = 0;
    for (const char each : say) {
        const std::size_t count = letter(0, each).loops.size();
        const Lump one = slab({loops.begin() + static_cast<std::ptrdiff_t>(from), loops.begin() + static_cast<std::ptrdiff_t>(from + count)}, kTextDeep);
        const int base = static_cast<int>(out.points.size());
        out.points.insert(out.points.end(), one.points.begin(), one.points.end());
        out.normals.insert(out.normals.end(), one.normals.begin(), one.normals.end());
        for (const int corner : one.triangles) {
            out.triangles.push_back(base + corner);
        }
        from += count;
    }
    return out;
}

Lump made(const GearPart& part, int racing_number) {
    switch (part.is) {
        case GearPart::Is::Box: return box(part.size);
        case GearPart::Is::Ball: return ball(part.size);
        case GearPart::Is::Cylinder: return cylinder(part.radius, part.top < 0.0 ? part.radius : part.top, part.height);
        case GearPart::Is::Pipe: return pipe(part.points, part.radius);
        case GearPart::Is::Plate: return plate(part.points, part.thick);
        case GearPart::Is::Text: return text(part.say, part.height, racing_number);
    }
    return {};
}

Vec3 turned(const Vec3& p, const Vec3& turn) { return p.rotated({0.0, 0.0, 1.0}, turn.z).rotated({1.0, 0.0, 0.0}, turn.x).rotated({0.0, 1.0, 0.0}, turn.y); }

const char* const kMountNames[] = {"Roof", "Hood", "Trunk", "Front", "Rear", "Sides"};

}  // namespace

CarTop top_of(const CarSetup& car) {
    if (car.indestructible) {
        // The truck: only its boxes are known.
        const double top = car.lower.center.y + car.lower.size.y * 0.5, from = car.cabin.center.z - car.cabin.size.z * 0.5, to = from + car.cabin.size.z;
        const double half = car.lower.size.z * 0.5;
        return {top, -half + kTailgate, from - kGlass, car.cabin.center.y + car.cabin.size.y * 0.5, from, to, car.cabin.size.x, top, to + 0.1, half - kTailgate};
    }
    const GearSpots& spots = kSpots[std::clamp(car.built_on, 0, static_cast<int>(std::size(kSpots)) - 1)];
    const auto at = [&car](double y, double z) { return car.fit.at({0.0, y, z}); };
    const double hood = spots.hood.length * 0.5, end = kLowerBox.size.z * 0.5 - kTailgate;
    const Vec3 hood_from = at(spots.hood.y, spots.hood.z - hood), hood_to = at(spots.hood.y, spots.hood.z + hood);
    const Vec3 roof_from = at(spots.roof.y, spots.roof.from), roof_to = at(spots.roof.y, spots.roof.to);
    const Vec3 deck = spots.trunk.length > 0.0 ? at(spots.trunk.y, spots.trunk.z - spots.trunk.length * 0.5) : at(kNoDeck, std::min(spots.roof.to + kGlass, end));
    return {hood_from.y, hood_from.z, hood_to.z, roof_from.y, roof_from.z, roof_to.z, spots.roof.wide * car.fit.wide, deck.y, deck.z, std::max(at(deck.y, end).z, deck.z)};
}

const char* mount_name(Mount mount) { return kMountNames[static_cast<std::size_t>(mount)]; }

std::size_t GearShape::corners() const {
    std::size_t all = 0;
    for (const GearSkin& skin : skins) {
        all += skin.points.size();
    }
    return all;
}

std::string effect_of(const Gear& it) {
    std::string out;
    const auto say = [&](const std::string& what) { out += (out.empty() ? "" : ", ") + what; };
    const auto share = [&](double times, const char* what) {
        if (std::abs(times - 1.0) >= 0.005) {
            char text[48];
            std::snprintf(text, sizeof text, "%+.0f%% %s", (times - 1.0) * 100.0, what);
            say(text);
        }
    };
    if (it.weight >= 0.5) {
        char text[32];
        std::snprintf(text, sizeof text, "+%.0f kg", it.weight);
        say(text);
    }
    share(it.power, "power");
    share(it.grip, "grip");
    share(it.body, "body strength");
    if (it.drag > 0.0) {
        say("more drag");
    }
    return out;
}

GearShape shape_of(const Gear& it, const CarSetup& car, const GearOn& on, int racing_number) {
    GearShape out;
    const Frame frame = frame_for(car, on.mount, on.left, it.stretch);
    bool any = false;
    for (const GearPart& part : it.parts) {
        const Lump lump = made(part, racing_number);
        GearSkin& skin = out.skins[static_cast<std::size_t>(part.look)];
        for (const bool mirrored : {false, true}) {
            if (mirrored && !part.mirror) {
                continue;
            }
            // Letters are always the right way round.
            const bool back = part.is == GearPart::Is::Text && mirrored != frame.left;
            const bool flipped = (mirrored != frame.left) != back;
            const int base = static_cast<int>(skin.points.size());
            for (std::size_t i = 0; i < lump.points.size(); ++i) {
                Vec3 p = lump.points[i], n = lump.normals[i];
                p.x = back ? -p.x : p.x;
                n.x = back ? -n.x : n.x;
                p = turned(p, part.turn) + part.at;
                n = turned(n, part.turn);
                p.x = mirrored ? -p.x : p.x;
                n.x = mirrored ? -n.x : n.x;
                p = frame.point(p);
                skin.points.push_back(p);
                skin.normals.push_back(frame.normal(n));
                skin.colors.push_back(part.color);
                out.low = any ? Vec3{std::min(out.low.x, p.x), std::min(out.low.y, p.y), std::min(out.low.z, p.z)} : p;
                out.high = any ? Vec3{std::max(out.high.x, p.x), std::max(out.high.y, p.y), std::max(out.high.z, p.z)} : p;
                any = true;
            }
            for (std::size_t i = 0; i + 2 < lump.triangles.size(); i += 3) {
                const int a = base + lump.triangles[i], b = base + lump.triangles[i + 1], c = base + lump.triangles[i + 2];
                skin.triangles.insert(skin.triangles.end(), {a, flipped ? c : b, flipped ? b : c});
            }
        }
    }
    return out;
}

GearShape shape_of(const CarSetup& car, const GearOn& on, int racing_number) {
    const Gear* const it = gear(on.number);
    return it == nullptr ? GearShape{} : shape_of(*it, car, on, racing_number);
}

std::vector<GearOn> gear_on(const CarSetup& car) {
    std::vector<GearOn> out;
    for (int i = 0; i < kMounts; ++i) {
        const int number = car.gear[static_cast<std::size_t>(i)];
        const Mount mount = static_cast<Mount>(i);
        if (gear(number) == nullptr) {
            continue;
        }
        switch (mount) {
            case Mount::Roof: out.push_back({number, mount, false, nullptr, "GearRoof"}); break;
            case Mount::Hood: out.push_back({number, mount, false, "HoodPanel", nullptr}); break;
            case Mount::Trunk: {
                const bool high = frame_for(car, mount, false, false).high;
                out.push_back({number, mount, false, high ? nullptr : "TrunkPanel", high ? "GearTrunk" : nullptr});
                break;
            }
            case Mount::Front: out.push_back({number, mount, false, "FrontBumper", nullptr}); break;
            case Mount::Rear: out.push_back({number, mount, false, "RearBumper", nullptr}); break;
            case Mount::Sides:
                out.push_back({number, mount, true, nullptr, "GearLeft"});
                out.push_back({number, mount, false, nullptr, "GearRight"});
                break;
        }
    }
    return out;
}

std::vector<PieceSpec> gear_pieces(const CarSetup& car) {
    std::vector<PieceSpec> out;
    for (const GearOn& on : gear_on(car)) {
        if (on.own == nullptr) {
            continue;
        }
        const Gear& it = *gear(on.number);
        const GearShape shape = shape_of(car, on, 88);
        const double middle = (shape.low.x + shape.high.x) * 0.5, length = std::max(shape.high.z - shape.low.z, 0.1);
        PieceSpec piece;
        piece.style = car.built_on;
        piece.name = on.own;
        piece.axis = {1.0, 0.0, 0.0};
        piece.dangle_at = it.loosens;
        piece.drop_at = it.drops;
        piece.max_angle = 1.3;
        piece.air = 0.3;
        if (on.mount == Mount::Sides) {
            piece.zone = on.left ? damage::kLeft : damage::kRight;
            piece.hinge = {middle, (shape.low.y + shape.high.y) * 0.5, shape.low.z};
            piece.reach = {0.0, 0.0, length};
        } else {
            piece.zone = on.mount == Mount::Trunk ? damage::kRear : on.number % 2 == 0 ? damage::kLeft : damage::kRight;
            piece.hinge = {middle, shape.low.y, shape.high.z};
            piece.reach = {0.0, 0.0, -length};
            piece.lift = true;
        }
        out.push_back(piece);
    }
    return out;
}

void bolt_on(CarSetup& car, const GearSet& set) {
    if (car.indestructible) {
        return;
    }
    const double was = car.mass;
    double power = 1.0, grip = 1.0, drag = 0.0, body = 1.0, left = was * kMostGearShare;
    const auto carry = [&](double weight, const Vec3& at) {
        // As one weight at that spot.
        const Vec3 d = at - car.center_of_mass;
        const double both = car.mass * weight / (car.mass + weight);
        car.inertia_xx += both * (d.y * d.y + d.z * d.z);
        car.inertia_yy += both * (d.x * d.x + d.z * d.z);
        car.inertia_zz += both * (d.x * d.x + d.y * d.y);
        car.inertia_yz -= both * d.y * d.z;
        car.center_of_mass += d * (weight / (car.mass + weight));
        car.mass += weight;
    };
    for (int i = 0; i < kMounts; ++i) {
        const Gear* const it = gear(set[static_cast<std::size_t>(i)]);
        const Mount mount = static_cast<Mount>(i);
        if (it == nullptr || it->mount != mount) {
            continue;
        }
        car.gear[static_cast<std::size_t>(i)] = set[static_cast<std::size_t>(i)];
        power *= it->power;
        grip *= it->grip;
        drag += it->drag;
        body *= it->body;
        const double weight = std::min(it->weight, left);
        left -= weight;
        const Vec3 at = frame_for(car, mount, false, false).pose.origin;
        // The two sides are as one in the middle that's hard to roll.
        carry(weight, {0.0, at.y, at.z});
        if (mount == Mount::Sides) {
            car.inertia_yy += weight * at.x * at.x;
            car.inertia_zz += weight * at.x * at.x;
        }
    }
    vehicle::VehicleParams& p = car.params;
    car.center_of_mass.z = std::clamp(car.center_of_mass.z, -p.wheelbase * kMostUneven, p.wheelbase * kMostUneven);
    // What would sink it to its stops comes with stronger springs.
    const double share = car.mass / was, firmer = std::max(share / kSoftUntil, 1.0);
    p.suspension.spring_rate *= firmer;
    p.suspension.bump_damping *= firmer;
    p.suspension.rebound_damping *= firmer;
    p.front_anti_roll *= firmer;
    p.rear_anti_roll *= firmer;
    p.tire.nominal_load *= firmer;
    p.static_stiffness *= firmer;
    p.static_damping *= firmer;
    p.engine.torque_scale *= std::clamp(power, 0.0, 20.0);
    p.grip_scale *= std::clamp(grip, 0.2, 5.0);
    p.wheel_inertia *= std::max(std::clamp(grip, 0.2, 5.0), 1.0);
    p.drag_area += std::min(drag, 20.0);
    car.fragility = std::clamp(car.fragility / body, 0.1, 10.0);
}

}  // namespace dh::port
