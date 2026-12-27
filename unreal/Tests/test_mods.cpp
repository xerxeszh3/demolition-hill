// SPDX-License-Identifier: GPL-3.0-or-later
// Mods: reading recipes, good and bad, what the cars from them drive like, and
// the sheets that paint jobs are drawn on. With a folder's name it leaves the
// sheets of our own jobs there, to look at.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

#include "dh/port/gear.hpp"
#include "dh/port/json.hpp"
#include "dh/port/mods.hpp"
#include "dh/port/paint_sheet.hpp"
#include "dh/port/people.hpp"
#include "dh/port/sound.hpp"
#include "dh/port/wreck.hpp"
#include "dh/port/zip.hpp"
#include "test_body.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

constexpr double kStep = 1.0 / 120.0;
constexpr int kDirt = 1;
int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

struct Dice {
    std::uint32_t state;
    double roll(double low, double high) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return low + (high - low) * (state / 4294967296.0);
    }
};

std::string all_of(const Troubles& troubles) {
    std::string out;
    for (const std::string& each : troubles) {
        out += (out.empty() ? "" : "; ") + each;
    }
    return out;
}

// Whether it's turned down, and says why with these words in it.
void turned_down(ModKind kind, const std::string& text, const std::string& says) {
    Troubles troubles;
    const int number = admit(kind, "test", text, troubles);
    check(number < 0 && all_of(troubles).find(says) != std::string::npos, text.substr(0, 90) + " should be told " + says + ", not \"" + all_of(troubles) + "\"");
}

int taken(ModKind kind, const std::string& id, const std::string& text) {
    Troubles troubles;
    const int number = admit(kind, id, text, troubles);
    check(number >= 0 && troubles.empty(), id + " is turned down: " + all_of(troubles));
    return number;
}

void test_json() {
    Json it;
    std::string trouble;
    check(read_json("\xef\xbb\xbf {\"a\": [1, -2.5e2, true, null], \"b\": \"x\\n\\u00e9\\ud83d\\ude00\"} ", it, trouble) && it.is_map() && it.items.size() == 2, "plain JSON: " + trouble);
    check(it.find("a") != nullptr && it.find("a")->items[1].number == -250.0 && it.find("a")->items[2].yes && it.find("c") == nullptr, "what's in it");
    check(it.find("b") != nullptr && it.find("b")->text == "x\n\xc3\xa9\xf0\x9f\x98\x80", "letters");
    for (const std::string& bad : {std::string(""), std::string("{"), std::string("[1,]"), std::string("{\"a\" 1}"), std::string("{a: 1}"), std::string("[1] 2"), std::string("\"a"), std::string("\"\\x\""), std::string("\"\\ud800\""),
             std::string("[1e999]"), std::string("-inf"), std::string("nan"), std::string("{\"a\":1,\"a\":2}"), std::string("\"\xff\""), std::string(200, '['), std::string("\"a\nb\""), std::string("tru")}) {
        check(!read_json(bad, it, trouble) && !trouble.empty(), "bad JSON gets through: " + bad.substr(0, 20));
    }
    check(!read_json("{\n\"a\": 1,\n\"b\" 2}", it, trouble) && trouble.rfind("line 3", 0) == 0, "which line it's in: " + trouble);
    std::string many = "[";
    for (int i = 0; i < 50000; ++i) {
        many += "1,";
    }
    check(!read_json(many + "1]", it, trouble), "far too much");
    check(clean_text("  a\tb\xff\xc2\x85\xc3\xa9  ", 10) == "ab\xc3\xa9" && clean_text("abcdef", 3) == "abc", "clean text");
}

void test_colors() {
    Rgba it;
    check(read_color("#b0281c", it) && it == Rgba{0xb0, 0x28, 0x1c, 255}, "a colour");
    check(read_color("#B0281C80", it) && it.a == 0x80, "a thin one");
    check(read_color("#f80", it) && it == Rgba{255, 0x88, 0, 255}, "a short one");
    check(read_color("Dark Red", it) && it.r == 0x8b, "a name");
    for (const char* const bad : {"", "#", "#12", "#12345", "#gggggg", "reddish", "#ffffff00"}) {
        check(!read_color(bad, it), std::string("not a colour: ") + bad);
    }
}

const char* const kHearse = R"({"name": "Long one", "base": "wagon", "about": "Slow.", "price": 1500, "engine": "straight_six", "wheels": "cover",
    "size": {"length": 5.9, "wheelbase": 3.3}, "shape": {"cabin": {"height": 0.68, "quarter": 0.5}, "finish": 1.0}, "drive": {"mass": 2450, "power": 1.05, "body": 1.2}})";
const char* const kTiny = R"({"name": "Tiny", "base": "hatch", "size": {"length": 3.0, "width": 1.5, "wheelbase": 1.9, "track": 1.25, "wheel_radius": 0.26},
    "drive": {"mass": 520, "power": 0.4, "brakes": 0.35, "tires": 14}})";
const char* const kMonster = R"({"name": "Monster", "base": "suv", "size": {"wheel_radius": 0.75, "wheel_width": 0.6, "track": 2.5, "lift": 0.35},
    "drive": {"mass": 3600, "power": 3.5, "brakes": 2.5, "body": 1.4, "firm": 0.8, "lean": 3.0, "slip": 0.5}})";
const char* const kBus = R"({"name": "Bus", "base": "van", "size": {"length": 10.5, "width": 2.4, "wheelbase": 5.6, "wheel_radius": 0.48, "lift": 0.1}, "shape": {"cabin": {"height": 1.5}},
    "drive": {"mass": 7500, "power": 3.2, "brakes": 4.0, "body": 1.6, "lean": 2.5, "height": 0.35}, "physics": {"max_steer_deg": 45}})";
