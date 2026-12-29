// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/land.hpp"
#include "dh/port/own_track.hpp"
#include "dh/port/road.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

// Where the sun sets and rises, and the moon hangs (DHSky.cpp), seen from the
// middle: nothing may stand in front of them.
struct Way {
    double x, z;
};
const Way kSunset{-0.292, -0.956};
const Way kSunrise{0.616, 0.788};
const Way kMoon{-0.582, 0.813};

constexpr double kRoadWidth = 7.0;
constexpr double kStreetAcross = 84.0, kStreetAlong = 64.0, kStreetHalf = 7.0;
constexpr double kCoast = 420.0;

std::uint32_t mix(std::uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352dU;
    v ^= v >> 15;
    v *= 0x846ca68bU;
    return v ^ (v >> 16);
}

std::uint32_t dice(int x, int z, std::uint32_t seed) {
    return mix(static_cast<std::uint32_t>(x) * 0x9e3779b1U ^ mix(static_cast<std::uint32_t>(z) * 0x85ebca77U ^ mix(seed)));
}

double unit(std::uint32_t v) { return v / 4294967296.0; }

double smooth(double from, double to, double at) {
    const double t = std::clamp((at - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double mixed(double a, double b, double t) { return a + (b - a) * t; }

struct Bump {
    double v, dx, dz;  // 0..1, and how steep
};

Bump noise(double x, double z, std::uint32_t seed) {
    const double fx = std::floor(x), fz = std::floor(z);
    const int ix = static_cast<int>(fx), iz = static_cast<int>(fz);
    const double u = x - fx, w = z - fz;
    const double su = u * u * u * (u * (u * 6.0 - 15.0) + 10.0), sw = w * w * w * (w * (w * 6.0 - 15.0) + 10.0);
    const double du = 30.0 * u * u * (u * (u - 2.0) + 1.0), dw = 30.0 * w * w * (w * (w - 2.0) + 1.0);
    const double a = unit(dice(ix, iz, seed)), b = unit(dice(ix + 1, iz, seed));
    const double c = unit(dice(ix, iz + 1, seed)), d = unit(dice(ix + 1, iz + 1, seed));
    const double k = a - b - c + d;
    return {a + (b - a) * su + (c - a) * sw + k * su * sw, du * ((b - a) + k * sw), dw * ((c - a) + k * su)};
}

// Octaves of it, turned against each other: 0..1, a half on average.
double rolling(double x, double z, double size, int octaves, std::uint32_t seed) {
    double sum = 0.0, most = 0.0, share = 1.0;
    x /= size;
    z /= size;
    for (int i = 0; i < octaves; ++i) {
        sum += share * noise(x, z, seed + i).v;
        most += share;
        share *= 0.5;
        const double turned = 1.6 * x - 1.2 * z;
        z = 1.2 * x + 1.6 * z;
        x = turned;
    }
    return sum / most;
}

// As if water had run down it: the steeper it already is, the less gets added,
// which leaves smooth valleys and jagged tops (after Inigo Quilez).
double worn(double x, double z, double size, int octaves, std::uint32_t seed) {
    double sum = 0.0, most = 0.0, share = 1.0, dx = 0.0, dz = 0.0;
    x /= size;
    z /= size;
    for (int i = 0; i < octaves; ++i) {
        const Bump here = noise(x, z, seed + i);
        dx += here.dx;
        dz += here.dz;
        sum += share * here.v / (1.0 + dx * dx + dz * dz);
        most += share;
        share *= 0.5;
        const double turned = 1.6 * x - 1.2 * z;
        z = 1.2 * x + 1.6 * z;
        x = turned;
    }
    return sum / most;
}

// 1 looking that way from the middle, 0 when it's `wide` degrees off.
double towards(const Way& way, double x, double z, double narrow, double wide) {
    const double r = std::hypot(x, z);
    const double cosine = r > 1.0 ? (x * way.x + z * way.z) / r : 1.0;
    return smooth(std::cos(wide * kPi / 180.0), std::cos(narrow * kPi / 180.0), cosine);
}

double to_box(double x, double z, double from_x, double to_x, double from_z, double to_z) {
    return std::hypot(std::max({from_x - x, x - to_x, 0.0}), std::max({from_z - z, z - to_z, 0.0}));
}

}  // namespace

Scenery Land::scenery_of(const OvalTrack& track) {
    if (track.made) {
        return static_cast<Scenery>(track.made->scenery());
    }
    return track.arena ? Scenery::Harbour : track.road && track.circuit == Road::kCourse ? Scenery::Mountains : track.eight ? Scenery::Desert : Scenery::Farmland;
}

Vec3 Land::wheel(const OvalTrack& track) {
    if (track.made) {
        return track.made->wheel();
    }
    if (track.road) {
        // In the crook of the track, on either of them.
        return track.circuit == Road::kCounty ? Vec3{-12.0, 0.0, -116.0} : Vec3{-34.0, 0.0, -66.0};
    }
    return {0.0, 0.0, -track.reach_ahead() - 45.0};
}

double Land::parking(const OvalTrack& track) {
    // The arena and the roads have a stand on this side. One that's drawn may
    // come further out than its first straight.
    const double edge = track.made ? track.made->furthest_right() : track.road ? track.point_at(0.0).x : track.turn_radius;
    return edge + track.track_width * 0.5 + (track.arena || track.road ? 22.0 : 14.0);
}

Land::Land(const OvalTrack& track) : track_(track), scenery_(scenery_of(track)), stands_(track.stands()) {
    double most = std::hypot(parking() + kParkingRows * kParkingRow, std::max(-kParkingFrom, kParkingTo));
    for (double along = 0.0; along < track_.lap_length(); along += 2.0) {
        const Vec3 at = track_.point_at(along);
        most = std::max(most, std::hypot(at.x, at.z) + track_.track_width * 0.5 + 20.0);
    }
    if (has_wheel()) {
        most = std::max(most, (track_.made ? std::hypot(wheel().x, wheel().z) : -wheel().z) + 20.0);
    }
    if (track_.made) {
        for (const Road::Placed& each : track_.made->placed()) {
            most = std::max(most, std::hypot(each.at.x, each.at.z) + each.radius);
        }
    }
    level_ = most + 15.0;
    if (track_.made) {
        by_hand();
    }
    switch (scenery_) {
        case Scenery::Farmland: farmland(); break;
        case Scenery::Desert: desert(); break;
        case Scenery::Mountains: mountains(); break;
        case Scenery::Harbour: harbour(); break;
    }
    if (scenery_ == Scenery::Farmland || scenery_ == Scenery::Mountains) {
        camp();  // nobody sleeps in a scrapyard or by the docks
    }
}

double Land::foot(const OvalTrack& track, double x, double z) {
    const TrackCoords at = track.coords({x, 0.0, z});
    return track.height_at(at.along, at.lateral);
}

void Land::by_hand() {
    const auto put_at = [this](Thing what, const Road::Placed& it, double yaw, const Vec3& size, int kind, double shade, double up = 0.0) {
        // What has a floor goes by the lowest ground under it, and the rest by the middle.
        double low = foot(track_, it.at.x, it.at.z);
        if (it.what >= static_cast<int>(PropIs::Container)) {
            for (const double x : {-0.5, 0.5}) {
                for (const double z : {-0.5, 0.5}) {
                    const double across = x * size.x, back = z * size.z;
                    low = std::min(low, foot(track_, it.at.x + std::cos(yaw) * across + std::sin(yaw) * back, it.at.z - std::sin(yaw) * across + std::cos(yaw) * back));
                }
            }
        }
        items_.push_back({what, {it.at.x, low + up, it.at.z}, yaw, size, kind, shade, true});
    };
    for (const Road::Placed& it : track_.made->placed()) {
        // No two alike, and the same for everybody.
        const std::uint32_t roll = dice(static_cast<int>(std::lround(it.at.x)), static_cast<int>(std::lround(it.at.z)), 501);
        const double some = unit(roll), shade = unit(mix(roll));
        const int three = static_cast<int>(roll % 3U);
        switch (static_cast<PropIs>(it.what)) {
            case PropIs::Tree: {
                // Not over the wall.
                const double wide = scenery_ == Scenery::Desert ? 0.8 : scenery_ == Scenery::Mountains ? 2.5 : 4.0;
                const double off = std::abs(track_.coords({it.at.x, 0.0, it.at.z}).lateral) - track_.track_width * 0.5 - track_.wall_thickness;
                const double size = std::max(std::min(0.8 + 0.4 * some, (off - 0.1) / wide), 0.35);
                if (scenery_ == Scenery::Desert) {
                    put_at(Thing::Cactus, it, it.yaw + 2.0 * kPi * shade, {size, size, size}, static_cast<int>(roll % 2U), shade);
                } else {
                    put_at(scenery_ == Scenery::Mountains ? Thing::Spruce : Thing::Broadleaf, it, it.yaw + 2.0 * kPi * shade, {size, size, size}, three, shade);
                }
                break;
            }
            case PropIs::Bush: {
                const double size = 0.8 + 0.5 * some;
                put_at(Thing::Shrub, it, it.yaw, {size, size, size}, static_cast<int>(roll % 2U) + (scenery_ == Scenery::Desert ? 2 : 0), shade);
                break;
            }
            case PropIs::Boulder: {
                const double size = 1.1 + 0.6 * some;
                put_at(Thing::Boulder, it, it.yaw, {size, size * 0.8, size}, three, shade);
                break;
            }
            case PropIs::Lamp: put_at(Thing::StreetLamp, it, it.yaw + kPi, {0.2, 7.5, 0.2}, 0, 0.5); break;
            case PropIs::Container: put_at(Thing::Container, it, it.yaw, {2.44, 2.59, 6.06}, static_cast<int>(roll % 6U), shade); break;
            case PropIs::Wreck:
                put_at(Thing::Wreck, it, it.yaw, {1.0, 0.72, 1.0}, static_cast<int>(roll % 6U), shade);
                put_at(Thing::Wreck, it, it.yaw + 0.12 * (some - 0.5) + kPi, {1.0, 0.95, 1.0}, static_cast<int>(roll / 7U % 6U), some, 0.98);
                break;
            case PropIs::Barn: put_at(Thing::Barn, it, it.yaw, {8.0, 6.0, 14.0}, three, shade); break;
            case PropIs::House:
                if (scenery_ == Scenery::Mountains) {
                    put_at(Thing::Cabin, it, it.yaw, {6.5, 5.2, 8.5}, static_cast<int>(roll % 2U), shade);
                } else if (scenery_ == Scenery::Desert) {
                    put_at(Thing::Shack, it, it.yaw, {7.0, 3.6, 12.0}, static_cast<int>(roll % 2U), shade);
                } else {
                    put_at(Thing::House, it, it.yaw, {8.0, 6.4, 12.0}, static_cast<int>(roll % 2U), shade);
                }
                break;
            case PropIs::Tower: put_at(Thing::WaterTower, it, it.yaw, {6.0, 19.0, 6.0}, 0, shade); break;
            default: break;  // the fair's own sort, which it builds
        }
    }
}

// How much further out things are than where they were put for the tracks that
// come with the game: whatever's drawn may be a good deal larger.
double Land::further() const {
    constexpr double kUsual[] = {290.0, 0.0, 150.0, 0.0};
    return track_.made ? std::max(level_ - kUsual[static_cast<int>(scenery_)], 0.0) : 0.0;
}

double Land::to_sea(double x, double z) const {
    return kCoast - (x * kSunset.x + z * kSunset.z);
}

double Land::lake(double x, double z) const {
    // Long side across the way one looks at it, with bays.
    const double ahead = (x * kSunset.x + z * kSunset.z - 560.0 - further()) / 200.0;
    const double across = (x * -kSunset.z + z * kSunset.x) / 330.0;
    return std::hypot(ahead, across) + (rolling(x, z, 130.0, 3, 41) - 0.5) * 0.5;
}

double Land::raw_height(double x, double z) const {
    const double away = std::hypot(x, z) - level_;
    if (away <= 0.0) {
        return 0.0;
    }
    switch (scenery_) {
        case Scenery::Farmland:
            return smooth(0.0, 600.0, away) * 24.0 * rolling(x, z, 380.0, 4, 11) + smooth(500.0, 3300.0, away) * 170.0 * rolling(x, z, 1300.0, 5, 12);
        case Scenery::Desert: {
            const double dunes = smooth(0.0, 350.0, away) * 9.0 * rolling(x, z, 160.0, 4, 21);
            const double f = rolling(x, z, 780.0, 5, 22) + 0.1 * smooth(500.0, 1800.0, away) - 0.12 * towards(kSunset, x, z, 14.0, 40.0);
            const double here = smooth(220.0, 520.0, away);
            // Tables of rock: rubble at the foot, a cliff, a ledge, another cliff.
            const double tables = 16.0 * smooth(0.49, 0.555, f) + 52.0 * smooth(0.555, 0.572, f) + 10.0 * smooth(0.572, 0.63, f) + 46.0 * smooth(0.63, 0.645, f);
            const double low = 1.0 - 0.75 * towards(kSunset, x, z, 14.0, 34.0);
            return dunes + here * tables * low + smooth(2200.0, 4600.0, away) * 420.0 * worn(x, z, 1500.0, 6, 23) * low;
        }
        case Scenery::Mountains: {
            const double hills = smooth(0.0, 520.0, away) * 95.0 * rolling(x, z, 330.0, 4, 31);
            double peaks = smooth(420.0, 3000.0, away) * 1500.0 * worn(x, z, 1500.0, 8, 32);
            peaks *= (1.0 - 0.95 * towards(kSunset, x, z, 16.0, 42.0)) * (1.0 - 0.8 * towards(kSunrise, x, z, 10.0, 34.0));
            peaks *= 1.0 - 0.45 * towards(kMoon, x, z, 8.0, 26.0);
            const double valley = 1.0 - 0.85 * towards(kSunset, x, z, 14.0, 40.0);
            const double in = smooth(1.35, 0.92, lake(x, z));
            return mixed(hills * valley + peaks, -7.0, in);
        }
        case Scenery::Harbour: {
            const double coast = to_sea(x, z);
            if (coast < 0.0) {
                return -9.0;
            }
            return smooth(1500.0, 3600.0, away) * 210.0 * rolling(x, z, 1200.0, 5, 51) * smooth(100.0, 1500.0, coast);
        }
    }
    return 0.0;
}

double Land::height(double x, double z) const { return raw_height(x, z); }

double Land::slope(double x, double z) const {
    constexpr double kStep = 2.0;
    return std::hypot(height(x + kStep, z) - height(x - kStep, z), height(x, z + kStep) - height(x, z - kStep)) / (2.0 * kStep);
}

double Land::room(double x, double z) const {
    const double out = std::hypot(x, z) - level_;
    if (track_.eight && level_ > 0.0 && out > 0.0) {
        // Its straights go on for ever, but whatever there is is well inside.
        return out + 15.0;
    }
    double least = std::abs(track_.coords({x, 0.0, z}).lateral) - track_.track_width * 0.5 - track_.wall_thickness;
    least = std::min(least, to_box(x, z, parking() - 3.0, parking() + (kParkingRows - 1) * kParkingRow + 3.0, kParkingFrom, kParkingTo));
    for (const OvalTrack::Stand& stand : stands_) {
        const Vec3 in = stand.at.to_local({x, 0.0, z});
        least = std::min(least, to_box(in.x, in.z, track_.track_width * 0.5, track_.track_width * 0.5 + 12.0, -stand.length * 0.5 - 1.0, stand.length * 0.5 + 1.0));
    }
    if (has_wheel()) {
        least = std::min(least, std::hypot(std::max(std::abs(x - wheel().x) - 17.0, 0.0), std::max(std::abs(z - wheel().z) - 4.0, 0.0)));
    }
    return std::max(least, 0.0);
}

double Land::road_at(double x) const {
    const double from = parking() + kParkingRows * kParkingRow;
    return -10.0 + 55.0 * std::sin(std::max(x - from, 0.0) / 330.0) + 18.0 * std::sin(std::max(x - from, 0.0) / 121.0);
}

double Land::off_the_road(double x, double z) const {
    const double from = parking() + (kParkingRows - 1) * kParkingRow;
    const double at = road_at(x);
    const double steep = (road_at(x + 1.0) - road_at(x - 1.0)) * 0.5;
    const double beside = std::abs(z - at) / std::sqrt(1.0 + steep * steep);
    return x >= from ? beside : std::hypot(from - x, z - road_at(from));
}

std::uint32_t Land::field(double x, double z, double& edge) const {
    constexpr double kWide = 190.0, kLong = 140.0;
    const double bent = (rolling(x, z, 400.0, 2, 61) - 0.5) * 60.0;
    const double u = (0.98 * x + 0.2 * z + bent) / kWide + 0.37, v = (0.98 * z - 0.2 * x + bent) / kLong + 0.21;
    const double fu = u - std::floor(u), fv = v - std::floor(v);
    edge = std::min(std::min(fu, 1.0 - fu) * kWide, std::min(fv, 1.0 - fv) * kLong);
    return dice(static_cast<int>(std::floor(u)), static_cast<int>(std::floor(v)), 62);
}

Cover Land::cover(double x, double z) const {
    const double r = std::hypot(x, z);
    const double patch = rolling(x, z, 60.0, 3, 71);
    Cover it{0.0, 0.0, 0.0, 0.0};
    const auto blend = [&it](const Cover& with, double share) {
        it = {mixed(it.r, with.r, share), mixed(it.g, with.g, share), mixed(it.b, with.b, share), mixed(it.bare, with.bare, share)};
    };
    const Cover gravel = scenery_ == Scenery::Desert ? Cover{0.33, 0.185, 0.105, 1.0} : Cover{0.135, 0.125, 0.112, 1.0};
    switch (scenery_) {
        case Scenery::Farmland: {
            const Cover grass{0.085, 0.125, 0.03, 0.0};
            const Cover crops[] = {{0.08, 0.13, 0.028, 0.0}, {0.38, 0.27, 0.095, 0.15}, {0.06, 0.12, 0.022, 0.25}, {0.115, 0.072, 0.045, 1.0}, {0.31, 0.235, 0.11, 0.5}, {0.105, 0.15, 0.04, 0.0}};
            double edge = 0.0;
            const std::uint32_t which = field(x, z, edge);
            it = grass;
            const double woods = smooth(0.6, 0.66, rolling(x, z, 520.0, 3, 63)) * smooth(0.0, 260.0, r - level_);
            blend(crops[which % 6], smooth(3.0, 5.0, edge) * smooth(20.0, 45.0, r - level_));
            blend({0.05, 0.06, 0.02, 0.3}, woods);
            break;
        }
        case Scenery::Desert:
            it = {0.36, 0.19, 0.10, 1.0};
            blend({0.46, 0.29, 0.17, 1.0}, smooth(0.45, 0.65, patch));
            blend({0.20, 0.17, 0.075, 0.6}, 0.6 * smooth(0.55, 0.75, rolling(x, z, 240.0, 4, 72)));
            break;
        case Scenery::Mountains: {
            it = {0.085, 0.115, 0.032, 0.0};
            const double forest = smooth(0.4, 0.52, rolling(x, z, 230.0, 3, 73)) * smooth(-40.0, 60.0, r - level_);
            blend({0.05, 0.045, 0.02, 0.6}, 0.8 * forest);
            blend({0.17, 0.15, 0.12, 1.0}, smooth(1.32, 1.16, lake(x, z)));
            break;
        }
        case Scenery::Harbour: {
            it = {0.08, 0.105, 0.035, 0.0};
            const double u = std::abs(x / kStreetAcross - std::round(x / kStreetAcross)) * kStreetAcross, v = std::abs(z / kStreetAlong - std::round(z / kStreetAlong)) * kStreetAlong;
            const double coast = to_sea(x, z);
            const double city = smooth(2050.0, 1950.0, r);
            const int lot = static_cast<int>(dice(static_cast<int>(std::floor(x / kStreetAcross)), static_cast<int>(std::floor(z / kStreetAlong)), 52) % 12U);
            blend(lot == 0 ? Cover{0.07, 0.1, 0.03, 0.0} : Cover{0.17, 0.165, 0.155, 1.0}, city);
            blend({0.2, 0.19, 0.175, 1.0}, city * smooth(kStreetHalf + 3.0, kStreetHalf + 2.0, std::min(u, v)));
            blend({0.045, 0.045, 0.048, 1.0}, city * smooth(kStreetHalf + 0.5, kStreetHalf - 0.5, std::min(u, v)));
            blend({0.12, 0.118, 0.112, 1.0}, smooth(95.0, 90.0, coast) * city);
            break;
        }
    }
    for (const Yard& one : yards_) {
        blend(gravel, 0.85 * smooth(one.radius + 5.0, one.radius - 5.0, std::hypot(x - one.x, z - one.z) + (patch - 0.5) * 14.0));
    }
    if (scenery_ != Scenery::Harbour) {
        const Cover way = scenery_ == Scenery::Desert ? Cover{0.27, 0.15, 0.09, 1.0} : scenery_ == Scenery::Mountains ? Cover{0.06, 0.06, 0.062, 1.0} : Cover{0.21, 0.165, 0.115, 1.0};
        blend(way, smooth(kRoadWidth * 0.5 + 1.0, kRoadWidth * 0.5 - 0.6, off_the_road(x, z)));
    }
    if (r < level_ + 30.0) {
        // Where everybody walks and drives.
        blend(gravel, smooth(19.0, 12.0, room(x, z) + (patch - 0.5) * 16.0));
    }
    return it;
}

bool Land::taken(double x, double z, double radius) const {
    if (std::hypot(x, z) < level_ + 30.0 && room(x, z) < radius + 3.0) {
        return true;
    }
    if (scenery_ != Scenery::Harbour && off_the_road(x, z) < radius + kRoadWidth * 0.5 + 1.5) {
        return true;
    }
    if (track_.made && !track_.made->clear(x, z, radius)) {
        return true;
    }
    return std::any_of(yards_.begin(), yards_.end(), [&](const Yard& one) { return std::hypot(x - one.x, z - one.z) < one.radius + radius; });
}

void Land::camp() {
    constexpr int kMost = 14;
    constexpr double kRoom = 9.0;  // m, that one of them has to itself
    const auto grows = [](const Item& it) { return it.what <= Thing::Bale; };
    int count = 0;
    std::vector<Vec3> camps;
    for (int step = 0; count < kMost && step * 19.0 < track_.lap_length(); ++step) {
        const std::uint32_t roll = dice(step, 3, 601);
        const double along = (step + 0.5 * unit(roll)) * 19.0, out = track_.track_width * 0.5 + 23.0 + 16.0 * unit(mix(roll + 1U));
        const Vec3 at = track_.point_at(along, out), to = track_.point_at(along);
        if (std::hypot(at.x, at.z) > level_ - kRoom || taken(at.x, at.z, kRoom)) {
            continue;
        }
        if (std::any_of(items_.begin(), items_.end(), [&](const Item& it) { return !grows(it) && std::hypot(it.at.x - at.x, it.at.z - at.z) < kRoom + 0.5 * std::hypot(it.size.x, it.size.z) + 1.0; })) {
            continue;
        }
        yard(at.x, at.z, kRoom);
        camps.push_back(at);
        const double yaw = std::atan2(at.x - to.x, at.z - to.z) + 0.5 * (unit(mix(roll + 2U)) - 0.5);  // looks to the track
        const double shade = unit(mix(roll + 3U));
        const auto beside = [&](Thing what, double x, double z, double turn, const Vec3& size, int kind) {
            put(what, at.x + std::cos(yaw) * x + std::sin(yaw) * z, at.z - std::sin(yaw) * x + std::cos(yaw) * z, yaw + turn, size, kind, shade);
        };
        switch (count++ % 4) {
            case 0: beside(Thing::Tent, 0.0, 0.0, kPi * 0.5, {6.0, 4.0, 11.0}, static_cast<int>(roll % 4U)); break;
            case 2: beside(Thing::Toilets, 0.0, 2.0, 0.0, {7.2, 2.3, 1.15}, static_cast<int>(roll % 2U)); break;
            default:
                beside(Thing::Camper, -2.6, 0.0, 0.1, {2.3, 2.7, 6.2}, static_cast<int>(roll % 4U));
                beside(Thing::Tent, 3.4, 0.5, 0.0, {3.0, 2.7, 3.0}, static_cast<int>(roll / 5U % 4U));
        }
    }
    items_.erase(std::remove_if(items_.begin(), items_.end(), [&](const Item& it) {
        return grows(it) && !it.by_hand && std::any_of(camps.begin(), camps.end(), [&](const Vec3& at) { return std::hypot(it.at.x - at.x, it.at.z - at.z) < kRoom; });
    }), items_.end());
}

std::vector<Tuft> Land::lawn() const {
    std::vector<Tuft> all;
    if (scenery_ == Scenery::Desert || scenery_ == Scenery::Harbour || track_.arena || track_.eight) {
        return all;
    }
    constexpr double kApart = 0.72;  // m
    constexpr int kSquare = 12;      // patches a side of a square that's looked at as a whole first
    constexpr double kWide = kApart * kSquare;
    const double wall = track_.track_width * 0.5 + track_.wall_thickness;
    const int squares = static_cast<int>(std::ceil(level_ / kWide));
    for (int j = -squares; j < squares; ++j) {
        for (int i = -squares; i < squares; ++i) {
            const double off = std::abs(track_.coords({(i + 0.5) * kWide, 0.0, (j + 0.5) * kWide}).lateral) - wall;
            if (off < -kWide || off > kLawn + kWide) {
                continue;
            }
            for (int k = 0; k < kSquare * kSquare; ++k) {
                const int a = i * kSquare + k % kSquare, b = j * kSquare + k / kSquare;
                const std::uint32_t roll = dice(a, b, 501), other = mix(roll + 7U);
                const double x = (a + 0.15 + 0.7 * unit(roll)) * kApart, z = (b + 0.15 + 0.7 * unit(mix(roll + 1U))) * kApart;
                const TrackCoords on = track_.coords({x, 0.0, z});
                const double away = std::abs(on.lateral) - wall;
                if (away < 0.55 || away > kLawn || std::hypot(x, z) > level_ || room(x, z) < 0.55) {
                    continue;
                }
                const bool infield = on.lateral < 0.0;
                if ((track_.made && !track_.made->clear(x, z, 0.5)) || std::any_of(yards_.begin(), yards_.end(), [&](const Yard& one) { return std::hypot(x - one.x, z - one.z) < one.radius; })) {
                    continue;
                }
                const double patch = rolling(x, z, 7.0, 2, 81);
                // Thinner where people walk along the wall, and gone in places.
                const double trodden = smooth(3.2, 0.8, away + (patch - 0.5) * 3.0);
                if (unit(other) < trodden * 0.75) {
                    continue;
                }
                // Earth or gravel is only outside: the infield is grass all over.
                if (!infield && (cover(x, z).bare > 0.35 || unit(mix(other + 3U)) < 0.35)) {
                    continue;
                }
                const double rank = infield ? smooth(0.62, 0.78, patch) : 0.4 + 0.6 * smooth(0.4, 0.7, patch);
                all.push_back({{x, std::max(foot(track_, x, z), 0.0), z}, unit(mix(other + 1U)) * 2.0 * kPi, (0.75 + 0.35 * unit(mix(other + 2U))) * mixed(1.0, 0.5, trodden) * mixed(1.0, 1.7, rank), unit(mix(other + 4U)),
                               rank > 0.5 ? 2 : static_cast<int>(other % 2U), infield});
            }
        }
    }
    return all;
}

void Land::put(Thing what, double x, double z, double yaw, const Vec3& size, int kind, double shade) {
    items_.push_back({what, {x, height(x, z), z}, yaw, size, kind, shade});
}

// Once in every square of that size, somewhere in it, between these distances
// from the middle.
template <typename F>
void Land::scatter(double spacing, double from, double to, std::uint32_t seed, F&& each) {
    const int cells = static_cast<int>(std::ceil(to / spacing));
    for (int j = -cells; j <= cells; ++j) {
        for (int i = -cells; i <= cells; ++i) {
            const std::uint32_t a = dice(i, j, seed), b = dice(i, j, seed + 1);
            const double x = (i + 0.1 + 0.8 * unit(a)) * spacing, z = (j + 0.1 + 0.8 * unit(b)) * spacing;
            const double r = std::hypot(x, z);
            if (r >= from && r < to) {
                each(x, z, unit(dice(i, j, seed + 2)), dice(i, j, seed + 3));
            }
        }
    }
}

void Land::poles() {
    // Along the road, near enough to be made out.
    const double from = parking() + kParkingRows * kParkingRow + 12.0;
    for (double x = from; x < from + 1100.0; x += 42.0) {
        const double yaw = std::atan2(road_at(x + 1.0) - road_at(x - 1.0), 2.0);
        put(Thing::Pole, x + std::sin(yaw) * 8.0, road_at(x) - 8.0 * std::cos(yaw), -yaw, {0.3, 9.0, 0.3});
    }
}

void Land::farmland() {
    // A farm is a barn with its silos, the house, and a windpump.
    const auto farm = [this](double x, double z, double yaw, int paint) {
        const auto beside = [&](double along, double across, Thing what, double turn, const Vec3& size, int kind) {
            put(what, x + std::cos(yaw) * along + std::sin(yaw) * across, z - std::sin(yaw) * along + std::cos(yaw) * across, yaw + turn, size, kind);
        };
        yard(x, z, 34.0);
        beside(0.0, -10.0, Thing::Barn, 0.0, {13.0, 9.0, 24.0}, paint);
        beside(-11.0, -16.0, Thing::Silo, 0.0, {5.0, 15.0, 5.0}, 0);
        beside(-11.0, -9.5, Thing::Silo, 0.0, {4.4, 12.0, 4.4}, 0);
        beside(20.0, 14.0, Thing::House, kPi * 0.5, {8.0, 6.4, 12.0}, paint);
        beside(-18.0, 16.0, Thing::Windpump, 0.3, {2.0, 12.0, 2.0}, 0);
        beside(-2.0, 18.0, Thing::Barn, kPi * 0.5, {8.0, 5.0, 14.0}, 2);
    };
    // The long circuit goes round one of them, and further out than the oval.
    const bool county = track_.road;
    const double more = further();
    const auto out = [more](double x, double z) {
        const double share = 1.0 + more / std::hypot(x, z);
        return Vec3{x * share, 0.0, z * share};
    };
    const auto farm_out = [&](double x, double z, double yaw, int paint) {
        const Vec3 at = out(x, z);
        farm(at.x, at.z, yaw, paint);
    };
    if (track_.made) {
        if (track_.made->has_yard()) {
            farm(track_.made->yard().x, track_.made->yard().z, 0.5, 0);
        }
        farm_out(388.0, 150.0, -0.3, 1);
        farm_out(-150.0, 372.0, 1.2, 0);
        farm_out(-372.0, -148.0, 0.8, 1);
    } else if (county) {
        farm(-104.0, 2.0, 0.5, 0);
        farm(388.0, 118.0, -0.3, 1);
        farm(-150.0, 372.0, 1.2, 0);
        farm(-352.0, -128.0, 0.8, 1);
    } else {
        farm(-215.0, -95.0, 0.5, 0);
        farm(255.0, 105.0, -0.3, 1);
        farm(-120.0, 330.0, 1.2, 0);
    }
    farm_out(150.0, -430.0, 0.9, 1);
    farm_out(560.0, -220.0, 0.2, 0);
    farm_out(-640.0, 210.0, -0.6, 0);
    const Vec3 tower = out(county ? 306.0 : 196.0, track_.made ? -170.0 : -150.0);
    put(Thing::WaterTower, tower.x, tower.z, 0.0, {9.0, 34.0, 9.0});
    yard(tower.x, tower.z, 9.0);
    poles();

    const auto woods = [this](double x, double z) { return rolling(x, z, 520.0, 3, 63) > 0.63 && std::hypot(x, z) > level_ + 160.0; };
    const auto tree = [this](double x, double z, std::uint32_t roll, double shade) {
        const double size = 0.75 + 0.6 * unit(mix(roll));
        put(Thing::Broadleaf, x, z, unit(roll) * 2.0 * kPi, {size, size * (0.9 + 0.2 * shade), size}, static_cast<int>(roll % 3U), shade);
    };
    // In the hedgerows between the fields, and in the woods.
    const auto grow = [&](double x, double z, double chance, std::uint32_t roll) {
        double edge = 0.0;
        field(x, z, edge);
        const double open = std::hypot(x, z) < level_ + 40.0 ? 0.12 : 0.0;
        const double wanted = woods(x, z) ? 0.8 : edge < 6.0 ? 0.62 : open;
        if (chance < wanted && !taken(x, z, 7.0)) {
            tree(x, z, roll, unit(mix(roll + 9U)));
        }
    };
    scatter(11.0, 70.0, 900.0, 101, grow);
    scatter(19.0, 900.0, 1700.0, 105, grow);
    scatter(7.0, 60.0, 520.0, 109, [&](double x, double z, double chance, std::uint32_t roll) {
        double edge = 0.0;
        field(x, z, edge);
        if ((edge < 4.0 ? chance < 0.7 : woods(x, z) ? chance < 0.3 : chance < 0.02) && !taken(x, z, 2.0)) {
            const double size = 0.7 + 0.7 * unit(mix(roll));
            put(Thing::Shrub, x, z, unit(roll) * 2.0 * kPi, {size, size, size}, static_cast<int>(roll % 2U), unit(mix(roll + 5U)));
        }
    });
    // Corn stands in rows; on stubble lie bales.
    const auto crop = [this](double x, double z, double& edge) {
        const std::uint32_t which = field(x, z, edge);
        return std::hypot(x, z) > level_ + 45.0 ? static_cast<int>(which % 6U) : -1;
    };
    scatter(2.6, level_, 460.0 + more, 113, [&](double x, double z, double chance, std::uint32_t roll) {
        double edge = 0.0;
        if (crop(x, z, edge) == 2 && edge > 6.0 && !woods(x, z) && !taken(x, z, 2.0)) {
            put(Thing::Corn, x, z, 0.2, {1.0, 0.85 + 0.3 * chance, 1.0}, static_cast<int>(roll % 2U), unit(roll));
        }
    });
    scatter(21.0, level_, 760.0, 117, [&](double x, double z, double chance, std::uint32_t roll) {
        double edge = 0.0;
        if (crop(x, z, edge) == 4 && edge > 9.0 && !woods(x, z) && chance < 0.7 && !taken(x, z, 2.0)) {
            put(Thing::Bale, x, z, unit(roll) * 2.0 * kPi, {1.5, 1.5, 1.25}, 0, unit(mix(roll)));
        }
    });
}

void Land::desert() {
    // The scrapyard goes round the track: rows of stacks with lanes between.
    const auto pile = [this](double x, double z, double yaw, std::uint32_t roll, int most) {
        const int high = 1 + static_cast<int>(roll % static_cast<std::uint32_t>(most));
        for (int k = 0; k < high; ++k) {
            const std::uint32_t own = mix(roll + 31U * static_cast<std::uint32_t>(k + 1));
            // Squashed by those on top.
            put(Thing::Wreck, x + (unit(own) - 0.5) * 0.4, z + (unit(mix(own)) - 0.5) * 0.4, yaw + (unit(mix(own + 1U)) - 0.5) * 0.16 + (own % 2U ? kPi : 0.0),
                {1.0, k + 1 < high ? 0.72 : 0.95, 1.0}, static_cast<int>(own % 6U), unit(mix(own + 2U)));
            items_.back().at.y += 0.98 * k;
        }
    };
    constexpr double kAsFar = 40.0;  // m from a drawn track: they'd be too many
    const int across = track_.made ? static_cast<int>(level_ / 9.0) : 16, along = track_.made ? static_cast<int>(level_ / 5.3) : 34;
    for (int j = -along; j <= along; ++j) {
        for (int i = -across; i <= across; ++i) {
            const double x = i * 9.0 + (i > 0 ? 3.0 : -3.0), z = j * 5.3;
            const double r = std::hypot(x, z), space = room(x, z);
            const std::uint32_t roll = dice(i, j, 201);
            const bool inside = track_.coords({x, 0.0, z}).lateral * track_.side(track_.coords({x, 0.0, z}).along) < 0.0;
            if (r > level_ - 8.0 || (track_.made && space > kAsFar) || space < (inside ? 6.0 : 23.0) || (j % 7 == 0) || unit(roll) > (inside ? 0.55 : 0.8) || off_the_road(x, z) < 9.0 || (track_.made && !track_.made->clear(x, z, 3.0))) {
                continue;
            }
            pile(x, z, 0.0, mix(roll), inside ? 2 : 4);
        }
    }
    const double e = level_ + 14.0;
    const auto place = [this](Thing what, double x, double z, double yaw, const Vec3& size, double keep, int kind = 0) {
        put(what, x, z, yaw, size, kind);
        yard(x, z, keep);
    };
    place(Thing::YardCrane, -e * 0.78, -e * 0.62, 0.7, {1.0, 27.0, 1.0}, 8.0);
    place(Thing::Shack, e * 0.8, -e * 0.62, -0.6, {7.0, 3.6, 12.0}, 10.0);
    place(Thing::Shack, -e * 0.55, e * 0.84, 0.4, {9.0, 4.6, 16.0}, 13.0, 1);
    place(Thing::WaterTower, e * 0.5, e * 0.92, 0.0, {6.0, 19.0, 6.0}, 6.0);
    for (int k = 0; k < 22; ++k) {
        // Boxes in short rows, some two high.
        const std::uint32_t roll = dice(k, 0, 203);
        const double angle = k * 2.0 * kPi / 22.0 + 0.1, away = level_ + 6.0 + 9.0 * unit(roll);
        const double x = std::cos(angle) * away, z = std::sin(angle) * away;
        if (taken(x, z, 7.0)) {
            continue;
        }
        const double yaw = -angle + (unit(mix(roll)) - 0.5) * 0.5;
        put(Thing::Container, x, z, yaw, {2.44, 2.59, 6.06}, static_cast<int>(roll % 6U), unit(mix(roll + 3U)));
        if (roll % 3U == 0U) {
            put(Thing::Container, x, z, yaw + 0.06, {2.44, 2.59, 6.06}, static_cast<int>(roll / 7U % 6U), unit(mix(roll + 4U)));
            items_.back().at.y += 2.59;
        }
        yard(x, z, 5.0);
    }
    poles();
    scatter(24.0, level_ + 14.0, 900.0, 211, [&](double x, double z, double chance, std::uint32_t roll) {
        if (chance < 0.34 && slope(x, z) < 0.35 && !taken(x, z, 1.5)) {
            const double size = 0.6 + 0.6 * unit(mix(roll));
            put(Thing::Cactus, x, z, unit(roll) * 2.0 * kPi, {size, size, size}, static_cast<int>(roll % 2U), unit(mix(roll + 5U)));
        }
    });
    scatter(5.5, 60.0, 620.0, 215, [&](double x, double z, double chance, std::uint32_t roll) {
        const double wanted = std::hypot(x, z) < level_ ? 0.05 : 0.45 * smooth(0.35, 0.65, rolling(x, z, 240.0, 4, 72)) + 0.08;
        if (chance < wanted && slope(x, z) < 0.7 && !taken(x, z, 1.0)) {
            const double size = 0.35 + 0.45 * unit(mix(roll));
            put(Thing::Shrub, x, z, unit(roll) * 2.0 * kPi, {size, size * 0.8, size}, 2 + static_cast<int>(roll % 2U), unit(mix(roll + 5U)));
        }
    });
    scatter(15.0, level_ + 5.0, 1300.0, 219, [&](double x, double z, double chance, std::uint32_t roll) {
        const double steep = slope(x, z);
        if (chance < (steep > 0.2 && steep < 1.0 ? 0.5 : 0.07) && !taken(x, z, 3.0)) {
            const double size = 0.5 + 2.6 * std::pow(unit(mix(roll)), 3.0) + (steep > 0.2 ? 1.2 * unit(mix(roll + 1U)) : 0.0);
            put(Thing::Boulder, x, z, unit(roll) * 2.0 * kPi, {size, size * 0.8, size}, static_cast<int>(roll % 3U), unit(mix(roll + 5U)));
        }
    });
}

void Land::mountains() {
    const double more = further();
    const auto cabin = [this, more](double x, double z, double yaw, int kind) {
        const double share = 1.0 + more / std::hypot(x, z);
        x *= share;
        z *= share;
        yard(x, z, 9.0);
        put(Thing::Cabin, x, z, yaw, {6.5, 5.2, 8.5}, kind);
    };
    cabin(-168.0, -205.0, 0.4, 0);
    cabin(-210.0, -178.0, 0.9, 1);
    cabin(-60.0, -238.0, 0.1, 0);
    cabin(-262.0, -120.0, 1.1, 0);
    cabin(188.0, 118.0, -0.7, 1);
    cabin(150.0, -196.0, -0.4, 0);
    poles();
    const auto forest = [this](double spacing, double from, double to, std::uint32_t seed, double thick, double extra) {
        scatter(spacing, from, to, seed, [&](double x, double z, double chance, std::uint32_t roll) {
            const double wood = smooth(0.36, 0.5, rolling(x, z, 230.0, 3, 73));
            const double up = height(x, z);
            const double wanted = thick * (0.1 + 0.9 * wood) * smooth(620.0, 400.0, up);
            if (chance >= wanted || up < 0.3 || lake(x, z) < 1.3 || taken(x, z, 4.0) || slope(x, z) > 0.95) {
                return;
            }
            const double size = (0.65 + 0.7 * unit(mix(roll))) * extra;
            put(Thing::Spruce, x, z, unit(roll) * 2.0 * kPi, {size, size * (0.9 + 0.3 * unit(mix(roll + 2U))), size}, static_cast<int>(roll % 3U), unit(mix(roll + 5U)));
        });
    };
    forest(7.5, 60.0, 460.0, 301, 0.92, 1.0);
    forest(12.0, 460.0, 1000.0, 305, 0.95, 1.1);
    forest(21.0, 1000.0, 2300.0, 309, 0.95, 1.35);
    scatter(17.0, 60.0, 700.0, 313, [&](double x, double z, double chance, std::uint32_t roll) {
        const bool shore = lake(x, z) < 1.3 && lake(x, z) > 1.02;
        if (chance < (shore ? 0.6 : 0.16) && height(x, z) > -1.0 && !taken(x, z, 3.0)) {
            const double size = 0.4 + 2.0 * std::pow(unit(mix(roll)), 2.0);
            put(Thing::Boulder, x, z, unit(roll) * 2.0 * kPi, {size, size * 0.8, size}, static_cast<int>(roll % 3U), unit(mix(roll + 5U)));
        }
    });
    scatter(6.0, 60.0, 330.0 + more, 317, [&](double x, double z, double chance, std::uint32_t roll) {
        if (chance < 0.2 && height(x, z) > 0.0 && lake(x, z) > 1.3 && !taken(x, z, 1.0)) {
            const double size = 0.4 + 0.5 * unit(mix(roll));
            put(Thing::Shrub, x, z, unit(roll) * 2.0 * kPi, {size, size, size}, static_cast<int>(roll % 2U), unit(mix(roll + 5U)));
        }
    });
}

void Land::harbour() {
    const Way middle{0.86 * 940.0, -0.5 * 940.0};
    const int cells = 26;
    for (int j = -cells; j < cells; ++j) {
        for (int i = -cells; i < cells; ++i) {
            const double x = (i + 0.5) * kStreetAcross, z = (j + 0.5) * kStreetAlong;
            const double wide = kStreetAcross - 2.0 * kStreetHalf - 6.0, deep = kStreetAlong - 2.0 * kStreetHalf - 6.0;
            const double r = std::hypot(x, z), coast = to_sea(x, z);
            if (r > 1950.0 || coast < 100.0 + 50.0) {
                continue;
            }
            double space = r < level_ + 90.0 ? 1e9 : 1000.0;
            for (const double sx : {-0.5, 0.0, 0.5}) {
                for (const double sz : {-0.5, 0.0, 0.5}) {
                    space = std::min(space, room(x + sx * wide, z + sz * deep));
                }
            }
            const std::uint32_t lot = dice(i, j, 52);
            // The same squares are green in cover().
            if (space < 26.0 || lot % 12U == 0U) {
                continue;
            }
            const double town = std::exp(-std::pow(std::hypot(x - middle.x, z - middle.z) / 430.0, 2.0));
            const double open = 1.0 - 0.8 * std::max(towards(kSunrise, x, z, 12.0, 30.0), towards(kSunset, x, z, 20.0, 36.0));
            const bool works = r < 330.0;
            const int parts = works ? 1 + static_cast<int>(mix(lot) % 2U) : town > 0.3 ? 1 + static_cast<int>(mix(lot) % 3U) : 2 + static_cast<int>(mix(lot) % 2U);
            for (int k = 0; k < parts; ++k) {
                const std::uint32_t own = dice(k, static_cast<int>(lot & 0xffffU), 402);
                const double across = wide / parts - (parts > 1 ? 2.0 : 0.0);
                const double part = deep * (0.7 + 0.3 * unit(own));
                double high = works ? 7.0 + 6.0 * unit(mix(own)) : 9.0 + 16.0 * unit(mix(own)) + town * (30.0 + 150.0 * std::pow(unit(mix(own + 1U)), 1.6));
                high = 3.3 * std::max(std::round(high * open / 3.3), 2.0);
                const int kind = works ? 3 : high > 70.0 ? 2 : high > 34.0 ? 1 + static_cast<int>(own % 2U) : static_cast<int>(own % 2U);
                put(Thing::Block, x + (k + 0.5 - parts * 0.5) * wide / parts, z + (own % 2U ? 1.0 : -1.0) * (deep - part) * 0.5, 0.0, {across, high, part}, kind, unit(mix(own + 2U)));
            }
        }
    }
    // Along the streets, both sides by turns.
    for (int j = -8; j <= 8; ++j) {
        for (int k = -30; k <= 30; ++k) {
            const double x = k * 21.0 + 10.0, z = j * kStreetAlong + (k % 2 ? 1.0 : -1.0) * (kStreetHalf + 0.8);
            if (std::hypot(x, z) < 620.0 && to_sea(x, z) > 104.0 && !(std::hypot(x, z) < level_ + 30.0 && room(x, z) < 12.0)) {
                put(Thing::StreetLamp, x, z, k % 2 ? 0.0 : kPi, {0.2, 8.5, 0.2});
            }
        }
    }
    // The quay runs along the coast: its own axes are towards the sea and along it.
    const auto quay = [this](Thing what, double inland, double along, double turn, const Vec3& size, int kind, double shade) {
        const double out = kCoast - inland;
        put(what, kSunset.x * out - kSunset.z * along, kSunset.z * out + kSunset.x * along, std::atan2(kSunset.x, kSunset.z) + kPi + turn, size, kind, shade);
    };
    for (int k = 0; k < 5; ++k) {
        quay(Thing::QuayCrane, 14.0, -390.0 + 140.0 * k, 0.0, {18.0, 46.0, 16.0}, k % 2, 0.5);
    }
    for (int row = 0; row < 5; ++row) {
        for (int k = 0; k < 74; ++k) {
            const std::uint32_t roll = dice(row, k, 405);
            if (k % 9 == 8 || unit(roll) < 0.2) {
                continue;
            }
            for (int up = 0; up < 1 + static_cast<int>(mix(roll) % 4U); ++up) {
                quay(Thing::Container, 44.0 + row * 9.0, -470.0 + k * 12.7, 0.5 * kPi, {2.44, 2.59, 12.19}, static_cast<int>(dice(up, static_cast<int>(roll & 0xffffU), 406) % 6U), unit(mix(roll + static_cast<std::uint32_t>(up))));
                items_.back().at.y += 2.59 * up;
            }
        }
    }
    quay(Thing::Ship, -20.0, -190.0, 0.0, {30.0, 15.0, 190.0}, 0, 0.5);
    quay(Thing::Ship, -330.0, 330.0, 0.5, {22.0, 11.0, 130.0}, 1, 0.5);
    for (int k = 0; k < 2; ++k) {
        items_[items_.size() - 1U - static_cast<std::size_t>(k)].at.y = kWater;
    }
    for (int k = 0; k < 6; ++k) {
        quay(Thing::Tank, 46.0 + 34.0 * (k % 2), 505.0 + 34.0 * (k / 2), 0.0, {26.0, 14.0, 26.0}, 0, 0.5);
    }
    quay(Thing::Chimney, 105.0, 520.0, 0.0, {7.0, 85.0, 7.0}, 0, 0.5);
    quay(Thing::Chimney, 105.0, 548.0, 0.0, {7.0, 85.0, 7.0}, 0, 0.5);
    quay(Thing::Chimney, 100.0, -560.0, 0.0, {6.0, 62.0, 6.0}, 0, 0.5);
    // Trees in the green squares and along the way there.
    scatter(12.0, 60.0, 900.0, 411, [&](double x, double z, double chance, std::uint32_t roll) {
        const int i = static_cast<int>(std::floor(x / kStreetAcross)), j = static_cast<int>(std::floor(z / kStreetAlong));
        const double u = std::abs(x - (i + 0.5) * kStreetAcross), v = std::abs(z - (j + 0.5) * kStreetAlong);
        const bool inside = u < kStreetAcross * 0.5 - kStreetHalf - 5.0 && v < kStreetAlong * 0.5 - kStreetHalf - 5.0;
        if (dice(i, j, 52) % 12U == 0U && inside && chance < 0.75 && to_sea(x, z) > 110.0 && !taken(x, z, 7.0)) {
            const double size = 0.6 + 0.4 * unit(mix(roll));
            put(Thing::Broadleaf, x, z, unit(roll) * 2.0 * kPi, {size, size, size}, static_cast<int>(roll % 3U), unit(mix(roll + 9U)));
        }
    });
}

}  // namespace dh::port
