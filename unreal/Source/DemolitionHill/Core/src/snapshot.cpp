// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/snapshot.hpp"

#include <algorithm>
#include <cmath>

namespace dh::port {
namespace {

constexpr double kMostLead = 0.5;     // s a body is carried past its last snapshot
constexpr double kEase = 0.09;        // s a wrong guess takes to go away
constexpr double kEaseLimit = 4.0;    // m; anything further is just moved
constexpr double kSnap = 4.0;         // m; our own car likewise
constexpr double kSnapTurn = 1.2;     // rad
constexpr double kGain = 0.2;         // share of the error corrected per snapshot
constexpr double kTippedUp = 0.3;     // m higher or lower than it should be
constexpr double kTippedBy = 0.3;     // rad
constexpr int kTippedFor = 45;        // snapshots like that before we put it right
constexpr int kOffFor = 3;            // snapshots off the trailer before we drive ourselves
constexpr std::size_t kHistory = 256;  // steps
constexpr std::size_t kClockSamples = 90;  // snapshots, three seconds
constexpr int kStallSamples = 8;           // this many late in a row is how it is now
constexpr double kStall = 0.06;            // s
constexpr double kJump = 24.0;             // ticks
constexpr double kNudge = 0.05;
constexpr double kMostNudge = 0.25;        // ticks per tick

std::uint8_t share(double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); }
double from_share(std::uint8_t v) { return v / 255.0; }
std::uint8_t signed_share(double v) { return static_cast<std::uint8_t>(static_cast<std::int8_t>(std::lround(std::clamp(v, -1.0, 1.0) * 127.0))); }
double from_signed(std::uint8_t v) { return std::max(static_cast<std::int8_t>(v) / 127.0, -1.0); }

// 0 for an automatic, or for what's no gear at all.
constexpr int kMostGears = 8;
std::uint8_t gear_byte(int gear) { return static_cast<std::uint8_t>(gear < -1 || gear > kMostGears ? 0 : gear + 2); }
int gear_from(std::uint8_t v) { return v == 0 || v > kMostGears + 2 ? vehicle::kAutomatic : v - 2; }

std::array<float, 3> pack(const Vec3& v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }
Vec3 unpack(const std::array<float, 3>& v) { return {v[0], v[1], v[2]}; }
bool sound(const std::array<float, 3>& v, double most) {
    return std::all_of(v.begin(), v.end(), [most](float each) { return std::isfinite(each) && std::abs(each) <= most; });
}

Vec3 turned(const Quat& q, const Vec3& v) {
    const Vec3 u{q.x, q.y, q.z};
    return v + (u.cross(v) * q.w + u.cross(u.cross(v))) * 2.0;
}

}  // namespace

Quat Quat::operator*(const Quat& o) const {
    return {w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x,
            w * o.z + x * o.y - y * o.x + z * o.w, w * o.w - x * o.x - y * o.y - z * o.z};
}

Quat Quat::normalized() const {
    const double l = std::sqrt(x * x + y * y + z * z + w * w);
    return l > 1e-9 ? Quat{x / l, y / l, z / l, w / l} : Quat{};
}

double Quat::angle() const {
    return 2.0 * std::atan2(std::sqrt(x * x + y * y + z * z), std::abs(w));
}

Quat Quat::part(double how_much) const {
    const double sine = std::sqrt(x * x + y * y + z * z);
    if (sine < 1e-9) {
        return {};
    }
    const Vec3 axis = Vec3{x, y, z} * ((w < 0.0 ? -1.0 : 1.0) / sine);
    return about(axis * (angle() * how_much));
}

Quat Quat::about(const Vec3& turn) {
    const double angle = turn.length();
    if (angle < 1e-9) {
        return {};
    }
    const Vec3 v = turn * (std::sin(angle * 0.5) / angle);
    return {v.x, v.y, v.z, std::cos(angle * 0.5)};
}