const char* const kPlain = R"({"name": "Plain", "base": "coupe"})";

// It settles on its wheels, pulls away, turns and stops, right way up.
void drive(int style, bool strict) {
    const CarSetup setup = car_setup(static_cast<BodyStyle>(style));
    const std::string who = setup.name;
    TestCar car(static_cast<BodyStyle>(style), kDirt);
    Pose start;
    start.origin = {0.0, ride_height(setup), 0.0};
    car.place(start);
    const auto go = [&](double seconds, double throttle, double brake, double steer) {
        double lean = 1.0;
        for (int i = 0; i < static_cast<int>(seconds / kStep); ++i) {
            vehicle::DriverInput keys;
            keys.throttle = throttle;
            keys.brake = brake;
            keys.steer = steer;
            car.tick(keys, kStep);
            lean = std::min(lean, car.body.pose.up.y);
        }
        return lean;
    };
    const auto speed = [&] { return car.body.linear_velocity.length(); };
    // How hard it pulls for its weight, against the sedan: a strong light one creeps at idle.
    const CarSetup sedan = car_setup(BodyStyle::Sedan);
    const auto pulls = [](const CarSetup& it) { return it.params.engine.torque_scale * it.params.gearbox.final_drive * it.params.gearbox.forward_ratios[0] / (it.mass * it.params.wheel_radius); };
    const double pull = pulls(setup) / pulls(sedan);
    const double settled = go(4.0, 0.0, 0.0, 0.0);
    int down = 0;
    for (const WheelHit& hit : car.hits) {
        down += hit.hit ? 1 : 0;
    }
    check(std::isfinite(speed()) && settled > 0.9 && speed() < (strict ? 0.3 : 5.0) && down == 4, who + " doesn't settle: up " + std::to_string(settled) + ", " + std::to_string(speed()) + " m/s, " + std::to_string(down) + " wheels, " + std::to_string(setup.mass) + " kg, pulls " + std::to_string(pull));
    const double off = car.body.pose.origin.y - ride_height(setup);
    check(std::abs(off) < (strict ? 0.08 : 0.2), who + " stands " + std::to_string(off) + " m from where it was put");
    // Clear of the ground, and not on stilts.
    const double clear = car.body.pose.origin.y - 0.35;
    check(clear > -0.05 && (!strict || clear < 1.2), who + "'s floor is " + std::to_string(clear) + " m up");
    double turned = 0.0;
    if (setup.params.engine.torque_scale > 0.1) {
        go(4.0, 1.0, 0.0, 0.0);
        const double fast = speed();
        check(!strict || fast > 5.0, who + " reaches " + std::to_string(fast) + " m/s in four seconds");
        check(std::isfinite(fast) && fast < 90.0, who + " does " + std::to_string(fast) + " m/s");
        const double before = car.yaw();
        const double lean = go(1.5, 0.3, 0.0, 0.6);
        turned = std::abs(std::remainder(car.yaw() - before, 360.0));
        check(!strict || (lean > 0.75 && turned > 15.0), who + " turns " + std::to_string(turned) + " degrees, up " + std::to_string(lean));
    }
    const double was = speed();
    double slowest = was;
    for (int i = 0; i < 12; ++i) {  // then it backs up
        go(0.5, 0.0, 1.0, 0.0);
        slowest = std::min(slowest, speed());
    }
    check(std::isfinite(speed()) && (!strict || slowest < 1.5), who + " never does less than " + std::to_string(slowest) + " m/s of " + std::to_string(was));
    if (strict) {
        std::printf("%-10s %5.0f kg, %.1f m: turned %.0f degrees\n", who.c_str(), setup.mass, setup.lower.size.z, turned);
    }
}

