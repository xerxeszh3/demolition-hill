// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/conditions.hpp"

namespace dh::port {
namespace {

// By Daytime: in clear weather, and under cloud.
constexpr double kLamps[][2] = {{1.0, 1.0}, {0.0, 0.35}, {0.55, 1.0}, {0.0, 0.6}};
constexpr double kLeftGoes = 0.45, kRightGoes = 0.12;  // of the nose's health
constexpr double kPressed = 0.06;                      // of the brake pedal's way

}  // namespace

bool rains(Weather weather, vehicle::Paving paving) {
    return weather == Weather::Rain && paving != vehicle::Paving::Snow;
}

double lamplight(Daytime time, Weather weather) {
    return kLamps[static_cast<int>(time)][weather == Weather::Clear ? 0 : 1];
}

bool headlights_on(Daytime time, Weather weather) {
    return lamplight(time, weather) > 0.0;
}

Headlamps headlamps_left(double nose_health, bool alive) {
    const double left = nose_health / damage::kFullHealth;
    return {alive && left >= kLeftGoes ? 1.0 : 0.0, alive && left >= kRightGoes ? 1.0 : 0.0};
}

bool braking(const vehicle::DriverInput& pedals, int gear) {
    return (gear < 0 && pedals.gear == vehicle::kAutomatic ? pedals.throttle : pedals.brake) > kPressed;
}

}  // namespace dh::port
