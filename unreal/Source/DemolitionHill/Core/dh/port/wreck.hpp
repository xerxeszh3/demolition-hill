// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "dh/damage/crush.hpp"
#include "dh/damage/damage_model.hpp"
#include "dh/port/car_specs.hpp"

namespace dh::port {

// A part of the body that can work loose, and how: the numbers of
// CarBodyBuilder's pieces. In the car's space, metres.
struct PieceSpec {
    int style = 0;
    const char* name = "";
    int zone = 0;  // damage::Zone whose health it follows
    Vec3 hinge;    // where it stays attached when it lets go
    Vec3 reach;    // from there to its free end
    Vec3 axis;     // it swings about
    double dangle_at = 0.0;  // health at which it lets go
    double drop_at = 0.0;    // ... and falls off
    double max_angle = 0.0;  // rad
    double air = 0.0;        // how much of the airflow it catches
    bool lift = false;       // a lid: it opens upward
    bool tears = false;      // a wing: never hangs, a hard hit close by rips it off
    int end_zone = -1;       // its end of the car, worn out, takes it along
};
std::vector<PieceSpec> pieces_of(BodyStyle style);

// One knock, summed up over the moment it lasted.
struct Impact {
    Vec3 point;            // car space
    Vec3 push;             // unit, into the car
    double impulse = 0.0;  // N*s
    double damage = 0.0;   // health it cost
};

// What a car has been through, to start from: a used one, or one's own.
struct Wear {
    static constexpr std::size_t kMostMarks = 48;

    std::array<std::uint8_t, damage::kZoneCount> health;
    std::vector<Impact> marks;  // the knocks that show, in order
    std::uint32_t lost = 0;     // pieces that are gone, a bit for each of the Wreck's

    Wear() { health.fill(static_cast<std::uint8_t>(damage::kFullHealth)); }
    // Marks that go with its health, wherever nobody saw what happened.
    void scuff(BodyStyle style, std::uint32_t seed);
};

// What a knock does to sheet metal.
struct Dent {
    bool bends = false;
    damage::CrushHit crush;
    damage::ScrapeHit scrape;
};
// False if it was too light to leave a mark.
bool dent_from(const Impact& impact, Dent& dent);

// A car's health, and the pieces that hang off it or are gone. The rules are
// those of vehicle_body.cpp (gathering knocks) and loose_parts.gd.
class Wreck {
public:
    enum class State { Attached, Dangling, Gone };
    struct Piece {
        PieceSpec spec;
        State state = State::Attached;
        double angle = 0.0;
        double speed = 0.0;
        double end_at = 0.0;
        double ajar = 0.0;  // a popped lid is too bent to shut
        double phase = 0.0;
        double torn_in = -1.0;
        double spark_in = 0.0;
        bool knocked_off = false;

        Pose pose() const;  // of the piece in the car's space
    };

    Wreck() = default;
    Wreck(const CarSetup& car, BodyStyle style, std::uint32_t seed);

    // Something pushed on the car during this step.
    void touch(std::uint64_t other, const Vec3& point, const Vec3& push, double impulse);
    // Something is folding its metal, which takes a while. `expected`: what it
    // should all come to, `impulse`: what has come of it since the last step.
    // It hurts at once, as sound and sparks can't wait; if it turns out harder
    // the rest follows. A `touch` by the same one is part of it.
    void crash(std::uint64_t other, const Vec3& point, const Vec3& push, double impulse, double expected);
    // `ground`: height of the ground under the car in its space.
    void step(double dt, const Pose& pose, const Vec3& velocity, double forward_speed, double ground);
    void repair();
    // Whole but for this. None of it counts as happening now.
    void wear(const Wear& was);
    Wear worn() const;
    // How much harder than usual every knock is on it.
    void set_frailty(double times) { frailty_ = times; }
    // Knocked back into something that drives, and looks as it did: engine,
    // radiator and wheels are at least half as good as new.
    void patch();
    // The engine dies, whatever state it's in.
    void stop();

    // Somebody else decides what hurts it: from now on `touch` does nothing,
    // and these are how it hears of it. `health` never makes it any better.
    void follow() { follows_ = true; }
    void tell(const Impact& impact);
    void tell(const std::array<std::uint8_t, damage::kZoneCount>& health);

    // Of the last step:
    const std::vector<Impact>& impacts() const { return impacts_; }
    const std::vector<int>& broken_off() const { return broken_; }  // pieces
    const std::vector<Vec3>& dragging() const { return dragging_; }  // points, car space