void test_cars() {
    for (const auto& [id, text] : {std::pair{"mod/long", kHearse}, {"mod/tiny", kTiny}, {"mod/monster", kMonster}, {"mod/bus", kBus}, {"mod/plain", kPlain}}) {
        const int style = taken(ModKind::Car, id, text);
        if (style < 0) {
            continue;
        }
        const ModCar* const mod = mod_car(style);
        const CarSetup setup = car_setup(static_cast<BodyStyle>(style));
        check(mod != nullptr && style >= static_cast<int>(BodyStyle::Count) && setup.name == mod->name, std::string(id) + "'s name");
        check(setup.lower.size.z <= 6.0 && setup.lower.size.x <= 2.2, std::string(id) + " doesn't fit on the grid");
        double before = -1e9;
        for (double z = -3.0; z <= 3.0; z += 0.05) {
            const double at = setup.fit.at({0.0, 0.0, z}).z;
            check(at > before, std::string(id) + " is folded over");
            before = at;
        }
        for (const double axle : {-1.5, 1.5}) {
            check(std::abs(setup.fit.at({0.0, 0.0, axle}).z - setup.params.wheelbase * (axle < 0.0 ? -0.5 : 0.5)) < 1e-6, std::string(id) + "'s arches aren't over its wheels");
        }
        const auto pieces = pieces_of(static_cast<BodyStyle>(style));
        check(pieces.size() == pieces_of(mod->base).size(), std::string(id) + "'s pieces");
        for (const PieceSpec& each : pieces) {
            check(std::abs(each.hinge.z) < setup.lower.size.z * 0.5 + 0.2, std::string(id) + "'s " + each.name + " hangs in the air");
        }
        const Seat seat = seat_of(static_cast<BodyStyle>(style));
        check(std::abs(seat.hips.z) < setup.lower.size.z * 0.4 && std::abs(seat.hips.x) < setup.lower.size.x * 0.5, std::string(id) + "'s driver sits outside");
        Wreck wreck(setup, static_cast<BodyStyle>(style), 3);
        wreck.touch(1, {0.0, 0.0, -setup.lower.size.z * 0.5}, {0.0, 0.0, 1.0}, 20000.0);
        for (int i = 0; i < 60; ++i) {
            wreck.step(1.0 / 60.0, {}, {}, 0.0, -0.7);
        }
        check(wreck.health(dh::damage::kFront) < 100.0 && wreck.health(dh::damage::kRear) == 100.0, std::string(id) + "'s nose doesn't take the hit");
        drive(style, true);
    }
    // One of ours with nothing changed drives as ours does.
    const int plain = find_mod(ModKind::Car, key_of(ModKind::Car, taken(ModKind::Car, "mod/plain", kPlain)));
    const CarSetup ours = car_setup(BodyStyle::Coupe), same = car_setup(static_cast<BodyStyle>(plain));
    check(std::abs(ours.mass - same.mass) < 1e-9 && std::abs(ours.params.suspension.spring_rate - same.params.suspension.spring_rate) < 1e-6 && std::abs(ours.mount_height - same.mount_height) < 1e-9 &&
              std::abs(ours.inertia_yy - same.inertia_yy) < ours.inertia_yy * 0.02 && std::abs(ours.fragility - same.fragility) < 1e-9 && std::abs(ours.params.wheel_inertia - same.params.wheel_inertia) < 1e-9,
          "a mod that changes nothing changes something");
    check(ours.fit.at({0.7, 0.9, 1.1}).z == 1.1 && !ours.fit.stretched && same.fit.stretched, "ours is stretched");
    check(built_on(static_cast<BodyStyle>(plain)) == BodyStyle::Coupe && built_on(BodyStyle::Van) == BodyStyle::Van && built_on(static_cast<BodyStyle>(9999)) == BodyStyle::Sedan, "what it's built on");
    check(std::string(car_setup(static_cast<BodyStyle>(9999)).name) == "Sedan" && mod_car(9999) == nullptr && mod_car(0) == nullptr && mod_car(-1) == nullptr, "a car that isn't there");
    const int six = taken(ModKind::Car, "mod/long", kHearse);
    check(engine_for(static_cast<BodyStyle>(six), 1).voice.cylinders == 6 && engine_for(static_cast<BodyStyle>(six), 9).voice.cylinders == 6, "the engine it asks for");
    check(!mod_car(taken(ModKind::Car, "mod/bus", kBus))->notes.empty(), "nobody's told that the bus is shorter");
}

void test_any_car() {
    Dice dice{77};
    const char* const bases[] = {"sedan", "coupe", "wagon", "hatch", "van", "muscle", "fleet", "wedge", "econobox", "cruiser", "compact", "minivan", "midsize", "suv"};
    for (int i = 0; i < 120; ++i) {
        const double mass = 300.0 * std::pow(40.0, dice.roll(0.0, 1.0));
        char text[900];
        std::snprintf(text, sizeof text,
                      R"({"name":"Any %d","base":"%s","size":{"length":%.2f,"width":%.2f,"wheelbase":%.2f,"track":%.2f,"wheel_radius":%.2f,"lift":%.2f},"shape":{"cabin":{"height":%.2f}},)"
                      R"("drive":{"mass":%.0f,"power":%.2f,"brakes":%.2f,"body":%.2f,"firm":%.2f,"lean":%.2f,"height":%.2f,"balance":%.2f,"tires":%.1f,"final":%.2f,"gears":%d}})",
                      i, bases[i % 14], dice.roll(2.6, 14.0), dice.roll(1.2, 3.6), dice.roll(1.0, 6.0), dice.roll(0.8, 3.0), dice.roll(0.2, 1.0), dice.roll(-0.1, 0.8), dice.roll(0.2, 4.0), mass, mass / 1900.0 * dice.roll(0.3, 2.5),
                      mass / 1900.0 * dice.roll(0.5, 2.0), dice.roll(0.1, 10.0), dice.roll(0.5, 4.0), dice.roll(0.3, 6.0), dice.roll(-0.3, 0.2), dice.roll(-2.0, 2.0), dice.roll(2.0, 40.0), dice.roll(1.5, 8.0), 3 + i % 2);
        const int style = taken(ModKind::Car, "any/" + std::to_string(i), text);
        if (style >= 0) {
            drive(style, false);
        }
    }
}