Quat turn_of(const Pose& p) {
    // The columns are the pose's own axes.
    const double m00 = p.right.x, m11 = p.up.y, m22 = p.back.z;
    const double trace = m00 + m11 + m22;
    Quat q;
    if (trace > 0.0) {
        const double s = std::sqrt(trace + 1.0) * 2.0;
        q = {(p.up.z - p.back.y) / s, (p.back.x - p.right.z) / s, (p.right.y - p.up.x) / s, 0.25 * s};
    } else if (m00 > m11 && m00 > m22) {
        const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
        q = {0.25 * s, (p.up.x + p.right.y) / s, (p.back.x + p.right.z) / s, (p.up.z - p.back.y) / s};
    } else if (m11 > m22) {
        const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
        q = {(p.up.x + p.right.y) / s, 0.25 * s, (p.back.y + p.up.z) / s, (p.back.x - p.right.z) / s};
    } else {
        const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
        q = {(p.back.x + p.right.z) / s, (p.back.y + p.up.z) / s, 0.25 * s, (p.right.y - p.up.x) / s};
    }
    return q.normalized();
}

Pose pose_from(const Vec3& origin, const Quat& turn) {
    return {origin, turned(turn, {1.0, 0.0, 0.0}), turned(turn, {0.0, 1.0, 0.0}), turned(turn, {0.0, 0.0, 1.0})};
}

Bytes encode_snapshot(const Snapshot& shot) {
    const bool rig = shot.bodies.size() > shot.cars.size();
    Writer w;
    w.u8(shot.round);
    w.u32(shot.tick);
    w.u32(shot.go);
    w.u16(shot.heard);
    w.u8(static_cast<std::uint8_t>(std::clamp(shot.heard_ago * 1000.0, 0.0, 255.0)));
    w.u8(static_cast<std::uint8_t>((shot.flagged ? 1 : 0) | (shot.finished ? 2 : 0) | (shot.health.empty() ? 0 : 4) | (shot.race.empty() ? 0 : 8) | (shot.derby.empty() ? 0 : 16)));
    if (rig) {
        w.f32(static_cast<float>(shot.hill.truck_laps));
        w.u8(static_cast<std::uint8_t>(shot.hill.winner));
        w.u8(static_cast<std::uint8_t>(shot.hill.second));
    }
    for (const CarNews& car : shot.cars) {
        w.u8(share(car.hold));
        w.u8(static_cast<std::uint8_t>((car.holding ? 1 : 0) | (car.lapped ? 2 : 0) | (car.alive ? 4 : 0) | (car.aboard ? 8 : 0)));
        w.u8(car.resets);
        w.u8(car.repairs);
    }
    for (const Health& car : shot.health) {
        for (const std::uint8_t zone : car) {
            w.u8(zone);
        }
    }
    for (const RaceRound::Progress& car : shot.race) {
        w.f32(static_cast<float>(car.covered));
        w.f32(static_cast<float>(car.time));
        w.f32(static_cast<float>(car.best));
        w.u8(static_cast<std::uint8_t>(car.laps));
        w.u8(static_cast<std::uint8_t>((car.home ? 1 : 0) | (car.out ? 2 : 0)));
    }
    if (!shot.derby.empty()) {
        w.f32(static_cast<float>(shot.derby_time));
    }
    for (const DerbyRound::Car& car : shot.derby) {
        w.f32(static_cast<float>(car.since_hit));
        w.f32(static_cast<float>(car.lasted));
        w.u16(static_cast<std::uint16_t>(std::min(car.hits, 0xffff)));
        w.u8(static_cast<std::uint8_t>(car.went));
        w.u8(car.idle ? 1 : 0);
    }
    for (const BodyNow& body : shot.bodies) {
        const Quat turn = turn_of(body.state.pose);
        net::BodyState out;
        out.position = pack(body.state.pose.origin);
        out.rotation = {static_cast<float>(turn.x), static_cast<float>(turn.y), static_cast<float>(turn.z), static_cast<float>(turn.w)};
        out.linear_velocity = pack(body.state.linear_velocity);
        out.angular_velocity = pack(body.state.angular_velocity);
        out.extra = {share(body.input.throttle), share(body.input.brake), signed_share(body.input.steer), static_cast<std::uint8_t>((body.input.handbrake ? 1 : 0) | (body.horn ? 2 : 0)), gear_byte(body.input.gear), 0};
        net::encode_body(out, w);
    }
    return w.bytes();
}

