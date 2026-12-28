// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/wreck.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <tuple>
#include <unordered_map>

#include "dh/port/gear.hpp"
#include "dh/port/mods.hpp"

namespace dh::port {
namespace {

constexpr PieceSpec kPieces[] = {
#include "car_pieces/Sedan.inc"
#include "car_pieces/Coupe.inc"
#include "car_pieces/Wagon.inc"
#include "car_pieces/Hatch.inc"
#include "car_pieces/Van.inc"
#include "car_pieces/Muscle.inc"
};

constexpr double kKnockLasts = 0.1;        // s; a longer push counts as several
constexpr double kFaintest = 800.0;        // N*s; resting and rolling along
constexpr double kCrashCounts = 0.2;       // s; what it has come to by then
constexpr double kCrashOver = 0.035;       // s without pushing
constexpr double kHarder = 1500.0;         // N*s beyond what was expected, to hurt again
constexpr double kScrapeFrom = 1200.0;     // N*s
constexpr double kTearDamage = 28.0;       // from one hit, to rip off a wing
constexpr double kTearDelay = 0.07;        // s, so that it bends before it flies
constexpr double kEndWorn = 24.0;
constexpr double kDamping = 2.2;           // 1/s
constexpr double kReleaseKick = 3.0;       // rad/s
constexpr double kGroundClearance = 0.03;  // m
constexpr double kAirLift = 0.2;           // rad/s^2 per (m/s)^2
constexpr double kBendScale = 0.6;         // rad, paint fully cracked
constexpr double kHalfLength = 2.72;       // m

double dice(std::uint32_t seed) {
    seed ^= seed >> 16;
    seed *= 0x7feb352dU;
    seed ^= seed >> 15;
    seed *= 0x846ca68bU;
    seed ^= seed >> 16;
    return seed / 4294967296.0;
}

damage::Float3 to_float(const Vec3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

// Whether a hit rips off the panel running from its hinge along its reach.
bool tears_off(const Vec3& point, const PieceSpec& spec, double damage) {
    if (damage < kTearDamage) {
        return false;
    }
    const Vec3 at{point.x, 0.0, point.z};
    const double t = std::clamp((at - spec.hinge).dot(spec.reach) / std::max(spec.reach.dot(spec.reach), 1e-6), 0.0, 1.0);
    return (spec.hinge + spec.reach * t - at).length() < 0.45 + damage / 110.0;
}

}  // namespace

std::vector<PieceSpec> pieces_of(BodyStyle style) {
    std::vector<PieceSpec> found;
    const ModCar* const mod = mod_car(static_cast<int>(style));
    for (const PieceSpec& spec : kPieces) {
        if (spec.style == static_cast<int>(built_on(style))) {
            PieceSpec& it = found.emplace_back(spec);
            if (mod != nullptr) {
                const BodyFit& fit = mod->setup.fit;
                it.hinge = fit.at(spec.hinge);
                it.reach = fit.at(spec.hinge + spec.reach) - it.hinge;
            }
        }
    }
    return found;
}

bool dent_from(const Impact& impact, Dent& dent) {
    dent = {};
    dent.bends = impact.damage > 0.0;
    if (!dent.bends && impact.impulse < kScrapeFrom) {
        return false;
    }
    const double radius = std::clamp(0.45 + impact.impulse / 30000.0, 0.45, 1.5);
    dent.crush.point = to_float(impact.point);
    dent.crush.direction = to_float(impact.push);
    dent.crush.depth = std::clamp(impact.damage * 0.016, 0.04, 0.5);
    dent.crush.radius = radius;
    // From the spot itself, so that the metal folds the same way everywhere.
    const auto coarse = [](double v) { return static_cast<std::uint32_t>(std::lround(v * 100.0) + 1000); };
    dent.crush.seed = coarse(impact.point.x) * 73856093u ^ coarse(impact.point.y) * 19349663u ^ coarse(impact.point.z) * 83492791u;
    dent.scrape.point = dent.crush.point;
    dent.scrape.direction = dent.crush.direction;
    dent.scrape.length = dent.bends ? 0.4 + radius * 0.5 : 0.9;
    dent.scrape.width = 0.13;
    dent.scrape.amount = dent.bends ? 1.0 : std::clamp(impact.impulse / 6000.0, 0.35, 1.0);
    return true;
}

void Wear::scuff(BodyStyle style, std::uint32_t seed) {
    constexpr double kEach = 20.0;  // health a knock costs, about
    const ColliderBox box = car_setup(style).lower;
    marks.clear();
    std::uint32_t throws = 0;
    const auto between = [&](double from, double to) { return from + (to - from) * dice(seed * 2654435761u + 7919u * ++throws); };
    for (int side = damage::kFront; side <= damage::kRight; ++side) {
        const double gone = damage::kFullHealth - health[static_cast<std::size_t>(side)];
        const int count = static_cast<int>(std::ceil(gone / kEach - 0.25));
        for (int i = 0; i < count; ++i) {
            const bool ends = side == damage::kFront || side == damage::kRear;
            const double out = side == damage::kFront || side == damage::kLeft ? -1.0 : 1.0;
            Impact knock;
            knock.damage = gone / count;
            knock.impulse = 3000.0 + knock.damage * 300.0;
            knock.point.y = box.center.y + between(-0.1, 0.25);
            if (ends) {
                knock.point.z = box.center.z + out * box.size.z * 0.5;
                knock.point.x = box.center.x + between(-0.42, 0.42) * box.size.x;
                knock.push = Vec3{between(-0.4, 0.4), 0.0, -out}.normalized();
            } else {
                knock.point.x = box.center.x + out * box.size.x * 0.5;
                knock.point.z = box.center.z + between(-0.42, 0.42) * box.size.z;
                knock.push = Vec3{-out, 0.0, between(-0.4, 0.4)}.normalized();
            }
            marks.push_back(knock);
        }
    }
}

Pose Wreck::Piece::pose() const {
    Pose at;
    at.right = at.right.rotated(spec.axis, angle);
    at.up = at.up.rotated(spec.axis, angle);
    at.back = at.back.rotated(spec.axis, angle);
    at.origin = spec.hinge - at.turn(spec.hinge);
    return at;
}

Wreck::Wreck(const CarSetup& car, BodyStyle style, std::uint32_t seed) : fragility_(car.fragility) {
    if (car.fit.stretched) {
        damage::DamageParams size;
        size.half_length *= car.lower.size.z / kLowerBox.size.z;
        size.half_width *= car.lower.size.x / kLowerBox.size.x;
        size.wheel_x = car.params.track_width * 0.5;
        size.wheel_z = car.params.wheelbase * 0.5;
        model_ = damage::DamageModel(size);
    }
    std::vector<PieceSpec> all;
    if (!car.indestructible) {
        all = pieces_of(style);
        const std::vector<PieceSpec> bolted = gear_pieces(car);
        all.insert(all.end(), bolted.begin(), bolted.end());
    }
    for (const PieceSpec& spec : all) {
        Piece piece;
        piece.spec = spec;
        const std::uint32_t own = seed * 31u + static_cast<std::uint32_t>(pieces_.size()) * 977u;
        PieceSpec& s = piece.spec;
        // Which end of a bumper hangs on is down to the car.
        if (std::abs(s.reach.x) > 0.5 && dice(own) < 0.5) {
            s.hinge.x = -s.hinge.x;
            s.reach.x = -s.reach.x;
        }
        // Hanging pieces swing their free end down for positive angles, lids up.
        if ((s.axis.cross(s.reach).y > 0.0) != s.lift) {
            s.axis = -s.axis;
        }
        // Each gives at a slightly different point.
        const double jitter = dice(own + 1u) - 0.5;
        s.dangle_at += jitter * 16.0;
        s.drop_at = std::max(2.0, s.drop_at + jitter * 12.0);
        piece.end_at = kEndWorn + jitter * 16.0;
        piece.ajar = s.lift ? 0.06 + 0.22 * (jitter + 0.5) : 0.0;
        piece.phase = jitter * 40.0;
        pieces_.push_back(piece);
    }
    for (const GearOn& on : gear_on(car)) {
        const Gear& it = *gear(on.number);
        const std::string_view with = on.rides != nullptr ? on.rides : on.own;
        const double share = on.mount == Mount::Sides ? 0.5 : 1.0;
        for (std::size_t i = 0; i < pieces_.size(); ++i) {
            if (with == pieces_[i].spec.name) {
                helps_.push_back({i, std::pow(std::max(it.power, 1.0), share), std::pow(std::max(it.grip, 1.0), share)});
            }
        }
    }
}

void Wreck::repair() {
    model_.reset();
    touches_.clear();
    crashes_.clear();
    told_.clear();
    marks_.clear();
    for (Piece& piece : pieces_) {
        piece.state = State::Attached;
        piece.angle = piece.speed = 0.0;
        piece.torn_in = -1.0;
        piece.knocked_off = false;
    }
}

void Wreck::wear(const Wear& was) {
    repair();
    model_.unpack(was.health);
    marks_ = was.marks;
    for (std::size_t i = 0; i < pieces_.size(); ++i) {
        const bool lost = i < 32 && (was.lost >> i & 1u) != 0;
        pieces_[i].state = lost ? State::Gone : state_for(pieces_[i]);
    }
}

Wear Wreck::worn() const {
    Wear now;
    now.health = model_.pack();
    now.marks = marks_;
    for (std::size_t i = 0; i < pieces_.size() && i < 32; ++i) {
        // One that's about to fly off has.
        if (pieces_[i].state == State::Gone || pieces_[i].knocked_off || pieces_[i].torn_in > 0.0) {
            now.lost |= 1u << i;
        }
    }
    return now;
}

// The hardest are kept, if there are too many.
void Wreck::mark(const Impact& impact) {
    Dent dent;
    if (!dent_from(impact, dent)) {
        return;
    }
    marks_.push_back(impact);
    if (marks_.size() > Wear::kMostMarks) {
        marks_.erase(std::min_element(marks_.begin(), marks_.end(), [](const Impact& a, const Impact& b) { return std::tie(a.damage, a.impulse) < std::tie(b.damage, b.impulse); }));
    }
}

void Wreck::touch(std::uint64_t other, const Vec3& point, const Vec3& push, double impulse) {
    if (follows_ || !(impulse > 0.0) || !std::isfinite(impulse + point.dot(point) + push.dot(push))) {
        return;
    }
    const auto crash = std::find_if(crashes_.begin(), crashes_.end(), [other](const Crash& c) { return c.last.other == other; });
    if (crash != crashes_.end()) {
        crash->last.add(point, push, impulse);
        return;
    }
    auto it = std::find_if(touches_.begin(), touches_.end(), [other](const Touch& t) { return t.other == other; });
    if (it == touches_.end()) {
        touches_.push_back({});
        it = std::prev(touches_.end());
        it->other = other;
    }
    it->add(point, push, impulse);
}

void Wreck::crash(std::uint64_t other, const Vec3& point, const Vec3& push, double impulse, double expected) {
    if (follows_ || !(impulse >= 0.0) || !std::isfinite(impulse + expected + point.dot(point) + push.dot(push))) {
        return;
    }
    auto it = std::find_if(crashes_.begin(), crashes_.end(), [other](const Crash& c) { return c.last.other == other; });
    if (it == crashes_.end()) {
        crashes_.push_back({});
        it = std::prev(crashes_.end());
        it->last.other = other;
        const auto touch = std::find_if(touches_.begin(), touches_.end(), [other](const Touch& t) { return t.other == other; });
        if (touch != touches_.end()) {
            it->last = *touch;
            touches_.erase(touch);
        }
        it->last.lasted = 0.0;
        it->expected = expected;
    }
    it->last.add(point, push, impulse);
    // A push too light to count still says where.
    it->last.point += point * 1e-3;
    it->last.push += push * 1e-3;
    it->last.weight += 1e-3;
}

void Wreck::step_crashes(double dt) {
    for (std::size_t i = 0; i < crashes_.size();) {
        Crash& crash = crashes_[i];
        crash.quiet = crash.last.seen ? 0.0 : crash.quiet + dt;
        crash.last.seen = false;
        crash.last.lasted += dt;
        const auto hurt = [&](double impulse) {
            Touch part = crash.last;
            part.impulse = impulse;
            land(part);
            crash.last.point = crash.last.push = {};
            crash.last.weight = 0.0;
        };
        if (!crash.counted) {
            crash.counted = true;
            hurt(crash.expected);
            crash.paid = crash.expected;
        }
        const bool over = crash.quiet >= kCrashOver;
        if (over || crash.last.lasted >= kCrashCounts) {
            const double more = crash.last.impulse - crash.paid;
            if (more > kHarder) {
                hurt(more);
            }
            crash.paid = std::max(-more, 0.0);
            crash.last.impulse = crash.last.lasted = 0.0;
        }
        if (over) {
            crash = crashes_.back();
            crashes_.pop_back();
        } else {
            ++i;
        }
    }
}

void Wreck::land(const Touch& touch) {
    if (touch.impulse < kFaintest || !(touch.weight > 0.0)) {
        return;
    }
    Impact impact;
    impact.impulse = touch.impulse;
    impact.point = touch.point * (1.0 / touch.weight);
    impact.push = touch.push.normalized();
    if (impact.push.length() < 0.5) {
        impact.push = (-impact.point).normalized();
    }
    impact.damage = model_.apply_impact({impact.point.x, impact.point.y, impact.point.z, touch.impulse * fragility_ * frailty_});
    feel(impact);
}

void Wreck::tell(const Impact& impact) {
    told_.push_back(impact);
}

void Wreck::patch() {
    std::array<std::uint8_t, damage::kZoneCount> now = model_.pack();
    for (std::size_t i = damage::kEngine; i < now.size(); ++i) {
        now[i] = std::max(now[i], static_cast<std::uint8_t>(damage::kFullHealth * 0.5));
    }
    model_.unpack(now);
}

void Wreck::stop() {
    std::array<std::uint8_t, damage::kZoneCount> now = model_.pack();
    now[damage::kEngine] = 0;
    tell(now);
}

void Wreck::tell(const std::array<std::uint8_t, damage::kZoneCount>& health) {
    std::array<std::uint8_t, damage::kZoneCount> now = model_.pack();
    for (std::size_t i = 0; i < now.size(); ++i) {
        now[i] = std::min(now[i], health[i]);
    }
    model_.unpack(now);
}

void Wreck::feel(const Impact& impact) {
    impacts_.push_back(impact);
    mark(impact);
    if (impact.damage < 25.0) {
        return;
    }
    // A big hit near a hanging piece knocks it clean off, and may take a wing.
    for (Piece& piece : pieces_) {
        if (piece.spec.tears) {
            if (piece.state == State::Attached && piece.torn_in < 0.0 && tears_off(impact.point, piece.spec, impact.damage)) {
                piece.torn_in = kTearDelay;
            }
        } else if (piece.state == State::Dangling && (impact.point - piece.spec.hinge - piece.spec.reach * 0.5).length() < 1.3) {
            piece.knocked_off = true;
        }
    }
}

Wreck::State Wreck::state_for(const Piece& piece) const {
    const double health = model_.health(static_cast<damage::Zone>(piece.spec.zone));
    if (piece.state == State::Gone || piece.knocked_off || health <= piece.spec.drop_at ||
        (piece.spec.end_zone >= 0 && model_.health(static_cast<damage::Zone>(piece.spec.end_zone)) <= piece.end_at)) {
        return State::Gone;
    }
    return health <= piece.spec.dangle_at ? State::Dangling : State::Attached;
}

void Wreck::enter(std::size_t index, State state) {
    Piece& piece = pieces_[index];
    if (state == State::Dangling) {
        piece.speed = kReleaseKick;
    } else if (state == State::Gone) {
        broken_.push_back(static_cast<int>(index));
    }
    piece.state = state;
}

void Wreck::step(double dt, const Pose& pose, const Vec3& velocity, double forward_speed, double ground) {
    impacts_.clear();
    broken_.clear();
    dragging_.clear();
    if (!(dt > 0.0)) {
        return;
    }
    for (std::size_t i = 0; i < touches_.size();) {
        Touch& touch = touches_[i];
        touch.lasted += dt;
        if (!touch.seen || touch.lasted >= kKnockLasts) {
            land(touch);
            touch = touches_.back();
            touches_.pop_back();
        } else {
            touch.seen = false;
            ++i;
        }
    }
    step_crashes(dt);
    for (const Impact& impact : told_) {
        feel(impact);
    }
    told_.clear();
    if (!follows_) {
        model_.step(dt);
    }

    // What a hanging piece feels: gravity, and the car moving out from under it.
    if (started_) {
        Vec3 now = (velocity - last_velocity_) * (1.0 / dt);
        const double size = now.length();
        now = size > 80.0 ? now * (80.0 / size) : now;
        accel_ += (now - accel_) * (1.0 - std::exp(-25.0 * dt));
    }
    started_ = true;
    last_velocity_ = velocity;
    const Vec3 felt = pose.to_local_direction(Vec3{0.0, -kGravity, 0.0} - accel_);
    clock_ += dt;
    for (std::size_t i = 0; i < pieces_.size(); ++i) {
        Piece& piece = pieces_[i];
        if (piece.torn_in > 0.0) {
            piece.torn_in -= dt;
            piece.knocked_off = piece.knocked_off || piece.torn_in <= 0.0;
        }
        const State now = state_for(piece);
        if (now != piece.state) {
            enter(i, now);
        }
        if (piece.state == State::Dangling) {
            // In steps small enough for a slow frame.
            const int parts = static_cast<int>(std::ceil(std::min(dt, 0.1) / 0.01));
            for (int k = 0; k < parts; ++k) {
                swing(piece, felt, forward_speed, ground, std::min(dt, 0.1) / parts);
            }
        }
    }
}

void Wreck::swing(Piece& piece, const Vec3& felt, double forward_speed, double ground, double dt) {
    const PieceSpec& s = piece.spec;
    const double lever = std::max(s.reach.length() * 0.67, 0.05);
    double limit = s.max_angle;
    if (!s.lift) {
        // The free end can't go through the ground: it drags instead.
        const double drop = s.hinge.y - ground - kGroundClearance;
        if (drop < s.reach.length()) {
            limit = std::min(limit, std::asin(std::clamp(drop / s.reach.length(), 0.0, 1.0)));
        }
    }
    const Vec3 tangent = s.axis.cross(s.reach).normalized().rotated(s.axis, piece.angle);
    double accel = felt.dot(tangent) / lever - kDamping * piece.speed;
    if (s.lift) {
        // Air rams under the open edge, in gusts: popped hoods flap.
        const double gust = 0.65 + 0.7 * std::abs(std::sin(clock_ * 6.1 + piece.phase) * std::sin(clock_ * 2.3 + piece.phase * 1.7));
        accel += s.air * kAirLift * forward_speed * forward_speed * std::cos(piece.angle) * gust;
    }
    piece.speed += accel * dt;
    piece.angle += piece.speed * dt;
    bool drags = false;
    if (s.lift && piece.angle < piece.ajar) {
        // Slams down on the bent latch and bounces.
        piece.angle = piece.ajar;
        piece.speed = std::abs(piece.speed) * 0.35;
    }
    if (piece.angle > limit) {
        piece.angle = limit;
        piece.speed = -std::abs(piece.speed) * 0.25;
        drags = limit < s.max_angle;
    } else if (piece.angle < -0.05 && !s.lift) {
        piece.angle = -0.05;
        piece.speed = std::abs(piece.speed) * 0.3;
    }
    piece.spark_in -= dt;
    if (drags && piece.spark_in <= 0.0 && std::abs(forward_speed) > 6.0) {
        piece.spark_in = 0.12;
        dragging_.push_back(s.hinge + s.reach.rotated(s.axis, piece.angle));
    }
}

// Milder than DamageModel::effects, which has a battered car crawl for the rest
// of the race: an engine that still runs pulls nearly as it did until it's half
// gone, and a bent wheel rubs more than it slides.
vehicle::HandlingModifiers Wreck::handling() const {
    constexpr double kFadesBelow = 0.5, kLastPower = 0.6, kBentGrip = 0.8;  // of their health, and what's left at the end
    const damage::DamageEffects now = model_.effects();
    vehicle::HandlingModifiers out;
    const double engine = model_.health(damage::kEngine) / damage::kFullHealth;
    out.engine_power = now.alive ? kLastPower + (1.0 - kLastPower) * std::min(engine / kFadesBelow, 1.0) : 0.0;
    for (std::size_t i = 0; i < out.grip.size(); ++i) {
        const double wheel = model_.health(static_cast<damage::Zone>(damage::kWheelFL + static_cast<int>(i))) / damage::kFullHealth;
        out.grip[i] = kBentGrip + (1.0 - kBentGrip) * wheel;
    }
    out.steer_offset = now.steer_pull;
    for (const Help& help : helps_) {
        if (pieces_[help.piece].state == State::Gone) {
            out.engine_power /= help.power;
            for (double& grip : out.grip) {
                grip /= help.grip;
            }
        }
    }
    return out;
}

SheetShape::SheetShape(std::vector<damage::Float3> in_points, std::vector<damage::Float3> in_normals, const std::vector<int>& in_triangles)
    : points(std::move(in_points)), normals(std::move(in_normals)) {
    const auto key = [](const damage::Float3& p) {
        const auto cell = [](float v) { return static_cast<std::uint64_t>(std::llround(v * 10000.0) + (1 << 20)) & 0x1fffff; };
        return cell(p.x) << 42 | cell(p.y) << 21 | cell(p.z);
    };
    std::unordered_map<std::uint64_t, int> at;
    at.reserve(points.size());
    first.reserve(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        first.push_back(at.try_emplace(key(points[i]), static_cast<int>(i)).first->second);
    }
    triangles.reserve(in_triangles.size());
    for (const int corner : in_triangles) {
        triangles.push_back(first[static_cast<std::size_t>(corner)]);
    }
    flat.resize(points.size());
    const auto work_out = [this] {
        damage::compute_normals(points.data(), points.size(), triangles.data(), triangles.size(), clockwise, flat.data());
    };
    work_out();
    double agree = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const damage::Float3& a = normals[i];
        const damage::Float3& b = flat[static_cast<std::size_t>(first[i])];
        agree += a.x * b.x + a.y * b.y + a.z * b.z;
    }
    if (agree < 0.0) {
        clockwise = true;
        work_out();
    }
}

Sheet::Sheet(std::shared_ptr<const SheetShape> shape) : shape_(std::move(shape)) {
    if (shape_) {
        points_ = shape_->points;
        normals_ = shape_->normals;
        flat_ = shape_->flat;
        wear_.resize(points_.size());
        mask_.resize(points_.size() * 4);
        shattered_.resize(points_.size());
    }
}

bool Sheet::take(const std::vector<Dent>& dents) {
    if (!shape_ || points_.empty()) {
        return false;
    }
    damage::CrushParams params;
    params.half_length = kHalfLength;
    double moved = 0.0;
    std::vector<float> before = wear_;
    const std::size_t count = points_.size();
    for (const Dent& dent : dents) {
        if (dent.bends) {
            for (std::size_t i = 0; i < count; ++i) {
                shattered_[i] |= damage::crush_weight(points_[i], dent.crush) > 0.45 ? 1 : 0;
            }
            moved = std::max(moved, damage::apply_crush(points_.data(), shape_->points.data(), count, dent.crush, params));
        }
        damage::apply_scrape(wear_.data(), points_.data(), normals_.data(), count, dent.scrape);
    }
    if (moved <= 0.0005 && before == wear_) {
        return false;
    }
    if (moved > 0.0) {
        damage::compute_normals(points_.data(), count, shape_->triangles.data(), shape_->triangles.size(), shape_->clockwise, flat_.data());
        // Turned by as much as the metal under them, so that round stays round.
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t f = static_cast<std::size_t>(shape_->first[i]);
            const damage::Float3 &built = shape_->normals[i], &now = flat_[f], &then = shape_->flat[f];
            const Vec3 n = Vec3{double(built.x) + now.x - then.x, double(built.y) + now.y - then.y, double(built.z) + now.z - then.z}.normalized();
            normals_[i] = n.dot(n) > 0.5 ? to_float(n) : now;
        }
    }
    std::vector<damage::Float3> now(count), then(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t f = static_cast<std::size_t>(shape_->first[i]);
        now[i] = flat_[f];
        then[i] = shape_->flat[f];
    }
    damage::pack_damage_mask(now.data(), then.data(), wear_.data(), count, kBendScale, mask_.data());
    return true;
}

}  // namespace dh::port