void test_bad_recipes() {
    turned_down(ModKind::Car, "[]", "must hold one");
    turned_down(ModKind::Car, "{}", "needs a \"name\"");
    turned_down(ModKind::Car, R"({"name":"X","base":"tank"})", "\"base\" must be one of");
    turned_down(ModKind::Car, R"({"name":"X","size":{"length":99}})", "from 2.6 to 14");
    turned_down(ModKind::Car, R"({"name":"X","drive":{"mas":900}})", "\"drive.mas\" isn't something");
    turned_down(ModKind::Car, R"({"name":"X","drive":{"mass":"heavy"}})", "must be a number");
    turned_down(ModKind::Car, R"({"name":"X","colour":"red"})", "\"colour\" isn't something");
    turned_down(ModKind::Car, R"({"name":"X","engine":"jet"})", "\"engine\" must be one of");
    turned_down(ModKind::Car, R"({"name":"X","model":"../../secret.glb"})", "beside this one");
    turned_down(ModKind::Car, R"({"name":"X","physics":{"locked_differential":3}})", "true or false");
    turned_down(ModKind::Car, "{\"name\":\"" + std::string(40000, 'x') + "\"}", "too long");
    turned_down(ModKind::Paint, R"({"name":"X"})", "\"parts\" must be");
    turned_down(ModKind::Paint, R"({"name":"X","parts":[{"is":"blob"}]})", "part 1 needs an \"is\"");
    turned_down(ModKind::Paint, R"({"name":"X","parts":[{"is":"disc","at":[0,0]}]})", "needs \"radius\"");
    turned_down(ModKind::Paint, R"({"name":"X","parts":[{"is":"disc","at":[0,99],"radius":1}]})", "\"at\" can't be");
    turned_down(ModKind::Paint, R"({"name":"X","parts":[{"is":"picture","at":[0,0],"size":[1,1],"file":"..\\x.png"}]})", "\"file\" can't be");
    turned_down(ModKind::Paint, R"({"name":"X","parts":[{"is":"picture","at":[0,0],"size":[1,1],"file":"x.exe"}]})", "\"file\" can't be");
    turned_down(ModKind::Paint, R"({"name":"X","parts":[{"is":"text","at":[0,0],"height":1,"say":"A","color":"nope"}]})", "\"color\" can't be");
    Troubles troubles;
    check(admit(ModKind::Paint, "", R"({"name":"X","parts":[{"is":"disc","at":[0,0],"radius":1}]})", troubles) < 0, "a mod without an id");
    // Whatever is done to a file, it's read or turned down.
    Dice dice{5};
    int read = 0;
    for (int i = 0; i < 6000; ++i) {
        std::string text = i % 2 ? kHearse : R"({"name":"P","parts":[{"is":"text","say":"A{number}","at":[1,0.5],"height":0.3,"turn":10,"edge":"#000"},{"is":"line","on":"top","points":[[0,0],[1,1]],"width":0.1,"mirror":true}]})";
        for (int k = 0; k <= i % 3; ++k) {
            const auto at = static_cast<std::size_t>(dice.roll(0.0, static_cast<double>(text.size())));
            const int how = static_cast<int>(dice.roll(0.0, 3.0));
            if (how == 0) {
                text[at] = static_cast<char>(static_cast<int>(dice.roll(0.0, 256.0)));
            } else if (how == 1) {
                text.erase(at, static_cast<std::size_t>(dice.roll(1.0, 9.0)));
            } else {
                text.insert(at, 1, "{}[]\",:-9e."[static_cast<std::size_t>(dice.roll(0.0, 11.0))]);
            }
            if (text.empty()) {
                break;
            }
        }
        if (i % 40 < 2) {  // the shelf holds only so many
            Troubles why;
            const int number = admit(i % 2 ? ModKind::Car : ModKind::Paint, "fuzz", text, why);
            check((number >= 0) == why.empty(), "neither read nor turned down: " + text.substr(0, 60));
            read += number >= 0 ? 1 : 0;
        } else {
            Json it;
            std::string why;
            check(read_json(text, it, why) == why.empty(), "neither read nor turned down: " + text.substr(0, 60));
        }
    }
    std::printf("%d of 300 damaged recipes still made sense\n", read);
}

void test_keys() {
    const int first = taken(ModKind::Paint, "keys/a", R"({"name":"A","parts":[{"is":"disc","at":[1,1],"radius":1}]})");
    const int again = taken(ModKind::Paint, "keys/a", R"({"name":"A","parts":[{"is":"disc","at":[1,1],"radius":1}]})");
    const int other = taken(ModKind::Paint, "keys/a", R"({"name":"A","parts":[{"is":"disc","at":[1,1],"radius":2}]})");
    check(first == again && first != other && key_of(ModKind::Paint, first) != key_of(ModKind::Paint, other), "the same one twice is one");
    check(find_mod(ModKind::Paint, key_of(ModKind::Paint, first)) == first && find_mod(ModKind::Paint, 12345) == -1 && find_mod(ModKind::Paint, 0) == -1 && find_mod(ModKind::Car, key_of(ModKind::Paint, first)) == -1, "finding one by its key");
    check(key_of(ModKind::Car, 2) == 0 && key_of(ModKind::Paint, -1) == 0 && key_of(ModKind::Paint, 99999) == 0, "keys of what isn't there");
    std::string id, text;
    check(recipe_of(ModKind::Paint, other, id, text) && id == "keys/a" && text.find("\"radius\":2") != std::string::npos && !recipe_of(ModKind::Car, 0, id, text), "the recipe to send");
    check(tidy_id("My Mod.zip") == "my-mod-zip" && tidy_id("") == "mod" && tidy_id(std::string(99, 'a')).size() == 36, "tidy names");
}

Rgba dot(const Picture& sheet, double x, double y) {
    const auto at = (static_cast<std::size_t>(y * sheet.height) * static_cast<std::size_t>(sheet.width) + static_cast<std::size_t>(x * sheet.width)) * 4;
    return {sheet.rgba[at], sheet.rgba[at + 1], sheet.rgba[at + 2], sheet.rgba[at + 3]};
}
// Where on the sheet a point of the recipe is.
Rgba dot(const Picture& sheet, PaintPart::On band, double x, double y) {
    if (band == PaintPart::On::Top) {
        return dot(sheet, y / kPaintLong, kSheetTop + (1.0 - kSheetTop) * (x / kPaintWide + 0.5));
    }
    return dot(sheet, x / kPaintLong, (band == PaintPart::On::Right ? kSheetRight : 0.0) + kSheetRight * (1.0 - y / kPaintHigh));
}