bool decode_snapshot(const Bytes& data, const std::vector<Vec3>& centers, int cars, Snapshot& shot) {
    Reader in(data);
    std::uint8_t ago = 0, bits = 0;
    const bool rig = centers.size() > static_cast<std::size_t>(cars);
    shot = {};
    if (!in.u8(shot.round) || !in.u32(shot.tick) || !in.u32(shot.go) || !in.u16(shot.heard) || !in.u8(ago) || !in.u8(bits)) {
        return false;
    }
    shot.heard_ago = ago / 1000.0;
    shot.flagged = (bits & 1) != 0;
    shot.finished = (bits & 2) != 0;
    if (rig) {
        float laps = 0.0f;
        std::uint8_t winner = 0, second = 0;
        if (!in.f32(laps) || !std::isfinite(laps) || !in.u8(winner) || !in.u8(second)) {
            return false;
        }
        shot.hill.truck_laps = laps;
        shot.hill.finished = shot.finished;
        shot.hill.winner = winner < cars ? winner : -1;
        shot.hill.second = second < cars ? second : -1;
    }
    shot.cars.resize(static_cast<std::size_t>(cars));
    for (CarNews& car : shot.cars) {
        std::uint8_t hold = 0, what = 0;
        if (!in.u8(hold) || !in.u8(what) || !in.u8(car.resets) || !in.u8(car.repairs)) {
            return false;
        }
        car.hold = from_share(hold);
        car.holding = (what & 1) != 0;
        car.lapped = (what & 2) != 0;
        car.alive = (what & 4) != 0;
        car.aboard = (what & 8) != 0;
        shot.hill.cars.push_back({car.hold, car.holding, car.lapped});
    }
    if ((bits & 4) != 0) {
        shot.health.resize(shot.cars.size());
        for (Health& car : shot.health) {
            for (std::uint8_t& zone : car) {
                if (!in.u8(zone)) {
                    return false;
                }
            }
        }
    }
    if ((bits & 8) != 0) {
        shot.race.resize(shot.cars.size());
        for (RaceRound::Progress& car : shot.race) {
            float covered = 0.0f, time = 0.0f, best = 0.0f;
            std::uint8_t laps = 0, what = 0;
            if (!in.f32(covered) || !in.f32(time) || !in.f32(best) || !in.u8(laps) || !in.u8(what) || !std::isfinite(covered + time + best)) {
                return false;
            }
            car = {covered, time, best, laps, (what & 1) != 0, (what & 2) != 0};
        }
    }
    if ((bits & 16) != 0) {
        float time = 0.0f;
        if (!in.f32(time) || !std::isfinite(time)) {
            return false;
        }
        shot.derby_time = time;
        shot.derby.resize(shot.cars.size());
        for (DerbyRound::Car& car : shot.derby) {
            float since = 0.0f, lasted = 0.0f;
            std::uint16_t hits = 0;
            std::uint8_t went = 0, idle = 0;
            if (!in.f32(since) || !in.f32(lasted) || !in.u16(hits) || !in.u8(went) || !in.u8(idle) || !std::isfinite(since + lasted) || went > cars) {
                return false;
            }
            car = {since, lasted, hits, went, idle != 0};
        }
    }
    if (in.remaining() != centers.size() * net::kEncodedBodySize) {
        return false;
    }
    for (const Vec3& center : centers) {
        net::BodyState body;
        if (!net::decode_body(in, body) || !sound(body.linear_velocity, 200.0) || !sound(body.angular_velocity, 100.0)) {
            return false;
        }
        BodyNow now;
        now.state.pose = pose_from(unpack(body.position), Quat{body.rotation[0], body.rotation[1], body.rotation[2], body.rotation[3]}.normalized());
        now.state.center_of_mass = now.state.pose.to_world(center);
        now.state.linear_velocity = unpack(body.linear_velocity);
        now.state.angular_velocity = unpack(body.angular_velocity);
        now.input.throttle = from_share(body.extra[0]);
        now.input.brake = from_share(body.extra[1]);
        now.input.steer = from_signed(body.extra[2]);
        now.input.handbrake = (body.extra[3] & 1) != 0;
        now.horn = (body.extra[3] & 2) != 0;
        now.input.gear = gear_from(body.extra[4]);
        shot.bodies.push_back(now);
    }
    return true;
}

