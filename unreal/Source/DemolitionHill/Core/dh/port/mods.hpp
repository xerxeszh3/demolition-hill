// SPDX-License-Identifier: GPL-3.0-or-later
// Cars, paint jobs and accessories that players have made: a little JSON each, in the
// format of Jim Smith's Demolition Hill (docs/MODDING.md there; the reading and
// its limits follow his car_catalog.gd, paint_catalog.gd and accessory_catalog.gd), so that a mod
// for his game does for this one too. What only his has, a shape or a driven
// front axle, is left out and said so.
//
// They're numbered as they turn up: jobs and accessories from 0, cars on from the last
// BodyStyle, so that whatever takes a style takes them. Those numbers mean
// nothing on another computer or tomorrow; a ModKey does.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dh/port/car_specs.hpp"
#include "dh/port/letters.hpp"

namespace dh::port {

constexpr std::size_t kMostRecipe = 32768;  // bytes
constexpr int kMostRecipes = 512;           // of each kind, in one go of the game
constexpr int kMostModName = 32, kMostAbout = 160;  // letters
constexpr std::size_t kMostModId = 80;      // bytes

using ModKey = std::uint64_t;  // of what a recipe says; 0 is none
enum class ModKind : int { Car, Paint, Gear, Count };  // Gear: dh/port/gear.hpp

struct Rgba {
    std::uint8_t r = 255, g = 255, b = 255, a = 255;
    bool operator==(const Rgba&) const = default;
};
// "#rrggbb", "#rrggbbaa", "#rgb" or a name like "white".
bool read_color(const std::string& from, Rgba& to);

// Drawn for a sedan, kPaintLong by kPaintHigh by kPaintWide, and stretched to
// every other car. On its sides x is from the nose and y up from the sill; on
// top x is right of the middle and y from the nose.
constexpr double kPaintLong = 5.4, kPaintHigh = 1.7, kPaintWide = 2.0;  // m
struct PaintPart {
    enum class Is { Shape, Line, Disc, Checks, Text, Number, Picture };
    enum class On { Sides, Left, Right, Top };
    Is is = Is::Shape;
    On on = On::Sides;
    std::vector<Flat> points;
    Flat at;      // or from where the checks go
    Flat to;      // ... to where
    Flat size;    // of a picture
    double width = 0.0, radius = 0.0, height = 0.0, step = 0.0, turn = 0.0;  // rad
    std::string say, file;
    int font = 0;  // slab, narrow
    Rgba color, edge;
    bool edged = false;
    bool mirror = false;
};
struct PaintJob {
    std::string id, text;  // its name in its mod, and the recipe
    std::string name, about;
    int price = 75;
    bool numbered = false;  // it says the car's number itself
    std::vector<PaintPart> parts;
};

struct ModCar {
    std::string id, text;
    std::string name, about;
    int price = 0;
    BodyStyle base = BodyStyle::Sedan;
    int engine = -1;  // of kModEngines, or whatever the base has
    CarSetup setup;
    std::vector<std::string> notes;  // what we make of it that isn't what it says
};
constexpr int kModEngines = 8;

using Troubles = std::vector<std::string>;

// Read, checked and taken in: its number, or -1 with the reasons. The same one
// twice is one. These may be called from any thread; what they've found stays.
int admit_car(const std::string& id, const std::string& text, Troubles& troubles);
int admit_paint(const std::string& id, const std::string& text, Troubles& troubles);

const ModCar* mod_car(int style);       // null: it's one of ours, or none
const PaintJob* paint_job(int number);  // null: plain paint
// The ones that come with the game, which are the first.
int own_paint_jobs();

// Which of our cars it's made from: itself, if it's one of ours.
BodyStyle built_on(BodyStyle style);

ModKey key_of(ModKind kind, int number);
// What's known here by that key, or -1.
int find_mod(ModKind kind, ModKey key);
// Its id and text, to send.
bool recipe_of(ModKind kind, int number, std::string& id, std::string& text);
int admit(ModKind kind, const std::string& id, const std::string& text, Troubles& troubles);
// The key a recipe has, whether it's known or not.
ModKey key_for(ModKind kind, const std::string& id, const std::string& text);
// Others' recipes leave some room for whatever turns up in your own folder.
bool room_for_theirs(ModKind kind);

// Lowercase letters, digits, - and _ only.
std::string tidy_id(const std::string& raw);

}  // namespace dh::port