void test_sheets(const char* folder) {
    using On = PaintPart::On;
    const auto drawn = [](const std::string& parts, int number = 7, const FindPicture& find = {}) {
        const int job = taken(ModKind::Paint, "sheet", "{\"name\":\"S\",\"parts\":[" + parts + "]}");
        return draw_job(*paint_job(std::max(job, 0)), number, 1024, 1024, find);
    };
    auto sheets = drawn(R"({"is":"shape","on":"left","points":[[0,0.2],[1,0.2],[1,0.6],[0,0.6]],"color":"#ff0000"},{"is":"disc","on":"right","at":[4,1],"radius":0.3,"color":"#00ff00"},{"is":"disc","on":"top","at":[0.5,2],"radius":0.2,"color":"#0000ff80","mirror":true})");
    check(sheets.size() == 11 && sheets.back().width == 1 && sheets.back().height == 1, "its smaller copies");
    const Picture& sheet = sheets.front();
    check(dot(sheet, On::Left, 0.5, 0.4) == Rgba{255, 0, 0, 255} && dot(sheet, On::Left, 1.2, 0.4).a == 0 && dot(sheet, On::Right, 0.5, 0.4).a == 0, "a shape on the left");
    check(dot(sheet, On::Right, 4.0, 1.0) == Rgba{0, 255, 0, 255} && dot(sheet, On::Left, 4.0, 1.0).a == 0, "a disc on the right");
    check(dot(sheet, On::Top, 0.5, 2.0).a == 128 && dot(sheet, On::Top, -0.5, 2.0).a == 128 && dot(sheet, On::Top, 0.0, 2.0).a == 0, "a thin one on top, twice");
    check(dot(sheet, On::Left, 1.03, 0.4).r > 200, "what's next to red is black");
    // An L reads the right way round from both sides: its foot points to the
    // tail on the left side and to the nose on the right.
    sheets = drawn(R"({"is":"text","say":"L","at":[2.7,0.8],"height":0.8,"color":"white"})");
    const auto inked = [&](On band, double from, double to) {
        int count = 0;
        for (double x = from; x < to; x += 0.01) {
            count += dot(sheets.front(), band, x, 0.46).a > 128 ? 1 : 0;
        }
        return count;
    };
    const auto high = [&](On band, double from, double to) {
        int count = 0;
        for (double x = from; x < to; x += 0.01) {
            count += dot(sheets.front(), band, x, 1.05).a > 128 ? 1 : 0;
        }
        return count;
    };
    check(inked(On::Left, 2.2, 3.2) > high(On::Left, 2.2, 3.2) + 8, "an L without a foot");
    check(high(On::Left, 2.2, 2.7) > high(On::Left, 2.7, 3.2) && high(On::Right, 2.2, 2.7) < high(On::Right, 2.7, 3.2), "letters the wrong way round");
    // Numbers, and an edge round them.
    const auto count_solid = [](const Picture& of) {
        int count = 0;
        for (std::size_t i = 3; i < of.rgba.size(); i += 4) {
            count += of.rgba[i] > 128 ? 1 : 0;
        }
        return count;
    };
    const int one = count_solid(drawn(R"({"is":"number","at":[2.7,0.8],"height":0.5})", 1).front()), three = count_solid(drawn(R"({"is":"number","at":[2.7,0.8],"height":0.5})", 888).front());
    const int said = count_solid(drawn(R"({"is":"text","say":"{number}","at":[2.7,0.8],"height":0.5})", 888).front()), edged = count_solid(drawn(R"({"is":"number","at":[2.7,0.8],"height":0.5,"edge":"black"})", 888).front());
    check(three > one * 3 && said == three && edged > three * 1.3, "numbers: " + std::to_string(one) + ", " + std::to_string(three) + ", " + std::to_string(said) + ", " + std::to_string(edged));
    // Checks cover half of where they are.
    const double half = count_solid(drawn(R"({"is":"checks","on":"left","from":[0,0],"to":[5.4,1.7],"step":0.1})").front()) / (1024.0 * 1024.0 * kSheetRight);
    check(std::abs(half - 0.5) < 0.02, "checks cover " + std::to_string(half));
    // A picture, turned, and one that isn't there.
    Picture photo;
    photo.width = 2;
    photo.height = 1;
    photo.rgba = {255, 0, 0, 255, 0, 0, 255, 255};
    const auto find = [&](const std::string& file) { return file == "p.png" ? &photo : nullptr; };
    sheets = drawn(R"({"is":"picture","on":"left","file":"p.png","at":[2,0.8],"size":[1,0.5]},{"is":"picture","on":"top","file":"gone.png","at":[0,2],"size":[1,1]})", 7, find);
    check(dot(sheets.front(), On::Left, 1.6, 0.8).r > 240 && dot(sheets.front(), On::Left, 2.4, 0.8).b > 240 && dot(sheets.front(), On::Top, 0.0, 2.0).a == 0, "a picture");
    sheets = drawn(R"({"is":"picture","on":"left","file":"p.png","at":[2,0.8],"size":[1,0.5],"turn":180})", 7, find);
    check(dot(sheets.front(), On::Left, 1.6, 0.8).b > 240, "a picture upside down");

    check(own_paint_jobs() == 10, "our own paint jobs");
    for (int i = 0; i < own_paint_jobs(); ++i) {
        const PaintJob* const job = paint_job(i);
        check(job != nullptr && !job->about.empty(), "our paint job " + std::to_string(i));
        if (job == nullptr) {
            continue;
        }
        const Picture mine = draw_job(*job, 47, 2048, 1024, {}).front();
        const double covered = count_solid(mine) / (2048.0 * 1024.0);
        std::printf("%-15s covers %.0f%%\n", job->name.c_str(), covered * 100.0);
        check(covered > 0.02, job->name + " can't be seen");
        if (folder != nullptr) {
            // On a green car, as a picture that any program opens.
            std::ofstream out(std::string(folder) + "/" + job->id + ".ppm", std::ios::binary);
            out << "P6\n" << mine.width << " " << mine.height << "\n255\n";
            for (std::size_t k = 0; k < mine.rgba.size(); k += 4) {
                const double solid = mine.rgba[k + 3] / 255.0;
                for (std::size_t c = 0; c < 3; ++c) {
                    out.put(static_cast<char>(static_cast<int>(mine.rgba[k + c] * solid + (c == 1 ? 110 : 50) * (1.0 - solid))));
                }
            }
        }
    }
}

// A zip with these files in it, as they are.
std::vector<std::uint8_t> zip_of(const std::vector<std::pair<std::string, std::string>>& files) {
    std::vector<std::uint8_t> out, index;
    const auto put = [](std::vector<std::uint8_t>& to, std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) {
            to.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        }
    };
    for (const auto& [name, text] : files) {
        const auto at = static_cast<std::uint32_t>(out.size()), size = static_cast<std::uint32_t>(text.size()), letters = static_cast<std::uint32_t>(name.size());
        const auto both = [&](std::vector<std::uint8_t>& to) {
            put(to, 20, 2), put(to, 0, 2), put(to, 0, 2), put(to, 0, 4), put(to, 0, 4), put(to, size, 4), put(to, size, 4), put(to, letters, 2), put(to, 0, 2);
        };
        put(out, 0x04034b50, 4), both(out);
        out.insert(out.end(), name.begin(), name.end());
        out.insert(out.end(), text.begin(), text.end());
        put(index, 0x02014b50, 4), put(index, 20, 2), both(index), put(index, 0, 2), put(index, 0, 2), put(index, 0, 2), put(index, 0, 4), put(index, at, 4);
        index.insert(index.end(), name.begin(), name.end());
    }
    const auto from = static_cast<std::uint32_t>(out.size());
    out.insert(out.end(), index.begin(), index.end());
    put(out, 0x06054b50, 4), put(out, 0, 4), put(out, static_cast<std::uint32_t>(files.size()), 2), put(out, static_cast<std::uint32_t>(files.size()), 2);
    put(out, static_cast<std::uint32_t>(index.size()), 4), put(out, from, 4), put(out, 0, 2);
    return out;
}