Bytes encode_input(const InputNews& news) {
    Writer w;
    w.u8(news.round);
    w.u16(news.number);
    w.u8(share(news.input.throttle));
    w.u8(share(news.input.brake));
    w.u8(signed_share(news.input.steer));
    w.u8(static_cast<std::uint8_t>((news.input.handbrake ? 1 : 0) | (news.horn ? 2 : 0) | (news.back ? 4 : 0) | static_cast<int>(news.help) << 3));
    w.u8(gear_byte(news.input.gear));
    w.u8(news.resets);
    w.u8(news.uses);
    return w.bytes();
}

bool decode_input(const Bytes& data, InputNews& news) {
    Reader in(data);
    std::uint8_t throttle = 0, brake = 0, steer = 0, held = 0, gear = 0;
    if (!in.u8(news.round) || !in.u16(news.number) || !in.u8(throttle) || !in.u8(brake) || !in.u8(steer) || !in.u8(held) || (held >> 3) >= static_cast<int>(Help::Count) || !in.u8(gear) || !in.u8(news.resets) || !in.u8(news.uses) || in.remaining() != 0) {
        return false;
    }
    news.input = {};
    news.input.throttle = from_share(throttle);
    news.input.brake = from_share(brake);
    news.input.steer = from_signed(steer);
    news.input.handbrake = (held & 1) != 0;
    news.horn = (held & 2) != 0;
    news.back = (held & 4) != 0;
    news.help = static_cast<Help>(held >> 3);
    news.input.gear = gear_from(gear);
    return true;
}

std::vector<Bytes> encode_knocks(std::uint8_t round, const std::vector<KnockNews>& knocks) {
    constexpr std::size_t kEach = 1 + 6 + 3 + 2 + 2 + 1 + damage::kZoneCount;
    constexpr std::size_t kMost = (kMessageMost - 2) / kEach;
    std::vector<Bytes> all;
    for (std::size_t from = 0; from < knocks.size(); from += kMost) {
        Writer w;
        w.u8(round);
        for (std::size_t i = from; i < std::min(from + kMost, knocks.size()); ++i) {
            const KnockNews& it = knocks[i];
            w.u8(static_cast<std::uint8_t>(it.car));
            w.half(it.impact.point.x);
            w.half(it.impact.point.y);
            w.half(it.impact.point.z);
            w.u8(signed_share(it.impact.push.x));
            w.u8(signed_share(it.impact.push.y));
            w.u8(signed_share(it.impact.push.z));
            w.half(it.impact.impulse * 0.1);  // up to 65504 of them
            w.half(it.impact.damage);
            w.u8(it.repairs);
            for (const std::uint8_t zone : it.health) {
                w.u8(zone);
            }
        }
        all.push_back(w.bytes());
    }
    return all;
}

bool decode_knocks(const Bytes& data, std::uint8_t round, int cars, std::vector<KnockNews>& knocks) {
    Reader in(data);
    std::uint8_t of = 0;
    if (!in.u8(of) || of != round) {
        return false;
    }
    while (in.remaining() > 0) {
        KnockNews it;
        std::uint8_t car = 0, x = 0, y = 0, z = 0;
        if (!in.u8(car) || car > cars || !in.half(it.impact.point.x) || !in.half(it.impact.point.y) || !in.half(it.impact.point.z) || !in.u8(x) || !in.u8(y) ||
            !in.u8(z) || !in.half(it.impact.impulse) || !in.half(it.impact.damage) || !in.u8(it.repairs)) {
            return false;
        }
        for (std::uint8_t& zone : it.health) {
            if (!in.u8(zone)) {
                return false;
            }
        }
        it.car = car;
        it.impact.push = Vec3{from_signed(x), from_signed(y), from_signed(z)}.normalized();
        it.impact.impulse *= 10.0;
        if (it.impact.point.length() > 20.0 || it.impact.push.length() < 0.5 || it.impact.impulse < 0.0 || it.impact.damage < 0.0) {
            return false;
        }
        knocks.push_back(it);
    }
    return true;
}

