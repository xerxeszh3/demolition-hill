// SPDX-License-Identifier: GPL-3.0-or-later
// What's bolted on a car: one thing each on its roof, hood, trunk, ends and
// sides, put together from simple shapes. The recipes, where things sit and how
// they let go follow the accessories of Jim Smith's Demolition Hill
// (accessory_catalog.gd, accessories.gd, docs/MODDING.md there).
//
// What's on the hood, the trunk or a bumper is part of that piece and goes with
// it. The rest comes loose by itself: see Wreck.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "dh/port/mods.hpp"

namespace dh::port {

enum class Mount : int { Roof, Hood, Trunk, Front, Rear, Sides };
const char* mount_name(Mount mount);  // "Roof"

enum class GearLook : int { Matte, Chrome, Paint, Lamp, Count };
struct GearPart {
    enum class Is { Box, Ball, Cylinder, Pipe, Plate, Text };
    Is is = Is::Box;
    // From its mount in m: x to the right, y up, z to the back.
    Vec3 at, size;
    Vec3 turn;  // rad about each
    std::vector<Vec3> points;
    double radius = 0.0, top = -1.0, height = 0.0, thick = 0.01;
    std::string say;
    GearLook look = GearLook::Matte;
    Rgba color;  // a lamp's a is how bright it is
    bool mirror = false;
};
struct Gear {
    std::string id, text;
    std::string name, about;
    int price = 100;
    Mount mount = Mount::Roof;
    std::vector<GearPart> parts;
    double weight = 0.0, power = 1.0, grip = 1.0, drag = 0.0, body = 1.0;  // kg, shares, m^2, share
    double loosens = 45.0, drops = 18.0;  // health
    bool stretch = false;
    bool numbered = false;  // it shows the car's number
    std::vector<std::string> notes;
};

int admit_gear(const std::string& id, const std::string& text, Troubles& troubles);
const Gear* gear(int number);
int own_gear();  // how many come with the game; they're the first
// "+35 kg, +6% power", or nothing.
std::string effect_of(const Gear& it);

// Puts them on a car that hasn't any: from here it weighs and drives like that.
// What isn't for that mount is left off.
void bolt_on(CarSetup& car, const GearSet& set);

// Its outline from the side, m in its own space: the hood, up the windscreen to
// the roof, down to the trunk or the bed.
struct CarTop {
    double hood, hood_from, hood_to;
    double roof, roof_from, roof_to, roof_wide;
    double deck, deck_from, deck_to;
};
CarTop top_of(const CarSetup& car);

// What of it is where. Two for the sides.
struct GearOn {
    int number = -1;
    Mount mount = Mount::Roof;
    bool left = false;
    const char* rides = nullptr;  // the piece it's part of, or null: it's one of its own, called...
    const char* own = nullptr;
};
std::vector<GearOn> gear_on(const CarSetup& car);
struct PieceSpec;
std::vector<PieceSpec> gear_pieces(const CarSetup& car);  // those of its own

// How it looks, in the car's space. Corners go round to the left seen from
// outside.
struct GearSkin {
    std::vector<Vec3> points, normals;
    std::vector<Rgba> colors;
    std::vector<int> triangles;
};
struct GearShape {
    std::array<GearSkin, static_cast<std::size_t>(GearLook::Count)> skins;
    Vec3 low, high;
    std::size_t corners() const;
};
GearShape shape_of(const CarSetup& car, const GearOn& on, int racing_number);
GearShape shape_of(const Gear& it, const CarSetup& car, const GearOn& on, int racing_number);

}  // namespace dh::port