// --- Accessories ----------------------------------------------------------------------

// Its triangles face outward, their corners are where they should be, and it
// sits on the car.
void whole(const GearShape& shape, const CarSetup& car, const std::string& what) {
    double volume = 0.0;
    std::size_t wrong = 0, all = 0;
    for (const GearSkin& skin : shape.skins) {
        check(skin.points.size() == skin.normals.size() && skin.points.size() == skin.colors.size() && skin.triangles.size() % 3 == 0, what + ": as many of each");
        for (std::size_t i = 0; i + 2 < skin.triangles.size(); i += 3) {
            const auto at = [&](std::size_t k) { return static_cast<std::size_t>(skin.triangles[i + k]); };
            const Vec3 &a = skin.points[at(0)], &b = skin.points[at(1)], &c = skin.points[at(2)];
            const Vec3 face = (b - a).cross(c - a);
            volume += a.dot(b.cross(c)) / 6.0;
            const Vec3 n = skin.normals[at(0)] + skin.normals[at(1)] + skin.normals[at(2)];
            if (face.length() > 1e-8) {
                ++all;
                wrong += face.dot(n) < 0.0 ? 1 : 0;
            }
        }
        for (const Vec3& n : skin.normals) {
            check(std::abs(n.length() - 1.0) < 1e-6, what + ": a normal of " + std::to_string(n.length()));
        }
    }
    check(all > 0 && wrong * 200 < all, what + ": " + std::to_string(wrong) + " of " + std::to_string(all) + " triangles face the wrong way");
    check(volume > 1e-4 && volume < 1.0, what + ": it takes up " + std::to_string(volume) + " m3");
    const double wide = car.lower.size.x * 0.5 + 0.45, half = car.lower.size.z * 0.5 + 0.8;
    check(shape.low.x > -wide && shape.high.x < wide && shape.low.z > -half && shape.high.z < half && shape.low.y > -0.75 && shape.high.y < 3.0, what + ": it's off the car");
}