void RoundTrip::sent(std::uint16_t number, double now) {
    at_[number % at_.size()] = now;
    number_[number % at_.size()] = number;
}

void RoundTrip::heard(std::uint16_t number, double held, double now) {
    const std::size_t at = number % at_.size();
    if (number_[at] != number || at_[at] == 0.0 || (samples_ > 0 && !newer(number, last_))) {
        return;
    }
    last_ = number;
    const double sample = std::clamp(now - at_[at] - held, 0.0, 1.0);
    // Quick at first, then steady.
    ++samples_;
    seconds_ += (sample - seconds_) * std::max(1.0 / samples_, 0.03);
}

void SnapshotClock::add(std::uint32_t tick, double now) {
    const double sample = now - tick / kTicksPerSecond;
    const bool first = samples_.empty();
    late_ = !first && sample > offset_ + kStall ? late_ + 1 : 0;
    samples_.push_back(sample);
    if (late_ >= kStallSamples) {
        samples_.erase(samples_.begin(), samples_.end() - kStallSamples);
        late_ = 0;
    } else if (samples_.size() > kClockSamples) {
        samples_.erase(samples_.begin());
    }
    offset_ = *std::min_element(samples_.begin(), samples_.end());
    if (first) {
        tick_ = estimate(now);
    }
}

double SnapshotClock::advance(double now) {
    tick_ += 1.0;
    const double behind = estimate(now) - tick_;
    tick_ += std::abs(behind) > kJump ? behind : std::clamp(behind * kNudge, -kMostNudge, kMostNudge);
    return tick_;
}

void GuestView::Errors::add(double error, double at, int who) {
    sum += error;
    if (error > worst) {
        worst = error;
        worst_at = at;
        worst_who = who;
    }
    ++count;
}

GuestView::GuestView(int me, int cars, std::vector<Vec3> centers) : me_(me), cars_(cars), centers_(std::move(centers)), eases_(centers_.size()), placed_at_(centers_.size(), -1.0) {}

void GuestView::heard(Snapshot shot, double now, double round_trip) {
    if (shot.bodies.size() != centers_.size() || (!waiting_.empty() && shot.tick <= waiting_.back().tick) || (ready() && shot.tick <= newest_.tick)) {
        return;  // came late
    }
    clock_.add(shot.tick, now);
    round_trip_ = round_trip;
    waiting_.push_back(std::move(shot));
}

double GuestView::lead(const Snapshot& shot, int) const {
    return std::clamp((present_ - shot.tick) / kTicksPerSecond, 0.0, kMostLead);
}

// Where it will be if it keeps its speed and goes on turning as it was.
GuestView::Moment GuestView::carried(const Snapshot& shot, int body) const {
    const BodyState& from = shot.bodies[static_cast<std::size_t>(body)].state;
    const double ahead = lead(shot, body);
    const Vec3& v = from.linear_velocity;
    const Vec3& w = from.angular_velocity;
    return {present_, from.center_of_mass + v * ahead + w.cross(v) * (0.5 * ahead * ahead), (Quat::about(w * ahead) * turn_of(from.pose)).normalized(),
            v + w.cross(v) * ahead, w};
}

BodyState GuestView::state(int body, const Moment& at) const {
    BodyState out;
    out.pose = pose_from({}, at.turn);
    out.pose.origin = at.center - out.pose.turn(centers_[static_cast<std::size_t>(body)]);
    out.center_of_mass = at.center;
    out.linear_velocity = at.velocity;
    out.angular_velocity = at.spin;
    return out;
}

BodyNow GuestView::shown(int body) const {
    Moment at = carried(newest_, body);
    const Ease& ease = eases_[static_cast<std::size_t>(body)];
    at.center += ease.off;
    at.turn = (ease.turn * at.turn).normalized();
    const BodyNow& told = newest_.bodies[static_cast<std::size_t>(body)];
    return {state(body, at), told.input, told.horn};
}

