// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>

// Just enough vector maths to keep the game's rules free of any engine's.
// Metres, right-handed, x right, y up, -z ahead: the axes the whole simulation
// was tuned in. The engine side converts at the edge (see README.md).
namespace dh::port {

constexpr double kPi = 3.14159265358979323846;
constexpr double kGravity = 9.8;  // m/s^2, what the cars were tuned with

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(const Vec3& o) { return *this = *this + o; }
    double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double length() const { return std::sqrt(dot(*this)); }
    Vec3 normalized() const {
        const double l = length();
        return l > 1e-12 ? *this * (1.0 / l) : Vec3{};
    }
    // Turned about the unit vector `axis`, right-hand rule.
    Vec3 rotated(const Vec3& axis, double angle) const {
        const double c = std::cos(angle);
        return *this * c + axis.cross(*this) * std::sin(angle) + axis * (axis.dot(*this) * (1.0 - c));
    }
};

// Where something is and which way it faces: its own axes in world space.
struct Pose {
    Vec3 origin;
    Vec3 right{1.0, 0.0, 0.0};
    Vec3 up{0.0, 1.0, 0.0};
    Vec3 back{0.0, 0.0, 1.0};

    Vec3 to_world(const Vec3& local) const { return origin + turn(local); }
    Vec3 turn(const Vec3& local) const { return right * local.x + up * local.y + back * local.z; }
    Vec3 to_local(const Vec3& world) const { return to_local_direction(world - origin); }
    Vec3 to_local_direction(const Vec3& world) const { return {right.dot(world), up.dot(world), back.dot(world)}; }
};

}  // namespace dh::port
