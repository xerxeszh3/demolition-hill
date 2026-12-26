// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

#include "dh/port/car_specs.hpp"
#include "dh/port/vec.hpp"

// The people at the wheel: who they are, where they sit, who drives what, and
// how their heads go along with the car. What they look like comes from
// unreal/Scripts/fit_drivers.py.
namespace dh::port {

enum class Smokes : int { Nothing, Cigarette, Cigar };

struct Person {
    const char* name;
    Vec3 neck;  // m from the hips, where the head turns
    Smokes smokes;
    Vec3 ember;  // m from the neck
    double top;  // m above the hips, hat and all
};
constexpr int kPeople = 11;
const Person& person(int index);

struct Seat {
    Vec3 hips;  // in the car's space
    double size;
};
Seat seat_of(BodyStyle style);
Seat truck_seat();
// Where the driver's arm goes out of the window, if there's no glass in it.
Vec3 arm_goes_out(const Seat& seat);

// Whose truck it is; somebody else takes it if one of the players came as him.
int truck_driver(const std::vector<int>& players);
// People for so many bots. Nobody's there twice as long as there's anyone left.
// taken: the players', and the truck's if it's about, who never drives a car.
std::vector<int> crowd(int bots, const std::vector<int>& taken, int truck, std::uint32_t seed);

// A head on a neck: it looks where the car is going, and the car throws it about.
class HeadSway {
public:
    // pull: the car's acceleration in its own space, m/s². steer: -1 left .. 1 right.
    void step(double delta, const Vec3& pull, double steer);
    // About the car's up, right and back, in radians.
    double yaw() const { return yaw_.at; }
    double nod() const { return nod_.at; }
    double tilt() const { return tilt_.at; }
    Pose pose() const;

private:
    struct Spring {
        double at = 0.0;
        double going = 0.0;
        void step(double delta, double to, double quick, double most);
    };
    Spring yaw_, nod_, tilt_;
};

// The left arm, on its way out of the window with the middle finger up while
// somebody leans on the horn, and back to the wheel.
class Salute {
public:
    static constexpr int kArms = 6;  // to choose from: on the wheel, ... , all the way out

    void step(double delta, bool on);
    int arm() const;
    // rad to the left: without it only the long-armed get past the door.
    double lean() const;

private:
    double out_ = 0.0;    // 0..1
    double holds_ = 0.0;  // s until it may come back
};

}  // namespace dh::port
