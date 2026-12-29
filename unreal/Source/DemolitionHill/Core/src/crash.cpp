// SPDX-License-Identifier: GPL-3.0-or-later
// After native/extension/src/vehicle_crumple.cpp by Jim Smith; see crash.hpp.
#include "dh/port/crash.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "dh/port/rig.hpp"

namespace dh::port {
namespace {

constexpr double kInsideCore = 0.1;        // m; strips start this far inside the rigid core
constexpr double kRows[] = {-0.24, 0.12};  // m, car space: bumper and beltline
constexpr double kHalfHeight = 0.36;       // of an outline
constexpr double kMinFacing = 0.3;         // strips only push on what they roughly face
constexpr double kFlat = 0.5;              // flatter than this doesn't fold metal: it's stood on
constexpr double kFriction = 0.4;          // bent steel on steel, paint or concrete
constexpr double kFrictionSpeed = 2.0;     // m/s of sliding at which it's all there
constexpr double kPartingSpeed = 0.4;      // m/s; the most one step may have two bodies part at
constexpr double kNearCars = 6.5;          // m between two that can touch
constexpr double kBounce = 0.12;           // share of the closing speed a crash gives back
constexpr double kLeaning = 10e3;          // N; that isn't a crash yet
constexpr double kTwist = 0.45;            // extra turning out of another car's hit
constexpr double kNearWall = 3.2;          // m from a car's middle to a wall it can touch
constexpr double kWallFoot = 0.4;          // m it goes on below the ground
constexpr int kPerStrip = 3;               // looks across each strip: a corner may meet only some of it
constexpr double kTearsFrom = 0.05, kTearsOver = 0.2;  // m past what can fold
constexpr double kTearing = 400e3;         // J for each metre of the two cars' corners that's in the way

constexpr double kShakenBy = 3.0;     // m/s of speed change that takes all there is to take
constexpr double kSettles = 0.9;      // s from there
constexpr double kGripLost = 0.6;     // of it, at worst
constexpr double kOneEnded = 0.4;     // how much more of a hit goes to the end it's at
constexpr double kEnds = 2.4;         // m from the middle

Vec3 turned_by(const CrashBody& body, const Vec3& torque) {
    return body.setup.turned_by(body.state.pose, torque);
}

// How readily it gives way when pushed along `way` at `point`, 1/kg.
double give(const CrashBody& body, const Vec3& point, const Vec3& way) {
    const Vec3 arm = point - body.state.center_of_mass;
    return 1.0 / body.setup.mass + turned_by(body, arm.cross(way)).cross(arm).dot(way);
}

Vec3 out_of(int face) {
    return {face == Crumple::kLeft ? -1.0 : face == Crumple::kRight ? 1.0 : 0.0, 0.0,
            face == Crumple::kFront ? -1.0 : face == Crumple::kRear ? 1.0 : 0.0};
}

Vec3 on_outline(const Crumple& metal, int face, double along, double height) {
    const Vec3 out = out_of(face);
    return Crumple::is_end(face) ? Vec3{along, height, out.z * metal.half_length()} : Vec3{out.x * metal.half_width(), height, along};
}

// Whether the metal there has none of the rigid core behind it.
bool beside_core(const CrashBody& body, int face, double along) {
    const ColliderBox core = core_of(body.setup);
    return std::abs(along) > 0.5 * (Crumple::is_end(face) ? core.size.x : core.size.z);
}

// Whether two outlines may meet at all, seen from above; `a` stands at `at` in
// the space of `b`.
bool may_touch(const Crumple& a, const Crumple& b, const Pose& at) {
    const double x = std::abs(at.right.x) * a.half_width() + std::abs(at.back.x) * a.half_length();
    const double z = std::abs(at.right.z) * a.half_width() + std::abs(at.back.z) * a.half_length();
    return std::abs(at.origin.x) < x + b.half_width() && std::abs(at.origin.z) < z + b.half_length();
}

// How much of two boxes is in each other's way as they move along `way`, m.
double in_the_way(const Pose& a, const Vec3& size_a, const Pose& b, const Vec3& size_b, const Vec3& way) {
    const Vec3 across = Vec3{way.z, 0.0, -way.x}.normalized();
    const auto reach = [&across](const Pose& pose, const Vec3& size) { return 0.5 * (size.x * std::abs(pose.right.dot(across)) + size.z * std::abs(pose.back.dot(across))); };
    return reach(a, size_a) + reach(b, size_b) - std::abs((a.origin - b.origin).dot(across));
}

// What it takes to get past each other, J: two cars that only catch each other
// by a corner don't stop.
double to_get_past(const CrashBody& a, const CrashBody& b) {
    const Vec3 way = a.state.linear_velocity - b.state.linear_velocity;
    if (std::hypot(way.x, way.z) < 1.0 || in_the_way(a.state.pose, core_of(a.setup).size, b.state.pose, core_of(b.setup).size, way) > 0.0) {
        return std::numeric_limits<double>::infinity();
    }
    return kTearing * std::max(in_the_way(a.state.pose, a.setup.lower.size, b.state.pose, b.setup.lower.size, way), 0.0);
}

// Where a line enters a box. Nothing if it starts inside.
bool enter_box(const SolidBox& solid, const Vec3& from, const Vec3& to, double& fraction, Vec3& normal) {
    const Vec3 x{1.0, 0.0, 0.0};
    const Vec3 a = (from - solid.box.center).rotated(x, -solid.tip), b = (to - solid.box.center).rotated(x, -solid.tip);
    const double starts[] = {a.x, a.y, a.z}, deltas[] = {b.x - a.x, b.y - a.y, b.z - a.z};
    const double halves[] = {solid.box.size.x * 0.5, solid.box.size.y * 0.5, solid.box.size.z * 0.5};
    double enter = 0.0, leave = 1.0, side = 0.0;
    int axis = -1;
    for (int i = 0; i < 3; ++i) {
        if (std::abs(deltas[i]) < 1e-9) {
            if (std::abs(starts[i]) > halves[i]) {
                return false;
            }
            continue;
        }
        const double way = deltas[i] > 0.0 ? 1.0 : -1.0;
        const double in = (-halves[i] * way - starts[i]) / deltas[i];
        if (in > enter) {
            enter = in;
            axis = i;
            side = -way;
        }
        leave = std::min(leave, (halves[i] * way - starts[i]) / deltas[i]);
    }
    if (axis < 0 || enter >= leave) {
        return false;
    }
    fraction = enter;
    normal = Vec3{axis == 0 ? side : 0.0, axis == 1 ? side : 0.0, axis == 2 ? side : 0.0}.rotated(x, solid.tip);
    return true;
}

}  // namespace

void Shaken::hit(double z, double speed_change) {
    const double behind = std::clamp(z / kEnds, -1.0, 1.0), much = std::max(speed_change, 0.0) / kShakenBy;
    front = std::min(front + much * (1.0 - kOneEnded * (1.0 + behind)), 1.0);
    rear = std::min(rear + much * (1.0 - kOneEnded * (1.0 - behind)), 1.0);
}

void Shaken::settle(double dt) {
    front = std::max(front - dt / kSettles, 0.0);
    rear = std::max(rear - dt / kSettles, 0.0);
}

vehicle::HandlingModifiers Shaken::on(vehicle::HandlingModifiers handling) const {
    for (std::size_t i = 0; i < handling.grip.size(); ++i) {
        handling.grip[i] *= 1.0 - kGripLost * (i < 2 ? front : rear);
    }
    return handling;
}

CrashBody CrashBody::car(const CarSetup& setup) {
    CrashBody body;
    body.setup = setup;
    body.folds = true;
    body.top = top_of(setup);
    body.metal = Crumple(setup.lower.size.x * 0.5, setup.lower.size.z * 0.5);
    return body;
}

CrashBody CrashBody::solid(const CarSetup& setup, std::vector<SolidBox> boxes) {
    CrashBody body;
    body.setup = setup;
    body.top = top_of(setup);
    body.boxes = std::move(boxes);
    return body;
}

std::vector<SolidBox> truck_boxes(const CarSetup& truck) { return {{truck.lower}, {truck.cabin}}; }

std::vector<SolidBox> trailer_boxes() {
    return {{trailer::kDeckBox}, {trailer::kTongueBox}, {trailer::kHeadboardBox}, {trailer::kWedgeBox, trailer::kWedgeTip}};
}

Crashes::Crashes(const OvalTrack& track) : track_(track) {
    if (!track.eight) {
        return;
    }
    const double tall = track.wall_height + kWallFoot;
    for (const StraightWall& wall : straight_walls(track)) {
        cut_places_.push_back(wall.middle);
        cuts_.push_back({{{{0.0, track.wall_height - tall * 0.5, 0.0}, {track.wall_thickness, tall, wall.length}}}});
    }
}

void Crashes::step(double dt) {
    for (CrashBody& body : bodies) {
        body.force = body.torque = {};
        body.shaken.settle(dt);
    }
    const int count = static_cast<int>(bodies.size());
    for (int a = 0; a < count; ++a) {
        CrashBody& car = bodies[static_cast<std::size_t>(a)];
        if (!car.there || !car.folds) {
            continue;
        }
        press_on_walls(a);
        apply(a, kWall, dt);
        for (int b = 0; b < count; ++b) {
            const CrashBody& other = bodies[static_cast<std::size_t>(b)];
            if (b == a || !other.there || (other.folds && b < a)) {
                continue;
            }
            if (!other.folds) {
                press_on_solid(a, b);
            } else if ((other.state.pose.origin - car.state.pose.origin).length() < kNearCars) {
                // Each one's strips carry half of it.
                press_on_car(a, b, false);
                press_on_car(b, a, true);
                press_on_wheels(a, b, false);
                press_on_wheels(b, a, true);
            }
            apply(a, b, dt);
        }
    }
}

// The strips of `a` against the outline of `b`. The pushes are on `a`, unless
// it's all `turned` round.
void Crashes::press_on_car(int a, int b, bool turned) {
    CrashBody& me = bodies[static_cast<std::size_t>(a)];
    CrashBody& other = bodies[static_cast<std::size_t>(b)];
    const Pose &mine = me.state.pose, &its = other.state.pose;
    // Mine in its space.
    const Pose here{its.to_local(mine.origin), its.to_local_direction(mine.right), its.to_local_direction(mine.up), its.to_local_direction(mine.back)};
    if (!may_touch(me.metal, other.metal, here)) {
        return;
    }
    // As they were before this: whichever look comes first mustn't take more.
    const Crumple my_metal = me.metal, its_metal = other.metal;
    for (int node = 0; node < Crumple::kNodes; ++node) {
        const int face = Crumple::face_of(node);
        const Vec3 out = out_of(face), way = here.turn(out);
        // From well inside, so that it still starts outside the other one's
        // undamaged outline when both noses are crushed flat.
        const double length = Crumple::is_end(face) ? 2.0 : 1.0;
        for (int look = 0; look < kPerStrip; ++look) {
            const double along = me.metal.across(node, (look + 0.5) / kPerStrip);
            const Vec3 to = here.to_world(on_outline(my_metal, face, along, 0.0)), from = to - way * length;
            const OutlineHit hit = enter_outline(its_metal, from.x, from.z, to.x, to.z);
            if (!hit.hit) {
                continue;
            }
            const Vec3 at = from + (to - from) * hit.fraction;
            if (std::abs(at.y) > 2.0 * kHalfHeight) {
                continue;  // one's on top of the other
            }
            const double facing = -out_of(hit.face).dot(way);
            const double overlap = (1.0 - hit.fraction) * length - my_metal.dent(node);
            if (facing < kMinFacing || overlap <= 0.0) {
                continue;
            }
            const Vec3 normal = its.turn(out_of(hit.face));
            const Vec3 point = its.to_world(at) - mine.up * (at.y * 0.5);  // half way between their heights
            const double closing = -(me.state.velocity_at(point) - other.state.velocity_at(point)).dot(normal);
            // The two give way one behind the other, near enough half each.
            const double by_me = me.metal.press(node, my_metal.dent(node) + overlap * 0.5, closing);
            // From the shallower of the strip and the spot between strips, or a
            // deep neighbour would drag it in a bit further every step.
            const int facing_it = its_metal.nearest(hit.face, hit.along);
            const double dent = std::min(its_metal.dent(facing_it), its_metal.dent_at(hit.face, hit.along));
            const double by_it = other.metal.press(facing_it, dent + overlap * 0.5, closing);
            double force = 0.25 * (by_me + by_it) * facing / kPerStrip;
            if (me.metal.folded_up(node) && other.metal.folded_up(facing_it) && (beside_core(me, face, along) || beside_core(other, hit.face, hit.along))) {
                // There's nothing left to fold, and nothing solid behind it: the
                // corner tears loose, and the two get past each other.
                force *= std::clamp(1.0 - (overlap * 0.5 - kTearsFrom) / kTearsOver, 0.0, 1.0);
            }
            if (force > 0.0) {
                pushes_.push_back({point, turned ? -normal : normal, force, closing});
            }
        }
    }
}

void Crashes::press_on_boxes(CrashBody& car, const Pose& place, const BodyState* moving, const std::vector<SolidBox>& boxes) {
    const Pose& mine = car.state.pose;
    for (int node = 0; node < Crumple::kNodes; ++node) {
        const int face = Crumple::face_of(node);
        const Vec3 out = out_of(face);
        const double length = Crumple::law(face).depth + kInsideCore;
        for (int look = 0; look < kPerStrip; ++look) {
            const double along = car.metal.across(node, (look + 0.5) / kPerStrip);
            double deepest = 0.0;
            Vec3 point, normal;
            for (const double row : kRows) {
                const Vec3 outer = on_outline(car.metal, face, along, row);
                const Vec3 from = place.to_local(mine.to_world(outer - out * length)), to = place.to_local(mine.to_world(outer));
                for (const SolidBox& box : boxes) {
                    double fraction = 0.0;
                    Vec3 facing_us;
                    if (enter_box(box, from, to, fraction, facing_us) && (1.0 - fraction) * length > deepest) {
                        deepest = (1.0 - fraction) * length;
                        point = place.to_world(from + (to - from) * fraction);
                        normal = place.turn(facing_us);
                    }
                }
            }
            const double facing = -normal.dot(mine.turn(out));
            if (deepest <= 0.0 || facing < kMinFacing) {
                continue;
            }
            const Vec3 speed = car.state.velocity_at(point) - (moving ? moving->velocity_at(point) : Vec3{});
            const double closing = -speed.dot(normal);
            const double force = car.metal.press(node, deepest, closing, normal.y < kFlat) * facing / kPerStrip;
            if (force > 0.0) {
                pushes_.push_back({point, normal, force, closing});
            }
        }
    }
}

void Crashes::press_on_solid(int a, int b) {
    CrashBody& car = bodies[static_cast<std::size_t>(a)];
    const CrashBody& other = bodies[static_cast<std::size_t>(b)];
    double reach = 0.0;
    for (const SolidBox& solid : other.boxes) {
        reach = std::max(reach, solid.box.center.length() + solid.box.size.length() * 0.5);
    }
    if ((other.state.pose.origin - car.state.pose.origin).length() < reach + kNearWall) {
        press_on_boxes(car, other.state.pose, &other.state, other.boxes);
    }
}

void Crashes::press_on_walls(int a) {
    CrashBody& car = bodies[static_cast<std::size_t>(a)];
    const Pose& mine = car.state.pose;
    const TrackCoords middle = track_.coords_facing(mine.origin, -mine.back);
    const double half = track_.track_width * 0.5;
    for (std::size_t i = 0; i < cuts_.size(); ++i) {
        if ((cut_places_[i].origin - mine.origin).length() < cuts_[i][0].box.size.z * 0.5 + kNearWall) {
            press_on_boxes(car, cut_places_[i], nullptr, cuts_[i]);
        }
    }
    if (std::abs(std::abs(middle.lateral) - half - track_.wall_thickness * 0.5) > kNearWall + track_.wall_thickness || (track_.arena && middle.lateral < 0.0)) {
        return;
    }
    const double side = middle.lateral > 0.0 ? 1.0 : -1.0;
    // Somebody who made it over meets the back of it.
    const bool behind = std::abs(middle.lateral) > half + track_.wall_thickness * 0.5;
    for (int node = 0; node < Crumple::kNodes; ++node) {
        const int face = Crumple::face_of(node);
        const Vec3 out = mine.turn(out_of(face));
        double deepest = 0.0;
        Vec3 point, normal;
        for (const double row : kRows) {
            const Vec3 outer = mine.to_world(on_outline(car.metal, face, car.metal.place(node), row));
            const TrackCoords at = track_.coords(outer, middle.along);
            if (!track_.walled(at.along)) {
                continue;
            }
            const Pose foot = track_.pose_at(at.along, side * (half + (behind ? track_.wall_thickness : 0.0)));
            const Vec3 facing_us = foot.right * (behind ? side : -side);
            const Vec3 off = outer - foot.origin;
            const double height = off.dot(foot.up), facing = -facing_us.dot(out);
            if (height > track_.wall_height || height < -kWallFoot || facing < kMinFacing) {
                continue;
            }
            const double pushed = std::min(-off.dot(facing_us) / facing, Crumple::law(face).depth);
            if (pushed > deepest) {
                deepest = pushed;
                point = outer - out * pushed;
                normal = facing_us;
            }
        }
        if (deepest > 0.0) {
            const double closing = -car.state.velocity_at(point).dot(normal);
            const double force = car.metal.press(node, deepest, closing) * -normal.dot(out);
            if (force > 0.0) {
                pushes_.push_back({point, normal, force, closing});
            }
        }
    }
}

void Crashes::apply(int a, int b, double dt) {
    double total = 0.0, closing = 0.0;
    Vec3 point, normal;
    for (const Push& push : pushes_) {
        total += push.force;
        closing += push.closing * push.force;
        point += push.point * push.force;
        normal += push.normal * push.force;
    }
    if (!(total > 0.0) || normal.length() < total * 0.01) {
        pushes_.clear();
        return;
    }
    closing /= total;
    point = point * (1.0 / total);
    normal = normal.normalized();
    CrashBody& me = bodies[static_cast<std::size_t>(a)];
    CrashBody* other = b == kWall ? nullptr : &bodies[static_cast<std::size_t>(b)];
    const auto gives = [&](const Push& push) { return give(me, push.point, push.normal) + (other ? give(*other, push.point, push.normal) : 0.0); };
    // At racing speed a step is a tenth of the whole crash; without this the
    // last one would overshoot and throw the two back.
    const double needed = (std::max(closing, 0.0) + kPartingSpeed) / (gives({point, normal}) * dt);
    const double ease = std::min(1.0, needed / total);
    const double past = other && other->folds ? to_get_past(me, *other) : std::numeric_limits<double>::infinity();
    Vec3 sum;
    double expected = 0.0;
    for (const Push& push : pushes_) {
        Vec3 slide = me.state.velocity_at(push.point) - (other ? other->state.velocity_at(push.point) : Vec3{});
        slide = slide - push.normal * slide.dot(push.normal);
        const double pressing = push.force * ease, sliding = slide.length();
        Vec3 force = push.normal * pressing;
        if (sliding > 1e-3) {
            force += slide * (-kFriction * pressing * std::min(1.0, sliding / kFrictionSpeed) / sliding);
        }
        sum += force;
        me.torque += (push.point - me.state.center_of_mass).cross(force);
        if (other) {
            other->torque += (push.point - other->state.center_of_mass).cross(-force);
        }
        const double meets = std::max(push.closing, 0.0), heavy = 1.0 / gives(push);
        const double left = meets * meets - 2.0 * past / heavy;  // of its square, once they're past
        expected = std::max(expected, heavy * (left > 0.0 ? meets - std::sqrt(left) : meets * (1.0 + kBounce)));
    }
    pushes_.clear();
    const double hard = std::max(sum.length() - kLeaning, 0.0);
    const double crash = hard / std::max(sum.length(), 1e-9);  // the part of it that is one
    const auto feel = [&](CrashBody& body, const Vec3& by, const Vec3& way, int from) {
        body.force += by;
        if (!body.folds) {
            return;
        }
        const Vec3 at = body.state.pose.to_local(point);
        if (from != kWall && bodies[static_cast<std::size_t>(from)].drives) {
            // Off-centre hits swing a car round, and it takes a moment to settle.
            body.torque.y += (point - body.state.center_of_mass).cross(by).y * kTwist * crash;
            body.shaken.hit(at.z, hard * dt / body.setup.mass);
        }
        auto press = std::find_if(body.presses.begin(), body.presses.end(), [from](const Press& p) { return p.other == from; });
        if (press == body.presses.end()) {
            press = body.presses.insert(body.presses.end(), Press{from, {}, {}, 0.0, 0.0, 0.0});
        }
        const double weight = by.length() * dt;
        press->point += at * weight;
        press->push += body.state.pose.to_local_direction(way) * weight;
        press->weight += weight;
        press->impulse += hard * dt;
        press->expected = std::max(press->expected, expected);
    };
    feel(me, sum, normal, b);
    if (other) {
        feel(*other, -sum, -normal, a);
    }
}

}  // namespace dh::port
