// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/mods.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <iterator>
#include <mutex>
#include <shared_mutex>
#include <string_view>
#include <unordered_map>

#include "dh/port/gear.hpp"
#include "dh/port/json.hpp"

namespace dh::port {
namespace {

constexpr int kOurStyles = static_cast<int>(BodyStyle::Count);
constexpr std::size_t kMostTroubles = 12;
constexpr std::size_t kMostParts = 200, kMostPoints = 64;
constexpr int kMostSay = 24;
constexpr double kReach = 12.0;  // m; room round a sedan
constexpr double kSayTall = 0.005;
// No longer or wider than this here: the grid has no room for more.
constexpr double kLongest = 6.0, kWidest = 2.2;  // m
constexpr double kOverhang = 0.5;                // m of car beyond both axles together, at least
constexpr double kMostUneven = 0.15;             // of the wheelbase, that the weight is off the middle
constexpr double kArch = 0.42;                   // m from the middle of a wheel of ours to where its arch ends
constexpr double kOurMass = 1900.0, kOurRadius = 0.36, kOurTread = 0.24, kOurDrag = 0.98, kOurTires = 10.0, kOurFinal = 2.73;

const char* const kEngines[] = {"buzzy_four", "worn_four", "straight_six", "holed_six", "stock_v8", "glasspack_v8", "cammed_v8", "open_header_v8"};
static_assert(std::size(kEngines) == kModEngines);
const char* const kWheels[] = {"steel", "cover", "rally", "alloy", "plastic"};

// What a recipe may start from. Beyond our six are his others, made from the
// nearest of ours at the size and weight they have in his game (car_specs.gd,
// car_body_builder.gd).
struct Base {
    const char* name;
    BodyStyle style;
    int price;
    double cabin;  // m, how high a roof of his that recipes go by
    double length = 5.44, width = 2.0, wheelbase = 3.0, track = 1.6, radius = kOurRadius;
    double mass = 0.0, power = 0.0, brakes = 0.0, body = 0.0, firm = 1.0, lean = 1.0, height = 0.0, balance = 0.0, tires = 0.0, final = 0.0, drag = 0.0;
};
constexpr Base kBases[] = {
    {"sedan", BodyStyle::Sedan, 1200, 0.53}, {"coupe", BodyStyle::Coupe, 1400, 0.51}, {"wagon", BodyStyle::Wagon, 1400, 0.57},
    {"hatch", BodyStyle::Hatch, 800, 0.58},  {"van", BodyStyle::Van, 1900, 0.95},     {"muscle", BodyStyle::Muscle, 3600, 0.50},
    {"fleet", BodyStyle::Sedan, 1700, 0.54, 5.38, 1.96, 2.92, 1.58, 0.345, 1780.0, 0.93, 1.05, 1.08, 1.12, 1.10, 0.01, -0.145, 10.2, 2.93, 0.95},
    {"wedge", BodyStyle::Coupe, 1500, 0.51, 4.60, 1.75, 2.55, 1.45, 0.315, 1420.0, 0.77, 1.00, 0.84, 1.30, 1.30, -0.01, -0.075, 11.8, 3.08, 0.68},
    {"econobox", BodyStyle::Hatch, 700, 0.58, 4.45, 1.69, 2.50, 1.44, 0.295, 1150.0, 0.415, 0.80, 0.83, 1.15, 1.05, 0.05, -0.300, 11.9, 3.20, 0.76},
    {"cruiser", BodyStyle::Sedan, 2400, 0.53, 5.40, 1.97, 2.92, 1.60, 0.345, 1850.0, 0.92, 1.10, 1.05, 1.10, 1.15, 0.00, -0.145, 10.5, 3.08, 0.92},
    {"compact", BodyStyle::Hatch, 750, 0.56, 4.50, 1.71, 2.63, 1.45, 0.300, 1120.0, 0.455, 0.80, 0.76, 1.30, 1.15, 0.03, -0.315, 12.3, 3.18, 0.68},
    {"minivan", BodyStyle::Van, 1100, 0.74, 4.85, 1.92, 2.96, 1.60, 0.325, 1800.0, 0.70, 0.95, 0.95, 1.05, 1.15, 0.10, -0.240, 9.5, 3.10, 0.98},
    {"midsize", BodyStyle::Sedan, 1600, 0.50, 4.88, 1.84, 2.72, 1.55, 0.325, 1500.0, 0.72, 1.00, 0.90, 1.25, 1.25, 0.01, -0.350, 12.0, 3.10, 0.70},
    {"suv", BodyStyle::Wagon, 2800, 0.66, 4.90, 1.85, 2.85, 1.55, 0.375, 2200.0, 0.92, 1.10, 1.18, 1.15, 1.40, 0.115, -0.055, 8.6, 3.55, 1.12},
};

struct Range {
    const char* key;
    double low, high;
};
constexpr Range kSizes[] = {{"length", 2.6, 14.0}, {"width", 1.2, 3.6}, {"wheelbase", 1.0, 6.0}, {"track", 0.8, 3.0}, {"wheel_radius", 0.2, 1.0}, {"wheel_width", 0.1, 0.8}, {"lift", -0.2, 1.2}};
constexpr Range kDrive[] = {{"mass", 200.0, 30000.0}, {"power", 0.0, 50.0}, {"brakes", 0.0, 40.0}, {"body", 0.1, 10.0}, {"firm", 0.2, 6.0}, {"lean", 0.0, 10.0}, {"height", -1.0, 1.0},
                            {"balance", -2.0, 2.0}, {"tires", 1.0, 60.0}, {"slip", 0.0, 10.0}, {"front_drive", 0.0, 1.0}, {"drag", 0.0, 10.0}, {"give", 0.0, 0.2}, {"final", 0.5, 20.0},
                            {"gears", 3.0, 4.0}, {"locked", 0.0, 1.0}};
constexpr Range kPhysics[] = {{"grip_scale", 0.05, 10.0}, {"max_steer_deg", 5.0, 80.0}, {"sliding_grip", 0.05, 5.0}, {"peak_slip_ratio", 0.02, 1.0}, {"peak_slip_angle_deg", 1.0, 45.0},
                              {"relaxation_length", 0.05, 5.0}, {"drag_area", 0.0, 50.0}, {"converter_multiplier", 1.0, 5.0}, {"engine_brake_torque", 0.0, 2000.0}, {"handbrake_torque", 0.0, 100000.0},
                              {"axle_offset", -1.0, 1.0}, {"front_roll_center", -10.0, 10.0}, {"rear_roll_center", -10.0, 10.0}, {"front_roll_steer", -10.0, 10.0}, {"rear_roll_steer", -10.0, 10.0}};

std::string quoted(std::string_view word) { return "\"" + clean_text(word, 40) + "\""; }
std::string said(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%g", value);
    return text;
}
template <class List>
std::string listed(const List& list) {
    std::string out;
    for (const auto& each : list) {
        out += (out.empty() ? "" : ", ") + std::string(each);
    }
    return out;
}
std::vector<std::string> names_of_bases() {
    std::vector<std::string> out;
    for (const Base& each : kBases) {
        out.emplace_back(each.name);
    }
    return out;
}

void only(const Json& from, std::initializer_list<const char*> keys, const std::string& what, Troubles& troubles) {
    for (const std::string& key : from.keys) {
        if (troubles.size() < kMostTroubles && std::none_of(keys.begin(), keys.end(), [&](const char* each) { return key == each; })) {
            troubles.push_back(quoted(key) + " isn't something " + what + " has");
        }
    }
}

std::string text_in(const Json& from, const char* key, int most) {
    const Json* const it = from.find(key);
    return it != nullptr && it->is_text() ? clean_text(it->text, most) : "";
}

// The numbers in one { ... } of the file, each within its range.
struct Numbers {
    std::unordered_map<std::string, double> all;
    bool has(const char* key) const { return all.count(key) > 0; }
    double or_else(const char* key, double otherwise) const {
        const auto at = all.find(key);
        return at == all.end() ? otherwise : at->second;
    }
};
template <std::size_t N>
Numbers numbers_in(const Json& from, const char* where, const Range (&ranges)[N], Troubles& troubles, const char* yes_or_no = nullptr, const char* what = "a car") {
    Numbers out;
    const Json* const section = from.find(where);
    if (section == nullptr) {
        return out;
    }
    if (!section->is_map()) {
        troubles.push_back(quoted(where) + " must be { ... }");
        return out;
    }
    for (std::size_t i = 0; i < section->keys.size() && troubles.size() < kMostTroubles; ++i) {
        const std::string& key = section->keys[i];
        const Json& value = section->items[i];
        const std::string name = std::string(where) + "." + clean_text(key, 40);
        if (yes_or_no != nullptr && key == yes_or_no) {
            if (value.is == Json::Is::Bool) {
                out.all[key] = value.yes ? 1.0 : 0.0;
            } else {
                troubles.push_back(quoted(name) + " must be true or false");
            }
            continue;
        }
        const auto range = std::find_if(std::begin(ranges), std::end(ranges), [&](const Range& each) { return key == each.key; });
        if (range == std::end(ranges)) {
            troubles.push_back(quoted(name) + " isn't something " + what + " has");
        } else if (!value.is_number() || value.number < range->low || value.number > range->high) {
            troubles.push_back(quoted(name) + " must be a number from " + said(range->low) + " to " + said(range->high));
        } else {
            out.all[key] = value.number;
        }
    }
    return out;
}

int price_in(const Json& from, int otherwise, double least, double most, Troubles& troubles) {
    const Json* const it = from.find("price");
    if (it == nullptr) {
        return otherwise;
    }
    if (!it->is_number() || it->number < least || it->number > most) {
        troubles.push_back("\"price\" must be a number from " + said(least) + " to " + said(most));
        return otherwise;
    }
    return static_cast<int>(it->number);
}

bool begin(const std::string& text, Json& all, Troubles& troubles) {
    if (text.size() > kMostRecipe) {
        troubles.push_back("the file is too long");
        return false;
    }
    std::string trouble;
    if (!read_json(text, all, trouble)) {
        troubles.push_back(trouble);
        return false;
    }
    if (!all.is_map()) {
        troubles.push_back("the file must hold one { ... }");
        return false;
    }
    return true;
}

// --- Cars -----------------------------------------------------------------------

// Where a point of ours goes along a car of this size.
BodyFit fit_of(double length, double width, double wheelbase, double radius, double high) {
    BodyFit fit;
    fit.stretched = true;
    fit.wide = width / 2.0;
    fit.high = high;
    const double half = length * 0.5, axle = wheelbase * 0.5;
    const double arch = std::min({kArch * radius / kOurRadius, axle - 0.05, half - axle - 0.05});
    const double knots[] = {-half, -axle - arch, -axle + arch, axle - arch, axle + arch, half};
    std::copy(std::begin(knots), std::end(knots), fit.to);
    return fit;
}

void make(ModCar& car, const Base& base, const Numbers& size, const Numbers& drive, const Numbers& physics, double roof) {
    const auto note = [&](const std::string& what) { car.notes.push_back(what); };
    if (base.mass > 0.0) {
        note(std::string("there's no ") + base.name + " in this game, so it's built on the " + car_setup(base.style).name);
    }
    double length = size.or_else("length", base.length), width = size.or_else("width", base.width);
    double wheelbase = size.or_else("wheelbase", std::clamp(base.wheelbase * length / base.length, 1.0, 6.0));
    double track = size.or_else("track", std::clamp(base.track * width / base.width, 0.8, 3.0));
    const double radius = size.or_else("wheel_radius", base.radius);
    if (length > kLongest) {
        note("it's " + said(kLongest) + " m long here, or it wouldn't fit on the grid");
        wheelbase *= kLongest / length;
        length = kLongest;
    }
    if (width > kWidest) {
        note("it's " + said(kWidest) + " m wide here, or it wouldn't fit on the grid");
        track *= kWidest / width;
        width = kWidest;
    }
    if (wheelbase > length - kOverhang) {
        note("its wheels are " + said(length - kOverhang) + " m apart, or they'd stick out");
        wheelbase = length - kOverhang;
    }

    CarSetup& it = car.setup;
    it = car_setup(base.style);
    const CarSetup sedan = car_setup(BodyStyle::Sedan);
    const double was = it.mass;
    vehicle::VehicleParams& p = it.params;
    const auto drives = [&](const char* key, double of_base, double otherwise) { return drive.or_else(key, base.mass > 0.0 ? of_base : otherwise); };

    it.fit = fit_of(length, width, wheelbase, radius, roof / base.cabin);
    it.fit.wheel = radius / kOurRadius;
    it.fit.tread = size.or_else("wheel_width", kOurTread * std::clamp(it.fit.wheel, 0.8, 1.4)) / kOurTread;
    it.lower.size.x = kLowerBox.size.x * width / 2.0;
    it.lower.size.z = kLowerBox.size.z * length / 5.44;
    const Vec3 half = kCabinBox.size * 0.5;
    const Vec3 low = it.fit.at(kCabinBox.center - half), high = it.fit.at(kCabinBox.center + half);
    it.cabin.center = (low + high) * 0.5;
    it.cabin.size = high - low;
    it.cabin.size.y = std::max(it.cabin.size.y, 0.15);
    it.cabin.size.z = std::max(it.cabin.size.z, 0.5);

    p.wheelbase = wheelbase;
    p.track_width = track;
    p.wheel_radius = radius;
    it.mount_height -= size.or_else("lift", 0.0);

    // Springs follow the weight, so that it rides level and bounces at its own
    // pace. Firmer ones would hold it higher.
    it.mass = drives("mass", base.mass, was);
    const double share = it.mass / was, firm = drives("firm", base.firm, 1.0), lean = drives("lean", base.lean, 1.0);
    const double sinks = it.mass * kGravity / 4.0;
    p.suspension.spring_rate *= share;
    it.mount_height += sinks / p.suspension.spring_rate * (1.0 - 1.0 / firm);
    p.suspension.spring_rate *= firm;
    p.suspension.bump_stop_rate *= std::max(share, 1.0);
    p.suspension.bump_damping *= share * std::sqrt(firm);
    p.suspension.rebound_damping *= share * std::sqrt(firm);
    p.front_anti_roll *= share * lean;
    p.rear_anti_roll *= share * lean;
    p.handbrake_torque *= share * radius / kOurRadius;
    p.tire.nominal_load *= share;
    p.static_stiffness *= share;
    p.static_damping *= share;

    if (drive.has("height") || base.mass > 0.0) {
        it.center_of_mass.y = sedan.center_of_mass.y + drives("height", base.height, 0.0);
    }
    if (drive.has("balance") || base.mass > 0.0) {
        it.center_of_mass.z = drives("balance", base.balance, 0.0);
    } else {
        it.center_of_mass.z *= wheelbase / 3.0;
    }
    // Two thirds on one axle and it stands so crooked on these springs that it rolls off by itself.
    if (std::abs(it.center_of_mass.z) > wheelbase * kMostUneven) {
        note("no more than 65% of its weight is on one axle here");
        it.center_of_mass.z = std::copysign(wheelbase * kMostUneven, it.center_of_mass.z);
    }
    it.set_inertia({it.lower, it.cabin});

    if (drive.has("power") || base.mass > 0.0) {
        const double power = drives("power", base.power, 1.0);
        // So many times the sedan's: that one's engine, whatever it's built on.
        const double converter = p.engine.converter_multiplier;
        p.engine = sedan.params.engine;
        p.engine.converter_multiplier = converter;
        p.gearbox.upshift_rpm = sedan.params.gearbox.upshift_rpm;
        p.engine.torque_scale = sedan.params.engine.torque_scale * power;
        p.engine.engine_brake_torque = sedan.params.engine.engine_brake_torque * std::clamp(power, 0.3, 2.0);
    }
    if (drive.has("brakes") || base.mass > 0.0) {
        const double brakes = drives("brakes", base.brakes, 1.0);
        p.max_brake_torque_front = sedan.params.max_brake_torque_front * brakes;
        p.max_brake_torque_rear = sedan.params.max_brake_torque_rear * brakes;
    }
    // As hard at the road, whatever the size of the wheel.
    p.max_brake_torque_front *= radius / kOurRadius;
    p.max_brake_torque_rear *= radius / kOurRadius;
    if (drive.has("body") || base.mass > 0.0) {
        it.fragility = std::clamp(1.0 / (drives("body", base.body, 1.0) * std::pow(it.mass / kOurMass, 0.2)), 0.1, 10.0);
    } else {
        it.fragility = std::clamp(it.fragility / share, 0.1, 10.0);
    }
    p.drag_area *= drives("drag", base.drag, kOurDrag) / kOurDrag;
    p.tire.peak_slip_angle *= std::clamp(kOurTires / drives("tires", base.tires, kOurTires), 0.3, 2.5);
    const double final = drives("final", base.final, kOurFinal);
    p.gearbox.final_drive *= final / kOurFinal;
    p.gearbox.manual_final_drive *= final / kOurFinal;
    if (drive.or_else("gears", 3.0) >= 3.5) {
        p.gearbox.forward_ratios = {3.06, 1.63, 1.0, 0.7};
    }
    if (drive.has("locked")) {
        p.differential = drive.or_else("locked", 0.0) > 0.5 ? vehicle::Differential::Locked : vehicle::Differential::Open;
    }

    const double of_ours = p.grip_scale;
    const auto take = [&](const char* key, double& to, double times = 1.0) {
        if (physics.has(key)) {
            to = physics.or_else(key, 0.0) * times;
        }
    };
    take("grip_scale", p.grip_scale);
    take("max_steer_deg", p.steering.max_angle, kPi / 180.0);
    take("sliding_grip", p.tire.sliding_grip);
    take("peak_slip_ratio", p.tire.peak_slip_ratio);
    take("peak_slip_angle_deg", p.tire.peak_slip_angle, kPi / 180.0);
    take("relaxation_length", p.relaxation_length);
    take("drag_area", p.drag_area);
    take("converter_multiplier", p.engine.converter_multiplier);
    take("engine_brake_torque", p.engine.engine_brake_torque);
    take("handbrake_torque", p.handbrake_torque);
    take("axle_offset", it.axle_offset);
    if (physics.has("locked_differential")) {
        p.differential = physics.or_else("locked_differential", 0.0) > 0.5 ? vehicle::Differential::Locked : vehicle::Differential::Open;
    }
    it.axle_offset = std::clamp(it.axle_offset, -kOverhang * 0.5, kOverhang * 0.5);
    // Big wheels under a heavy car are heavy too. Were they not, one tick's
    // worth of grip would spin them the other way, and they'd never pull.
    p.wheel_inertia *= std::pow(radius / kOurRadius, 2.0) * std::max(share, 0.5) * std::max(p.grip_scale / of_ours, 1.0);

    if (drive.or_else("front_drive", 0.0) > 0.0) {
        note("it drives its back wheels, like every car in this game");
    }
}

bool read_car(const std::string& text, ModCar& car, Troubles& troubles) {
    Json all;
    if (!begin(text, all, troubles)) {
        return false;
    }
    only(all, {"name", "base", "about", "decade", "price", "engine", "wheels", "size", "shape", "drive", "physics", "model", "comment"}, "a car", troubles);
    car.name = text_in(all, "name", kMostModName);
    if (car.name.empty()) {
        troubles.push_back("the car needs a \"name\"");
    }
    car.about = text_in(all, "about", kMostAbout);
    const Json* const start = all.find("base");
    std::string from = start == nullptr ? "sedan" : start->is_text() ? start->text : "";
    std::transform(from.begin(), from.end(), from.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    const auto base = std::find_if(std::begin(kBases), std::end(kBases), [&](const Base& each) { return from == each.name; });
    if (base == std::end(kBases)) {
        troubles.push_back("\"base\" must be one of: " + listed(names_of_bases()));
        return false;
    }
    car.base = base->style;
    car.price = price_in(all, base->price, 5.0, 1e9, troubles);
    const auto one_of = [&](const char* key, const auto& list) {
        const Json* const it = all.find(key);
        if (it == nullptr || (it->is_text() && it->text.empty())) {
            return -1;
        }
        const auto at = std::find_if(std::begin(list), std::end(list), [&](const char* each) { return it->is_text() && it->text == each; });
        if (at == std::end(list)) {
            troubles.push_back(quoted(key) + " must be one of: " + listed(list));
            return -1;
        }
        return static_cast<int>(at - std::begin(list));
    };
    car.engine = one_of("engine", kEngines);
    if (one_of("wheels", kWheels) >= 0) {
        car.notes.push_back("it keeps the wheels of the car it's made from");
    }
    if (const Json* const decade = all.find("decade"); decade != nullptr && (!decade->is_number() || decade->number < 1900.0 || decade->number > 2100.0)) {
        troubles.push_back("\"decade\" must be a year, like 1970");
    }
    if (const Json* const model = all.find("model")) {
        if (!model->is_text() || model->text.size() < 5 || model->text.find_first_of("/\\:") != std::string::npos) {
            troubles.push_back("\"model\" must be the name of a .glb file beside this one");
        }
        car.notes.push_back("its model isn't shown: this game builds it from one of its own cars");
    }
    const Numbers size = numbers_in(all, "size", kSizes, troubles), drive = numbers_in(all, "drive", kDrive, troubles), physics = numbers_in(all, "physics", kPhysics, troubles, "locked_differential");
    double roof = base->cabin;
    if (const Json* const shape = all.find("shape")) {
        if (!shape->is_map()) {
            troubles.push_back("\"shape\" must be { ... }");
        } else {
            const Json* const cabin = shape->find("cabin");
            const Json* const height = cabin != nullptr ? cabin->find("height") : nullptr;
            if (height != nullptr && (!height->is_number() || height->number < 0.2 || height->number > 4.0)) {
                troubles.push_back("\"shape.cabin.height\" must be a number from 0.2 to 4");
            } else if (height != nullptr) {
                roof = std::clamp(height->number, base->cabin * 0.6, base->cabin * 2.0);
            }
            if (shape->keys.size() > 1 || (cabin != nullptr && cabin->keys.size() > (height != nullptr ? 1U : 0U)) || cabin == nullptr) {
                car.notes.push_back("of its shape only the height of the cabin shows");
            }
        }
    }
    if (!troubles.empty()) {
        return false;
    }
    make(car, *base, size, drive, physics, roof);
    return true;
}

// --- Paint ----------------------------------------------------------------------

struct Named {
    const char* name;
    std::uint32_t rgb;
};
constexpr Named kColors[] = {
    {"black", 0x000000}, {"white", 0xffffff}, {"red", 0xff0000}, {"green", 0x00ff00}, {"blue", 0x0000ff}, {"yellow", 0xffff00}, {"orange", 0xffa500}, {"purple", 0xa020f0}, {"pink", 0xffc0cb},
    {"brown", 0xa52a2a}, {"gray", 0xbebebe}, {"grey", 0xbebebe}, {"silver", 0xc0c0c0}, {"gold", 0xffd700}, {"cyan", 0x00ffff}, {"aqua", 0x00ffff}, {"magenta", 0xff00ff}, {"lime", 0x00ff00},
    {"navy", 0x000080}, {"teal", 0x008080}, {"maroon", 0xb03060}, {"olive", 0x808000}, {"beige", 0xf5f5dc}, {"ivory", 0xfffff0}, {"cream", 0xfffdd0}, {"tan", 0xd2b48c}, {"crimson", 0xdc143c},
    {"darkred", 0x8b0000}, {"darkgreen", 0x006400}, {"darkblue", 0x00008b}, {"darkorange", 0xff8c00}, {"darkgray", 0xa9a9a9}, {"darkgrey", 0xa9a9a9}, {"lightblue", 0xadd8e6}, {"lightgray", 0xd3d3d3},
    {"lightgrey", 0xd3d3d3}, {"lightgreen", 0x90ee90}, {"skyblue", 0x87ceeb}, {"royalblue", 0x4169e1}, {"steelblue", 0x4682b4}, {"hotpink", 0xff69b4}, {"deeppink", 0xff1493}, {"coral", 0xff7f50},
    {"tomato", 0xff6347}, {"salmon", 0xfa8072}, {"khaki", 0xf0e68c}, {"violet", 0xee82ee}, {"indigo", 0x4b0082}, {"turquoise", 0x40e0d0}, {"chocolate", 0xd2691e}, {"firebrick", 0xb22222},
    {"forestgreen", 0x228b22}, {"seagreen", 0x2e8b57}, {"slategray", 0x708090}, {"dimgray", 0x696969}, {"wheat", 0xf5deb3}, {"plum", 0xdda0dd}, {"orangered", 0xff4500}, {"goldenrod", 0xdaa520}};

bool spot_in(const Json& from, Flat& to) {
    if (!from.is_list() || from.items.size() != 2 || !from.items[0].is_number() || !from.items[1].is_number() || std::abs(from.items[0].number) > kReach || std::abs(from.items[1].number) > kReach) {
        return false;
    }
    to = {from.items[0].number, from.items[1].number};
    return true;
}

struct PartKind {
    const char* name;
    PaintPart::Is is;
    std::vector<std::string> needs, may;
};
const std::vector<PartKind>& part_kinds() {
    using Is = PaintPart::Is;
    static const std::vector<PartKind> all = {{"shape", Is::Shape, {"points"}, {}}, {"line", Is::Line, {"points", "width"}, {}}, {"disc", Is::Disc, {"at", "radius"}, {}},
        {"checks", Is::Checks, {"from", "to", "step"}, {}}, {"text", Is::Text, {"say", "at", "height"}, {"turn", "edge", "font"}},
        {"number", Is::Number, {"at", "height"}, {"turn", "edge", "font"}}, {"picture", Is::Picture, {"file", "at", "size"}, {"turn"}}};
    return all;
}

// The name of a picture beside the recipe, and nowhere else.
bool is_picture(const std::string& name) {
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0 || name.size() > 80 || name.find_first_of("/\\:*?\"<>|") != std::string::npos || clean_text(name, 100) != name || name.front() == '.') {
        return false;
    }
    std::string kind = name.substr(dot + 1);
    std::transform(kind.begin(), kind.end(), kind.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return kind == "png" || kind == "jpg" || kind == "jpeg";
}

PaintPart read_part(const Json& from, const std::string& where, Troubles& troubles) {
    PaintPart part;
    const Json* const is = from.is_map() ? from.find("is") : nullptr;
    const auto& kinds = part_kinds();
    const auto kind = std::find_if(kinds.begin(), kinds.end(), [&](const PartKind& each) { return is != nullptr && is->is_text() && is->text == each.name; });
    if (kind == kinds.end()) {
        std::vector<std::string> names;
        for (const PartKind& each : kinds) {
            names.emplace_back(each.name);
        }
        troubles.push_back(where + " needs an \"is\": " + listed(names));
        return part;
    }
    part.is = kind->is;
    const std::string at = where + " (" + kind->name + ")";
    for (const std::string& key : kind->needs) {
        if (from.find(key) == nullptr) {
            troubles.push_back(at + " needs \"" + key + "\"");
        }
    }
    const auto among = [](const std::vector<std::string>& list, const std::string& key) { return std::find(list.begin(), list.end(), key) != list.end(); };
    for (std::size_t i = 0; i < from.keys.size() && troubles.size() < kMostTroubles; ++i) {
        const std::string& key = from.keys[i];
        const Json& value = from.items[i];
        if (key == "is" || key == "comment") {
            continue;
        }
        if (!among(kind->needs, key) && !among(kind->may, key) && key != "on" && key != "color" && key != "mirror") {
            troubles.push_back(at + " can't have " + quoted(key));
            continue;
        }
        const auto within = [&](double low, double high, double& to) {
            to = value.number;
            return value.is_number() && value.number >= low && value.number <= high;
        };
        bool fine = true;
        if (key == "on") {
            constexpr std::string_view kPlaces[] = {"sides", "left", "right", "top"};
            const auto place = std::find(std::begin(kPlaces), std::end(kPlaces), value.text);
            fine = value.is_text() && place != std::end(kPlaces);
            part.on = fine ? static_cast<PaintPart::On>(place - std::begin(kPlaces)) : part.on;
        } else if (key == "at" || key == "from") {
            fine = spot_in(value, part.at);
        } else if (key == "to") {
            fine = spot_in(value, part.to);
        } else if (key == "size") {
            fine = spot_in(value, part.size) && part.size.x > 0.0 && part.size.y > 0.0;
        } else if (key == "points") {
            fine = value.is_list() && value.items.size() >= (part.is == PaintPart::Is::Line ? 2U : 3U) && value.items.size() <= kMostPoints;
            for (std::size_t k = 0; fine && k < value.items.size(); ++k) {
                fine = spot_in(value.items[k], part.points.emplace_back());
            }
        } else if (key == "width") {
            fine = within(kSayTall, kReach, part.width);
        } else if (key == "radius") {
            fine = within(kSayTall, kReach, part.radius);
        } else if (key == "height") {
            fine = within(kSayTall, kReach, part.height);
        } else if (key == "step") {
            fine = within(0.03, kReach, part.step);
        } else if (key == "turn") {
            fine = within(-360.0, 360.0, part.turn);
            part.turn *= kPi / 180.0;
        } else if (key == "say") {
            part.say = value.is_text() ? clean_text(value.text, kMostSay) : "";
            fine = !part.say.empty();
        } else if (key == "font") {
            fine = value.is_text() && (value.text == "slab" || value.text == "narrow");
            part.font = value.text == "narrow" ? 1 : 0;
        } else if (key == "file") {
            fine = value.is_text() && is_picture(value.text);
            part.file = value.text;
        } else if (key == "color") {
            fine = value.is_text() && read_color(value.text, part.color);
        } else if (key == "edge") {
            fine = value.is_text() && read_color(value.text, part.edge);
            part.edged = fine;
        } else if (key == "mirror") {
            fine = value.is == Json::Is::Bool;
            part.mirror = value.yes;
        }
        if (!fine) {
            troubles.push_back(at + ": \"" + key + "\" can't be " + (value.is_text() ? quoted(value.text) : value.is_number() ? said(value.number) : "that"));
        }
    }
    return part;
}

bool read_paint(const std::string& text, PaintJob& job, Troubles& troubles) {
    Json all;
    if (!begin(text, all, troubles)) {
        return false;
    }
    only(all, {"name", "about", "price", "parts", "comment"}, "a paint job", troubles);
    job.name = text_in(all, "name", kMostModName);
    if (job.name.empty()) {
        troubles.push_back("the paint job needs a \"name\"");
    }
    job.about = text_in(all, "about", kMostAbout);
    job.price = price_in(all, job.price, 0.0, 1e6, troubles);
    const Json* const parts = all.find("parts");
    if (parts == nullptr || !parts->is_list() || parts->items.empty() || parts->items.size() > kMostParts) {
        troubles.push_back("\"parts\" must be a list of 1 to " + std::to_string(kMostParts) + " parts");
    } else {
        for (std::size_t i = 0; i < parts->items.size() && troubles.size() < kMostTroubles; ++i) {
            job.parts.push_back(read_part(parts->items[i], "part " + std::to_string(i + 1), troubles));
            job.numbered = job.numbered || job.parts.back().is == PaintPart::Is::Number || job.parts.back().say.find("{number}") != std::string::npos;
        }
    }
    return troubles.empty();
}

// --- Accessories --------------------------------------------------------------------

constexpr double kGearReach = 8.0;              // m from its mount
constexpr std::size_t kMostCorners = 24000;     // of all its parts
constexpr Range kEffects[] = {{"weight", 0.0, 10000.0}, {"power", 0.0, 50.0}, {"grip", 0.1, 10.0}, {"drag", 0.0, 20.0}, {"body", 0.1, 10.0}};
const char* const kMountKeys[] = {"roof", "hood", "trunk", "front", "rear", "sides"};
const char* const kLookKeys[] = {"matte", "chrome", "paint", "lamp"};

bool point_in(const Json& from, double reach, Vec3& to) {
    if (!from.is_list() || from.items.size() != 3) {
        return false;
    }
    for (const Json& each : from.items) {
        if (!each.is_number() || !(std::abs(each.number) <= reach)) {
            return false;
        }
    }
    to = {from.items[0].number, from.items[1].number, from.items[2].number};
    return true;
}

struct GearKind {
    const char* name;
    GearPart::Is is;
    std::vector<std::string> needs, may;
};
const std::vector<GearKind>& gear_kinds() {
    using Is = GearPart::Is;
    static const std::vector<GearKind> all = {{"box", Is::Box, {"size"}, {"at", "turn"}}, {"ball", Is::Ball, {"size"}, {"at", "turn"}},
        {"cylinder", Is::Cylinder, {"radius", "height"}, {"top", "at", "turn"}}, {"pipe", Is::Pipe, {"points", "radius"}, {}},
        {"plate", Is::Plate, {"points"}, {"thick"}}, {"text", Is::Text, {"say", "height"}, {"at", "turn"}}};
    return all;
}

GearPart read_gear_part(const Json& from, const std::string& where, Troubles& troubles) {
    GearPart part;
    const Json* const is = from.is_map() ? from.find("is") : nullptr;
    const auto& kinds = gear_kinds();
    const auto kind = std::find_if(kinds.begin(), kinds.end(), [&](const GearKind& each) { return is != nullptr && is->is_text() && is->text == each.name; });
    if (kind == kinds.end()) {
        std::vector<std::string> names;
        for (const GearKind& each : kinds) {
            names.emplace_back(each.name);
        }
        troubles.push_back(where + " needs an \"is\": " + listed(names));
        return part;
    }
    part.is = kind->is;
    const std::string at = where + " (" + kind->name + ")";
    for (const std::string& key : kind->needs) {
        if (from.find(key) == nullptr) {
            troubles.push_back(at + " needs \"" + key + "\"");
        }
    }
    if (const Json* const look = from.find("look")) {
        const auto one = std::find_if(std::begin(kLookKeys), std::end(kLookKeys), [&](const char* each) { return look->is_text() && look->text == each; });
        if (one == std::end(kLookKeys)) {
            troubles.push_back(at + ": \"look\" must be one of: " + listed(kLookKeys));
        } else {
            part.look = static_cast<GearLook>(one - std::begin(kLookKeys));
        }
    }
    constexpr Rgba kPlain[] = {{42, 42, 42, 255}, {200, 200, 204, 255}, {255, 255, 255, 255}, {255, 176, 32, 255}};
    part.color = kPlain[static_cast<std::size_t>(part.look)];
    double glow = 0.6;
    const auto among = [](const std::vector<std::string>& list, const std::string& key) { return std::find(list.begin(), list.end(), key) != list.end(); };
    for (std::size_t i = 0; i < from.keys.size() && troubles.size() < kMostTroubles; ++i) {
        const std::string& key = from.keys[i];
        const Json& value = from.items[i];
        if (key == "is" || key == "comment" || key == "look") {
            continue;
        }
        if (!among(kind->needs, key) && !among(kind->may, key) && key != "color" && key != "glow" && key != "mirror") {
            troubles.push_back(at + " can't have " + quoted(key));
            continue;
        }
        const auto within = [&](double low, double high, double& to) {
            to = value.number;
            return value.is_number() && value.number >= low && value.number <= high;
        };
        bool fine = true;
        if (key == "at") {
            fine = point_in(value, kGearReach, part.at);
        } else if (key == "turn") {
            fine = point_in(value, 3600.0, part.turn);
            part.turn = part.turn * (kPi / 180.0);
        } else if (key == "size") {
            fine = point_in(value, kGearReach, part.size) && std::min({part.size.x, part.size.y, part.size.z}) >= 0.002;
        } else if (key == "radius") {
            fine = within(0.002, 3.0, part.radius);
        } else if (key == "thick") {
            fine = within(0.002, 3.0, part.thick);
        } else if (key == "top") {
            fine = within(0.0, 3.0, part.top);
        } else if (key == "height") {
            fine = within(0.002, kGearReach, part.height);
        } else if (key == "points") {
            fine = value.is_list() && value.items.size() >= (part.is == GearPart::Is::Pipe ? 2U : 3U) && value.items.size() <= kMostPoints;
            for (std::size_t k = 0; fine && k < value.items.size(); ++k) {
                fine = point_in(value.items[k], kGearReach, part.points.emplace_back()) && (k == 0 || (part.points[k] - part.points[k - 1]).length() > 0.001);
            }
        } else if (key == "say") {
            part.say = value.is_text() ? clean_text(value.text, kMostSay) : "";
            fine = !part.say.empty();
        } else if (key == "color") {
            fine = value.is_text() && read_color(value.text, part.color);
        } else if (key == "glow") {
            fine = within(0.0, 1.0, glow);
        } else if (key == "mirror") {
            fine = value.is == Json::Is::Bool;
            part.mirror = value.yes;
        }
        if (!fine) {
            troubles.push_back(at + ": \"" + key + "\" can't be " + (value.is_text() ? quoted(value.text) : value.is_number() ? said(value.number) : "that"));
        }
    }
    part.color.a = part.look == GearLook::Lamp ? static_cast<std::uint8_t>(std::lround(std::clamp(glow, 0.0, 1.0) * 255.0)) : 255;
    return part;
}

bool read_gear(const std::string& text, Gear& it, Troubles& troubles) {
    Json all;
    if (!begin(text, all, troubles)) {
        return false;
    }
    only(all, {"name", "mount", "about", "price", "parts", "effect", "loosens", "drops", "stretch", "model", "comment"}, "an accessory", troubles);
    it.name = text_in(all, "name", kMostModName);
    if (it.name.empty()) {
        troubles.push_back("the accessory needs a \"name\"");
    }
    it.about = text_in(all, "about", kMostAbout);
    it.price = price_in(all, it.price, 0.0, 1e6, troubles);
    const Json* const mount = all.find("mount");
    const auto place = std::find_if(std::begin(kMountKeys), std::end(kMountKeys), [&](const char* each) { return mount != nullptr && mount->is_text() && mount->text == each; });
    if (place == std::end(kMountKeys)) {
        troubles.push_back("\"mount\" must be one of: " + listed(kMountKeys));
    } else {
        it.mount = static_cast<Mount>(place - std::begin(kMountKeys));
    }
    const Numbers effect = numbers_in(all, "effect", kEffects, troubles, nullptr, "an accessory");
    it.weight = effect.or_else("weight", 0.0);
    it.power = effect.or_else("power", 1.0);
    it.grip = effect.or_else("grip", 1.0);
    it.drag = effect.or_else("drag", 0.0);
    it.body = effect.or_else("body", 1.0);
    for (const auto& [key, to] : {std::pair{"loosens", &it.loosens}, {"drops", &it.drops}}) {
        if (const Json* const value = all.find(key)) {
            if (!value->is_number() || value->number < 0.0 || value->number > 100.0) {
                troubles.push_back(quoted(key) + " must be a number from 0 to 100");
            } else {
                *to = value->number;
            }
        }
    }
    if (const Json* const stretch = all.find("stretch")) {
        if (stretch->is != Json::Is::Bool) {
            troubles.push_back("\"stretch\" must be true or false");
        }
        it.stretch = stretch->yes;
    }
    const Json* const parts = all.find("parts");
    if (all.find("model") != nullptr) {
        if (parts == nullptr) {
            troubles.push_back("it's only a model, and this game can't show those: it needs \"parts\" as well");
            return false;
        }
        it.notes.push_back("its model isn't shown, but its parts are");
    }
    if (parts == nullptr || !parts->is_list() || parts->items.empty() || parts->items.size() > kMostParts) {
        troubles.push_back("\"parts\" must be a list of 1 to " + std::to_string(kMostParts) + " parts");
    } else {
        for (std::size_t i = 0; i < parts->items.size() && troubles.size() < kMostTroubles; ++i) {
            it.parts.push_back(read_gear_part(parts->items[i], "part " + std::to_string(i + 1), troubles));
            it.numbered = it.numbered || it.parts.back().say.find("{number}") != std::string::npos;
        }
    }
    if (troubles.empty() && shape_of(it, car_setup(BodyStyle::Sedan), {}, 88).corners() > kMostCorners) {
        troubles.push_back("it's made of too much: leave out some parts, or some of the letters");
    }
    return troubles.empty();
}

// --- All there are ----------------------------------------------------------------

ModKey sum_of(ModKind kind, const std::string& id, const std::string& text) {
    ModKey sum = 14695981039346656037ULL + static_cast<ModKey>(kind);
    for (const std::string* const each : {&id, &text}) {
        for (const char letter : *each) {
            sum = (sum ^ static_cast<unsigned char>(letter)) * 1099511628211ULL;
        }
        sum = (sum ^ 0xffU) * 1099511628211ULL;
    }
    return sum == 0 ? 1 : sum;
}

// Nothing ever leaves it, so that what's been handed out stays good.
template <class Made>
class Shelf {
public:
    explicit Shelf(ModKind kind) : kind_(kind) {}

    template <class Read>
    int admit(const std::string& id, const std::string& text, Troubles& troubles, Read read) {
        if (id.empty() || id.size() > kMostModId || clean_text(id, static_cast<int>(kMostModId)) != id) {
            troubles.push_back("it has no proper name");
            return -1;
        }
        const ModKey key = sum_of(kind_, id, text);
        if (const int known = find(key); known >= 0) {
            return known;
        }
        Made made;
        made.id = id;
        made.text = text;
        if (!read(text, made, troubles)) {
            return -1;
        }
        const std::unique_lock hold(lock_);
        if (const auto at = numbers_.find(key); at != numbers_.end()) {
            return at->second;
        }
        if (all_.size() >= static_cast<std::size_t>(kMostRecipes)) {
            troubles.push_back("there are too many already");
            return -1;
        }
        all_.push_back(std::move(made));
        keys_.push_back(key);
        numbers_[key] = static_cast<int>(all_.size()) - 1;
        return static_cast<int>(all_.size()) - 1;
    }
    const Made* get(int number) const {
        const std::shared_lock hold(lock_);
        return number >= 0 && number < static_cast<int>(all_.size()) ? &all_[static_cast<std::size_t>(number)] : nullptr;
    }
    int find(ModKey key) const {
        const std::shared_lock hold(lock_);
        const auto at = numbers_.find(key);
        return at == numbers_.end() ? -1 : at->second;
    }
    ModKey key(int number) const {
        const std::shared_lock hold(lock_);
        return number >= 0 && number < static_cast<int>(keys_.size()) ? keys_[static_cast<std::size_t>(number)] : 0;
    }
    int count() const {
        const std::shared_lock hold(lock_);
        return static_cast<int>(all_.size());
    }

private:
    ModKind kind_;
    mutable std::shared_mutex lock_;
    std::deque<Made> all_;
    std::deque<ModKey> keys_;
    std::unordered_map<ModKey, int> numbers_;
};

struct OwnJob {
    const char* id;
    const char* text;
};
constexpr OwnJob kOwnJobs[] = {
#include "paint_jobs.inc"
};
constexpr OwnJob kOwnGear[] = {
#include "gear.inc"
};

Shelf<ModCar>& cars() {
    static Shelf<ModCar> all(ModKind::Car);
    return all;
}
Shelf<PaintJob>& jobs() {
    static Shelf<PaintJob> all(ModKind::Paint);
    static const bool filled = [] {
        for (const OwnJob& each : kOwnJobs) {
            Troubles troubles;
            all.admit(each.id, each.text, troubles, read_paint);
        }
        return true;
    }();
    static_cast<void>(filled);
    return all;
}

Shelf<Gear>& gears() {
    static Shelf<Gear> all(ModKind::Gear);
    static const bool filled = [] {
        for (const OwnJob& each : kOwnGear) {
            Troubles troubles;
            all.admit(each.id, each.text, troubles, read_gear);
        }
        return true;
    }();
    static_cast<void>(filled);
    return all;
}

}  // namespace

bool read_color(const std::string& from, Rgba& to) {
    std::string word;
    for (const char c : from.substr(0, 40)) {
        if (c != ' ' && c != '_') {
            word.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c);
        }
    }
    const auto named = std::find_if(std::begin(kColors), std::end(kColors), [&](const Named& each) { return word == each.name; });
    if (named != std::end(kColors)) {
        to = {static_cast<std::uint8_t>(named->rgb >> 16), static_cast<std::uint8_t>(named->rgb >> 8 & 255U), static_cast<std::uint8_t>(named->rgb & 255U), 255};
        return true;
    }
    if (!word.empty() && word.front() == '#') {
        word.erase(0, 1);
    }
    const std::size_t each = word.size() == 3 || word.size() == 4 ? 1 : 2;
    if (word.size() != 3 && word.size() != 4 && word.size() != 6 && word.size() != 8) {
        return false;
    }
    std::array<std::uint8_t, 4> parts{255, 255, 255, 255};
    for (std::size_t i = 0; i < word.size(); ++i) {
        const char c = word[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) {
            return false;
        }
        std::uint8_t& part = parts[i / each];
        part = static_cast<std::uint8_t>(each == 1 ? digit * 17 : i % 2 == 0 ? digit * 16 : part + digit);
    }
    to = {parts[0], parts[1], parts[2], parts[3]};
    return to.a > 0;
}

int admit_car(const std::string& id, const std::string& text, Troubles& troubles) {
    const int number = cars().admit(id, text, troubles, read_car);
    if (number < 0) {
        return -1;
    }
    return kOurStyles + number;
}
int admit_paint(const std::string& id, const std::string& text, Troubles& troubles) { return jobs().admit(id, text, troubles, read_paint); }

const ModCar* mod_car(int style) { return style < kOurStyles ? nullptr : cars().get(style - kOurStyles); }
const PaintJob* paint_job(int number) { return number < 0 ? nullptr : jobs().get(number); }
int admit_gear(const std::string& id, const std::string& text, Troubles& troubles) { return gears().admit(id, text, troubles, read_gear); }
const Gear* gear(int number) { return number < 0 ? nullptr : gears().get(number); }
int own_gear() { return static_cast<int>(std::size(kOwnGear)); }
int own_paint_jobs() { return static_cast<int>(std::size(kOwnJobs)); }

BodyStyle built_on(BodyStyle style) {
    if (const ModCar* mod = mod_car(static_cast<int>(style))) {
        return mod->base;
    }
    return static_cast<int>(style) >= 0 && static_cast<int>(style) < kOurStyles ? style : BodyStyle::Sedan;
}

ModKey key_of(ModKind kind, int number) { return kind == ModKind::Car ? cars().key(number - kOurStyles) : kind == ModKind::Gear ? gears().key(number) : jobs().key(number); }

int find_mod(ModKind kind, ModKey key) {
    const int number = kind == ModKind::Car ? cars().find(key) : kind == ModKind::Gear ? gears().find(key) : jobs().find(key);
    return number < 0 ? -1 : kind == ModKind::Car ? kOurStyles + number : number;
}

bool recipe_of(ModKind kind, int number, std::string& id, std::string& text) {
    const auto give = [&](const auto* it) {
        if (it == nullptr) {
            return false;
        }
        id = it->id;
        text = it->text;
        return true;
    };
    return kind == ModKind::Car ? give(mod_car(number)) : kind == ModKind::Gear ? give(gear(number)) : give(paint_job(number));
}

int admit(ModKind kind, const std::string& id, const std::string& text, Troubles& troubles) {
    return kind == ModKind::Car ? admit_car(id, text, troubles) : kind == ModKind::Gear ? admit_gear(id, text, troubles) : admit_paint(id, text, troubles);
}

ModKey key_for(ModKind kind, const std::string& id, const std::string& text) { return sum_of(kind, id, text); }

bool room_for_theirs(ModKind kind) {
    const int count = kind == ModKind::Car ? cars().count() : kind == ModKind::Gear ? gears().count() : jobs().count();
    return count < kMostRecipes * 3 / 4;
}

std::string tidy_id(const std::string& raw) {
    std::string out;
    for (const char c : raw.substr(0, 36)) {
        const char low = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        out.push_back((low >= 'a' && low <= 'z') || (low >= '0' && low <= '9') || low == '-' || low == '_' ? low : '-');
    }
    return out.empty() ? "mod" : out;
}

}  // namespace dh::port