void GuestView::step(const BodyState& mine, double now) {
    fix_ = {};
    if (!clock_.ready()) {
        return;
    }
    const double before = present_;
    present_ = clock_.advance(now) + round_trip_ * kTicksPerSecond;
    if (std::abs(present_ - before) > kJump) {
        history_.clear();  // those times mean nothing now
        shown_.clear();
        shown_at_.clear();
    }
    if (!riding_) {
        history_.push_back({present_, mine.center_of_mass, turn_of(mine.pose), mine.linear_velocity, mine.angular_velocity});
        if (history_.size() > kHistory) {
            history_.erase(history_.begin());
        }
    }
    const double keep = std::exp(-1.0 / (kTicksPerSecond * kEase));
    for (Ease& ease : eases_) {
        ease.off = ease.off * keep;
        ease.turn = ease.turn.part(keep);
    }
    std::vector<Snapshot> all;
    all.swap(waiting_);
    for (Snapshot& each : all) {
        take(std::move(each), fix_.any ? fix_.to : mine);
    }
    if (ready()) {
        std::vector<Vec3> now_shown;
        for (int i = 0; i < static_cast<int>(centers_.size()); ++i) {
            now_shown.push_back(i == me_ ? Vec3{} : shown(i).state.center_of_mass);
        }
        shown_.push_back(std::move(now_shown));
        shown_at_.push_back(present_);
        if (shown_.size() > 90) {
            shown_.erase(shown_.begin());
            shown_at_.erase(shown_at_.begin());
        }
    }
}

void GuestView::take(Snapshot shot, const BodyState& mine) {
    // How far off were the others when we showed this moment?
    for (std::size_t i = shown_at_.size(); i-- > 1;) {
        if (shown_at_[i - 1] <= shot.tick && shot.tick <= shown_at_[i]) {
            const double t = (shot.tick - shown_at_[i - 1]) / std::max(shown_at_[i] - shown_at_[i - 1], 1e-3);
            for (std::size_t k = 0; k < centers_.size(); ++k) {
                if (k < shot.cars.size() && shot.cars[k].resets != newest_.cars[k].resets) {
                    placed_at_[k] = present_;  // what we showed until now was fair enough
                }
                if (static_cast<int>(k) != me_ && shown_at_[i - 1] > placed_at_[k]) {
                    others.add((shown_[i - 1][k] + (shown_[i][k] - shown_[i - 1][k]) * t - shot.bodies[k].state.center_of_mass).length(), shot.tick, static_cast<int>(k));
                }
            }
            break;
        }
    }
    const bool first = !ready();
    std::vector<Moment> was;
    for (int i = 0; !first && i < static_cast<int>(centers_.size()); ++i) {
        const BodyState now = shown(i).state;
        was.push_back({present_, now.center_of_mass, turn_of(now.pose), {}, {}});
    }
    const bool moved = first || shot.cars[static_cast<std::size_t>(me_)].resets != newest_.cars[static_cast<std::size_t>(me_)].resets;
    newest_ = std::move(shot);
    for (int i = 0; i < static_cast<int>(centers_.size()); ++i) {
        Ease& ease = eases_[static_cast<std::size_t>(i)];
        const Moment now = carried(newest_, i);
        const Vec3 off = first ? Vec3{0.0, kEaseLimit * 2.0, 0.0} : was[static_cast<std::size_t>(i)].center - now.center;
        ease = off.length() > kEaseLimit ? Ease{} : Ease{off, (was[static_cast<std::size_t>(i)].turn * now.turn.inverse()).normalized()};
    }

    const CarNews& news = newest_.cars[static_cast<std::size_t>(me_)];
    Ease& own_ease = eases_[static_cast<std::size_t>(me_)];
    if (news.aboard || !news.alive) {
        off_for_ = 0;
        if (!riding_ || moved) {
            const Moment now = carried(newest_, me_);
            const Vec3 off = mine.center_of_mass - now.center;
            own_ease = moved || off.length() > kEaseLimit ? Ease{} : Ease{off, (turn_of(mine.pose) * now.turn.inverse()).normalized()};
            riding_ = true;
        }
        return;
    }
    if (moved) {
        // Put back on the track, or on the grid.
        riding_ = false;
        history_.clear();
        fix_ = {true, true, newest_.bodies[static_cast<std::size_t>(me_)].state};
        return;
    }
    if (riding_) {
        if (++off_for_ >= kOffFor) {
            // On from where we show it.
            riding_ = false;
            history_.clear();
            fix_ = {true, false, shown(me_).state};
        }
        return;
    }
    correct(mine);
}