void test_gear() {
    check(own_gear() >= 12, "some come with the game");
    GearSet every = kNoGear;
    for (int i = 0; i < own_gear(); ++i) {
        const Gear& it = *gear(i);
        check(it.notes.empty() && !it.about.empty(), it.id + " is as good as it gets");
        every[static_cast<std::size_t>(it.mount)] = i;
        std::string id, text;
        check(recipe_of(ModKind::Gear, i, id, text) && id == it.id && find_mod(ModKind::Gear, key_of(ModKind::Gear, i)) == i, "its key finds " + it.id);
        for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
            GearSet set = kNoGear;
            set[static_cast<std::size_t>(it.mount)] = i;
            CarSetup car = car_setup(static_cast<BodyStyle>(style));
            const CarSetup plain = car;
            bolt_on(car, set);
            const std::vector<GearOn> on = gear_on(car);
            check(on.size() == (it.mount == Mount::Sides ? 2U : 1U), it.id + " is on the " + car.name);
            for (const GearOn& each : on) {
                const GearShape shape = shape_of(car, each, 88);
                whole(shape, car, it.id + " on the " + car.name);
                check(shape.corners() < 9000, it.id + " has " + std::to_string(shape.corners()) + " corners");
            }
            check(std::abs(car.mass - plain.mass - it.weight) < 1e-9 && car.params.engine.torque_scale >= plain.params.engine.torque_scale, "what it weighs");
            check(std::abs(ride_height(car) - ride_height(plain)) < 0.05, "how high it stands");
        }
    }
    for (const int number : every) {
        check(number >= 0, "one for every mount");
    }

    // Everything at once, and driven.
    Troubles troubles;
    const int heavy = admit_gear("heavy", R"({"name":"Safe","mount":"roof","effect":{"weight":10000,"power":50,"grip":10,"drag":3,"body":0.1},"parts":[{"is":"box","size":[1,1,1]}]})", troubles);
    check(heavy >= 0 && effect_of(*gear(heavy)) == "+10000 kg, +4900% power, +900% grip, -90% body strength, more drag", "what a safe does: " + effect_of(*gear(heavy)));
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        CarSetup car = car_setup(static_cast<BodyStyle>(style));
        const double was = car.mass;
        GearSet set = every;
        set[0] = heavy;
        bolt_on(car, set);
        check(car.mass <= was * 2.0 + 1e-6 && car.inertia_yy * car.inertia_zz > car.inertia_yz * car.inertia_yz, "a load it can carry");
        check(std::abs(ride_height(car) - ride_height(car_setup(static_cast<BodyStyle>(style)))) < 0.08, "it still stands");
    }
    const CarSetup wrong = [&] {
        CarSetup car = car_setup(BodyStyle::Sedan);
        bolt_on(car, {every[1], every[0], 9999, -5, every[5], every[4]});
        return car;
    }();
    check(wrong.gear == kNoGear && wrong.mass == car_setup(BodyStyle::Sedan).mass, "what isn't for that mount");

    // What's gone helps no more, and comes back with a repair.
    CarSetup car = car_setup(BodyStyle::Hatch);
    int scoop = -1, board = -1;
    for (int i = 0; i < own_gear(); ++i) {
        scoop = gear(i)->id == "scoop" ? i : scoop;
        board = gear(i)->id == "ironing-board" ? i : board;
    }
    bolt_on(car, {every[0], scoop, board, -1, -1, every[5]});
    Wreck wreck(car, BodyStyle::Hatch, 7);
    const std::size_t count = pieces_of(BodyStyle::Hatch).size();
    check(wreck.pieces().size() == count + 4, "its loose pieces");
    check(std::string(wreck.pieces()[count].spec.name) == "GearRoof" && std::string(wreck.pieces()[count + 1].spec.name) == "GearTrunk" && wreck.pieces()[count + 1].spec.hinge.y > 0.6, "a hatch has it on the back of the roof");
    check(wreck.handling().engine_power == 1.0 && wreck.handling().grip[0] == 1.0, "as new");
    Wear worn;
    for (std::size_t i = 0; i < wreck.pieces().size(); ++i) {
        worn.lost |= std::string(wreck.pieces()[i].spec.name) == "HoodPanel" || std::string(wreck.pieces()[i].spec.name) == "GearTrunk" ? 1U << i : 0U;
    }
    wreck.wear(worn);
    check(std::abs(wreck.handling().engine_power * gear(scoop)->power - 1.0) < 1e-9 && std::abs(wreck.handling().grip[2] * gear(board)->grip - 1.0) < 1e-9, "a scoop that's gone");
    wreck.repair();
    check(wreck.handling().engine_power == 1.0, "and back");

    // The left one is the right one in a mirror, but its letters aren't.
    const int sign = admit_gear("sign", R"({"name":"Sign","mount":"sides","stretch":true,"parts":[{"is":"text","say":"L{number}","height":0.3,"turn":[0,90,0],"at":[0.1,0,0.4],"mirror":false},{"is":"cylinder","radius":0.1,"top":0,"height":0.4,"at":[0.2,0,-0.4]},{"is":"pipe","radius":0.03,"points":[[0,0,0],[0.3,0,0],[0.3,0.3,0],[0.3,0.3,0.3]]},{"is":"plate","points":[[0.1,0,0],[0.1,0.4,0],[0.1,0.4,0.4],[0.1,0.2,0.1],[0.1,0,0.4]],"thick":0.02}]})", troubles);
    check(sign >= 0, "a sign");
    if (sign >= 0) {
        CarSetup signed_ = car_setup(BodyStyle::Sedan);
        bolt_on(signed_, {-1, -1, -1, -1, -1, sign});
        const auto on = gear_on(signed_);
        const GearShape left = shape_of(signed_, on[0], 7), right = shape_of(signed_, on[1], 7);
        whole(left, signed_, "the left sign");
        whole(right, signed_, "the right sign");
        check(std::abs(left.low.x + right.high.x) < 1e-6 && std::abs(left.low.z - right.low.z) < 1e-6, "one each side");
        // The L has more of itself where it starts: ahead on the left, seen from there, behind on the right.
        CarSetup letters = car_setup(BodyStyle::Sedan);
        const int l = admit_gear("l", R"({"name":"L","mount":"sides","parts":[{"is":"text","say":"L","height":0.5,"turn":[0,90,0],"at":[0.1,0,0]}]})", troubles);
        bolt_on(letters, {-1, -1, -1, -1, -1, l});
        for (const GearOn& each : gear_on(letters)) {
            double high = 0.0;
            int tall = 0;
            const GearShape shape = shape_of(letters, each, 7);
            const GearSkin& skin = shape.skins[0];
            double top = -10.0;
            for (const Vec3& p : skin.points) {
                top = std::max(top, p.y);
            }
            for (const Vec3& p : skin.points) {
                if (p.y > top - 0.05) {
                    high += p.z;
                    ++tall;
                }
            }
            check(tall > 0 && (each.left ? high < 0.0 : high > 0.0), "an L the right way round, not " + std::to_string(tall) + " at " + std::to_string(high));
        }
    }

    // Any car, any of them.
    Dice dice{77};
    for (int i = 0; i < 300; ++i) {
        const int style = std::min(static_cast<int>(dice.roll(0.0, 60.0)), 200);
        CarSetup any = car_setup(static_cast<BodyStyle>(style));
        GearSet set;
        for (int& each : set) {
            each = static_cast<int>(dice.roll(-1.0, own_gear() + 1.0));
        }
        for (int k = 0; k < own_gear(); ++k) {
            if (dice.roll(0.0, 1.0) < 0.5) {
                set[static_cast<std::size_t>(gear(k)->mount)] = k;
            }
        }
        bolt_on(any, set);
        for (const GearOn& each : gear_on(any)) {
            whole(shape_of(any, each, 99), any, gear(each.number)->id + " on style " + std::to_string(style));
        }
        check(Wreck(any, static_cast<BodyStyle>(style), 3).pieces().size() < 32, "a bit for each piece");
    }
}