    const std::vector<Piece>& pieces() const { return pieces_; }
    double health(damage::Zone zone) const { return model_.health(zone); }
    std::array<std::uint8_t, damage::kZoneCount> all_health() const { return model_.pack(); }
    bool alive() const { return model_.alive(); }
    vehicle::HandlingModifiers handling() const;

private:
    struct Touch {
        std::uint64_t other = 0;
        Vec3 point, push;  // weighted
        double weight = 0.0;
        double impulse = 0.0;
        double lasted = 0.0;
        bool seen = true;

        void add(const Vec3& at, const Vec3& way, double much) {
            impulse += much;
            weight += much;
            point += at * much;
            push += way * much;
            seen = true;
        }
    };
    struct Crash {
        Touch last;             // since it was last counted
        double expected = 0.0;
        double paid = 0.0;      // N*s that have hurt already
        double quiet = 0.0;     // s
        bool counted = false;
    };
    void step_crashes(double dt);
    void land(const Touch& touch);
    void feel(const Impact& impact);
    void mark(const Impact& impact);
    State state_for(const Piece& piece) const;
    void enter(std::size_t index, State state);
    void swing(Piece& piece, const Vec3& felt, double forward_speed, double ground, double dt);

    damage::DamageModel model_;
    double fragility_ = 1.0, frailty_ = 1.0;
    std::vector<Piece> pieces_;
    std::vector<Touch> touches_;
    std::vector<Crash> crashes_;
    std::vector<Impact> impacts_;
    std::vector<Impact> told_;
    std::vector<Impact> marks_;  // since it was whole
    // What's bolted on helps no more once it's gone.
    struct Help {
        std::size_t piece = 0;
        double power = 1.0, grip = 1.0;
    };
    std::vector<Help> helps_;
    bool follows_ = false;
    std::vector<int> broken_;
    std::vector<Vec3> dragging_;
    Vec3 last_velocity_;
    Vec3 accel_;
    double clock_ = 0.0;
    bool started_ = false;
};

// A corner put half-way between two others.
struct Midway {
    int a = 0, b = 0;
};
// Splits triangles until no edge is longer than `longest` (m), `coarse` in the
// cabin, which hardly folds. Adds the new corners behind the others, and says
// where they came from, so that whatever else a corner has can follow. Meshes
// that share an edge split it the same way: nothing opens between them.
inline constexpr double kFine = 0.07, kCoarse = 0.13;
std::vector<Midway> refine(std::vector<damage::Float3>& points, std::vector<damage::Float3>& normals, std::vector<int>& triangles, double longest = kFine, double coarse = kCoarse);

// A part as it left the factory. Corners at the same spot are one for the
// shading, however many the mesh has there.
class SheetShape {
public:
    SheetShape() = default;
    SheetShape(std::vector<damage::Float3> points, std::vector<damage::Float3> normals, const std::vector<int>& triangles);

    std::vector<damage::Float3> points;   // car space, m
    std::vector<damage::Float3> normals;  // as built
    std::vector<int> triangles;           // over the first corner at each spot
    std::vector<int> first;               // that corner, for each
    std::vector<damage::Float3> flat;     // normals worked out from the triangles
    // Every side of a triangle once, between first corners, and how long it was.
    struct Edge {
        int a = 0, b = 0;
        float length = 0.0f;
    };
    std::vector<Edge> edges;
    bool clockwise = false;
};

// The same part on one car, with everything that happened to it.
class Sheet {
public:
    explicit Sheet(std::shared_ptr<const SheetShape> shape = nullptr);

    // Returns whether anything changed.
    bool take(const std::vector<Dent>& dents);

    const std::vector<damage::Float3>& points() const { return points_; }
    const std::vector<damage::Float3>& normals() const { return normals_; }
    // Per corner, 0..255: how far the metal is bent, how far rubbed bare, and
    // how sharply it's folded right there.
    const std::vector<std::uint8_t>& mask() const { return mask_; }  // 4 each, first 3 used
    // Per corner: hit hard enough to break glass.
    const std::vector<std::uint8_t>& shattered() const { return shattered_; }

private:
    void hold_together();

    std::shared_ptr<const SheetShape> shape_;
    std::vector<damage::Float3> points_, normals_, flat_;
    std::vector<float> wear_;
    std::vector<std::uint8_t> mask_, shattered_;
};

}  // namespace dh::port