// The part of a turn that's about this axis.
Quat about_axis(const Quat& turn, const Vec3& axis) {
    const double along = turn.x * axis.x + turn.y * axis.y + turn.z * axis.z;
    const Quat part{axis.x * along, axis.y * along, axis.z * along, turn.w};
    return along * along + turn.w * turn.w > 1e-9 ? part.normalized() : Quat{};
}

// Against where we had it at the snapshot's tick. Comparing with the last
// input the host had by then would add the jitter of both PCs' frames.
void GuestView::correct(const BodyState& mine) {
    std::size_t b = history_.size();
    while (b > 0 && history_[b - 1].at >= newest_.tick) {
        --b;
    }
    if (b == 0 || b >= history_.size()) {
        return;
    }
    const Moment& from = history_[b - 1];
    const Moment& to = history_[b];
    const double t = std::clamp((newest_.tick - from.at) / std::max(to.at - from.at, 1e-3), 0.0, 1.0);
    const BodyState& host = newest_.bodies[static_cast<std::size_t>(me_)].state;
    const Vec3 off = host.center_of_mass - (from.center + (to.center - from.center) * t);
    const Quat past = (((to.turn * from.turn.inverse()).normalized()).part(t) * from.turn).normalized();
    const Quat turn = (turn_of(host.pose) * past.inverse()).normalized();
    own.add(off.length(), newest_.tick, me_);
    lifted = std::max(lifted, -off.y);
    strayed = strayed - host.pose.to_local_direction(off);
    // The springs find the right height and tilt by themselves: it's the same
    // road. Helping them with news that's this old would press the car into the
    // ground, and they'd throw it up again. So only when it's still wrong after
    // any jump would be over, because it stands on something else.
    const Vec3 up = host.pose.up;
    const Quat heading = about_axis(turn, up);
    const bool tipped = std::abs(off.dot(up)) > kTippedUp || (turn * heading.inverse()).normalized().angle() > kTippedBy;
    tipped_for_ = tipped ? tipped_for_ + 1 : 0;
    const bool jump = off.length() > kSnap || heading.angle() > kSnapTurn || tipped_for_ >= kTippedFor;
    if (jump) {
        tipped_for_ = 0;
    }
    jumps += jump ? 1 : 0;
    const double gain = jump ? 1.0 : kGain;
    Vec3 shift = off * gain;
    Quat twist = turn.part(gain);
    Vec3 faster = (host.linear_velocity - (from.velocity + (to.velocity - from.velocity) * t)) * gain;
    Vec3 quicker = (host.angular_velocity - (from.spin + (to.spin - from.spin) * t)) * gain;
    if (!jump) {
        shift = shift - up * shift.dot(up);
        faster = faster - up * faster.dot(up);
        twist = heading.part(gain);
        quicker = up * quicker.dot(up);
    }
    Moment now{present_, mine.center_of_mass + shift, (twist * turn_of(mine.pose)).normalized(), mine.linear_velocity + faster, mine.angular_velocity + quicker};
    fix_ = {true, jump || fix_.jump, state(me_, now)};
    // So that the next snapshots don't find the same error again.
    for (std::size_t i = b - 1; i < history_.size(); ++i) {
        Moment& each = history_[i];
        each.center += shift;
        each.turn = (twist * each.turn).normalized();
        each.velocity += faster;
        each.spin += quicker;
    }
}

}  // namespace dh::port