void test_bad_gear() {
    const auto with = [](const std::string& part) { return R"({"name":"X","mount":"roof","parts":[)" + part + "]}"; };
    turned_down(ModKind::Gear, R"({"mount":"roof","parts":[{"is":"box","size":[1,1,1]}]})", "needs a \"name\"");
    turned_down(ModKind::Gear, R"({"name":"X","mount":"door","parts":[{"is":"box","size":[1,1,1]}]})", "\"mount\" must be one of: roof");
    turned_down(ModKind::Gear, R"({"name":"X","mount":"roof","model":"x.glb"})", "only a model");
    turned_down(ModKind::Gear, R"({"name":"X","mount":"roof","parts":[]})", "1 to 200 parts");
    turned_down(ModKind::Gear, R"({"name":"X","mount":"roof","loosens":101,"parts":[{"is":"box","size":[1,1,1]}]})", "\"loosens\" must be");
    turned_down(ModKind::Gear, R"({"name":"X","mount":"roof","stretch":1,"parts":[{"is":"box","size":[1,1,1]}]})", "\"stretch\"");
    turned_down(ModKind::Gear, R"({"name":"X","mount":"roof","effect":{"speed":3},"parts":[{"is":"box","size":[1,1,1]}]})", "isn't something an accessory has");
    turned_down(ModKind::Gear, R"({"name":"X","mount":"roof","effect":{"power":51},"parts":[{"is":"box","size":[1,1,1]}]})", "from 0 to 50");
    turned_down(ModKind::Gear, with(R"({"is":"cone"})"), "needs an \"is\"");
    turned_down(ModKind::Gear, with(R"({"is":"box"})"), "needs \"size\"");
    turned_down(ModKind::Gear, with(R"({"is":"box","size":[1,0,1]})"), "\"size\" can't be");
    turned_down(ModKind::Gear, with(R"({"is":"box","size":[1,1,1],"radius":2})"), "can't have \"radius\"");
    turned_down(ModKind::Gear, with(R"({"is":"box","size":[1,1,1],"at":[9,0,0]})"), "\"at\" can't be");
    turned_down(ModKind::Gear, with(R"({"is":"box","size":[1,1,1],"look":"gold"})"), "\"look\" must be one of");
    turned_down(ModKind::Gear, with(R"({"is":"pipe","radius":0.1,"points":[[0,0,0],[0,0,0]]})"), "\"points\" can't be");
    turned_down(ModKind::Gear, with(R"({"is":"text","say":"","height":0.1})"), "\"say\" can't be");
    std::string many;
    for (int i = 0; i < 200; ++i) {
        many += std::string(i > 0 ? "," : "") + R"({"is":"ball","size":[1,1,1],"mirror":true})";
    }
    turned_down(ModKind::Gear, with(many), "made of too much");
    Troubles troubles;
    const int both = admit_gear("both", R"({"name":"X","mount":"roof","model":"x.glb","parts":[{"is":"box","size":[1,1,1]}]})", troubles);
    check(both >= 0 && gear(both)->notes.size() == 1, "a model with parts");
}

void test_zip() {
    std::vector<ZipEntry> files;
    std::string trouble;
    const auto good = zip_of({{"my mod/mod.json", "{}"}, {"my mod/cars/", ""}, {"my mod\\cars\\a.json", "hello"}, {"../../out.json", "x"}, {"/abs.json", "x"}, {"C:/x.json", "x"}});
    check(read_zip(good.data(), good.size(), 256, files, trouble) && files.size() == 2, "a zip: " + trouble + std::to_string(files.size()));
    if (files.size() == 2) {
        check(files[1].name == "my mod/cars/a.json" && std::string(reinterpret_cast<const char*>(good.data() + files[1].from), files[1].packed) == "hello", "what's in it");
    }
    check(!read_zip(good.data(), good.size(), 3, files, trouble), "too many files");
    check(!read_zip(good.data(), 0, 256, files, trouble) && !read_zip(good.data(), 10, 256, files, trouble) && !read_zip(good.data(), good.size() - 1, 256, files, trouble), "half a zip");
    Dice dice{9};
    for (int i = 0; i < 20000; ++i) {
        auto bad = good;
        for (int k = 0; k <= i % 4; ++k) {
            bad[static_cast<std::size_t>(dice.roll(0.0, static_cast<double>(bad.size())))] = static_cast<std::uint8_t>(dice.roll(0.0, 256.0));
        }
        if (read_zip(bad.data(), bad.size(), 256, files, trouble)) {
            for (const ZipEntry& each : files) {
                check(each.from + each.packed <= bad.size() && ("/" + each.name + "/").find("/../") == std::string::npos, "a file that isn't in the zip");
            }
        }
    }
}

}  // namespace

int main(int count, char** words) {
    test_json();
    test_colors();
    test_keys();
    test_zip();
    test_sheets(count > 1 ? words[1] : nullptr);
    test_cars();
    test_any_car();
    test_gear();
    test_bad_gear();
    test_bad_recipes();
    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
