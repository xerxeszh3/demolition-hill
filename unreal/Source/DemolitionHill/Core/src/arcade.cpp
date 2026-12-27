// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/arcade.hpp"

#include <algorithm>
#include <cctype>
#include <limits>

namespace dh::port {
namespace {

constexpr LootInfo kLoot[] = {
    {"", "", 0, 0.0, 0.0},
    {"Nitro", "A burst of speed", 1, 0.5, 4.0},
    {"Oil slick", "Spills behind you", 1, 4.0, 0.7},
    {"Wrench", "Throw it ahead", 1, 1.5, 2.2},
    {"Toolbox", "Three wrenches", 3, 0.0, 1.6},
    {"Cherry bomb", "Lights as you throw it", 1, 1.2, 1.8},
    {"Spare tire", "Rolls and bounces off walls", 1, 2.0, 1.4},
    {"Tow hook", "Reels in the car ahead", 1, 0.0, 2.2},
    {"Mud bucket", "Blinds everyone ahead", 1, 0.0, 1.5},
    {"Scrap armor", "Stops the next hit", 1, 2.6, 0.8},
    {"Duct tape", "Patches up your car", 1, 0.0, 0.0},
};
constexpr double kRepairChance = 4.0;  // in a wreck

constexpr double kSeconds[] = {1.4, 2.4, 2.6, 5.0, 12.0, 2.0};
constexpr double kRowSpacing = 150.0, kFirstRow = 90.0;  // m
constexpr double kSpinGrip = 0.25, kSpinSlows = 0.8;
constexpr double kNitroPush = 7.0, kNitroTop = 55.0;     // m/s², m/s
constexpr double kHookPush = 7.0, kHookDrag = 3.0, kHookFaster = 14.0;
constexpr double kBangSpin = 5.5, kBangDamage = 9500.0, kBangKick = 7.0;
constexpr double kHitDamage = 4200.0;
constexpr double kTowAfter = 1.2;  // s, so that one sees what happened

constexpr double kLife[] = {2.8, 9.0, 1.7, kOilLasts};
constexpr double kRadius[] = {0.45, 0.4, 0.35, 1.9};
constexpr double kHeight[] = {0.75, 0.36, 0.2, 0.0};
constexpr std::size_t kMostThings = 48;
constexpr double kWrenchTurn = 1.3, kWrenchSees = 45.0;  // rad/s, m
constexpr double kBombFalls = 16.0;                      // m/s²
constexpr double kOwnerSafe = 0.7;                       // s

constexpr std::uint8_t kArcadeNews = 255;  // more than there can be cars

double mix(double a, double b, double t) { return a + (b - a) * t; }
std::size_t at(int i) { return static_cast<std::size_t>(i); }
template <typename E>
bool valid(int v) {
    return v >= 0 && v < static_cast<int>(E::Count);
}
bool sane(const Vec3& v, double most) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && v.length() < most; }
Vec3 flat(const Vec3& v) { return {v.x, 0.0, v.z}; }

}  // namespace

const LootInfo& loot(Loot what) { return kLoot[valid<Loot>(static_cast<int>(what)) ? static_cast<int>(what) : 0]; }

Loot open_crate(double rank, double battered, double dice) {
    std::array<double, static_cast<std::size_t>(Loot::Count)> chances{};
    double total = 0.0;
    for (std::size_t i = 1; i < chances.size(); ++i) {
        chances[i] = static_cast<Loot>(i) == Loot::Repair ? kRepairChance * std::clamp(battered, 0.0, 1.0) : mix(kLoot[i].first, kLoot[i].last, std::clamp(rank, 0.0, 1.0));
        total += chances[i];
    }
    double pick = dice * total;
    for (std::size_t i = 1; i < chances.size(); ++i) {
        pick -= chances[i];
        if (pick < 0.0 && chances[i] > 0.0) {
            return static_cast<Loot>(i);
        }
    }
    return Loot::Wrench;
}

double lasts(Effect effect) { return kSeconds[static_cast<int>(effect)]; }

void make_arcade(CarSetup& car) {
    car.params.engine.torque_scale *= kArcadePower;
    car.params.grip_scale *= kArcadeGrip * kNitroGrip;
}

bool ArcadeEvent::operator==(const ArcadeEvent& o) const {
    return kind == o.kind && a == o.a && b == o.b && c == o.c && d == o.d && wait == o.wait && at.x == o.at.x && at.y == o.at.y && at.z == o.at.z &&
           velocity.x == o.velocity.x && velocity.y == o.velocity.y && velocity.z == o.velocity.z;
}

// --- Over the network -------------------------------------------------------------

std::vector<Bytes> encode_arcade(std::uint8_t round, const std::vector<ArcadeEvent>& events) {
    constexpr std::size_t kEach = 30;  // at most
    std::vector<Bytes> all;
    Writer w;
    const auto begin = [&] {
        w = Writer();
        w.u8(round);
        w.u8(kArcadeNews);
    };
    const auto vector = [&](const Vec3& v) {
        for (const double each : {v.x, v.y, v.z}) {
            w.f32(static_cast<float>(each));
        }
    };
    begin();
    for (const ArcadeEvent& it : events) {
        if (w.bytes().size() + kEach > kMessageMost) {
            all.push_back(w.bytes());
            begin();
        }
        w.u8(it.kind);
        switch (it.kind) {
            case ArcadeEvent::Crate: w.u8(static_cast<std::uint8_t>(it.a)); break;
            case ArcadeEvent::Carry:
                w.u8(static_cast<std::uint8_t>(it.a));
                w.u8(static_cast<std::uint8_t>(it.b));
                w.u8(static_cast<std::uint8_t>(it.c));
                w.u8(static_cast<std::uint8_t>(std::lround(std::clamp(it.wait, 0.0, 2.5) * 100.0)));
                break;
            case ArcadeEvent::Appear:
                w.u16(static_cast<std::uint16_t>(it.a));
                w.u8(static_cast<std::uint8_t>(it.b));
                w.u8(static_cast<std::uint8_t>(it.c));
                w.u8(static_cast<std::uint8_t>(it.d + 1));
                vector(it.at);
                vector(it.velocity);
                break;
            case ArcadeEvent::End:
                w.u16(static_cast<std::uint16_t>(it.a));
                w.u8(static_cast<std::uint8_t>(it.b));
                vector(it.at);
                break;
            case ArcadeEvent::Start:
                w.u8(static_cast<std::uint8_t>(it.a));
                w.u8(static_cast<std::uint8_t>(it.b));
                w.u8(static_cast<std::uint8_t>(it.c));
                break;
            case ArcadeEvent::Fresh: break;
            default:
                w.u8(static_cast<std::uint8_t>(it.a));
                w.u8(static_cast<std::uint8_t>(it.b));
                w.u8(static_cast<std::uint8_t>(it.c));
                w.u8(static_cast<std::uint8_t>(it.d));
                break;
        }
    }
    if (w.bytes().size() > 2) {
        all.push_back(w.bytes());
    }
    return all;
}

bool is_arcade(const Bytes& news) { return news.size() > 1 && news[1] == kArcadeNews; }

bool decode_arcade(const Bytes& data, std::uint8_t round, int cars, std::vector<ArcadeEvent>& events) {
    Reader in(data);
    std::uint8_t of = 0, what = 0;
    if (!in.u8(of) || of != round || !in.u8(what) || what != kArcadeNews) {
        return false;
    }
    const auto byte = [&](int& v) {
        std::uint8_t raw = 0;
        const bool ok = in.u8(raw);
        v = raw;
        return ok;
    };
    const auto number = [&](int& v) {
        std::uint16_t raw = 0;
        const bool ok = in.u16(raw);
        v = raw;
        return ok;
    };
    const auto vector = [&](Vec3& v) {
        std::array<float, 3> raw{};
        if (!in.f32(raw[0]) || !in.f32(raw[1]) || !in.f32(raw[2])) {
            return false;
        }
        v = {raw[0], raw[1], raw[2]};
        return true;
    };
    while (in.remaining() > 0) {
        ArcadeEvent it;
        int kind = 0, wait = 0;
        if (!byte(kind) || kind < 1 || kind >= ArcadeEvent::Count) {
            return false;
        }
        it.kind = static_cast<ArcadeEvent::Kind>(kind);
        bool ok = false;
        switch (it.kind) {
            case ArcadeEvent::Crate: ok = byte(it.a); break;
            case ArcadeEvent::Carry:
                ok = byte(it.a) && byte(it.b) && byte(it.c) && byte(wait) && it.a < cars && valid<Loot>(it.b) && it.c <= 3;
                it.wait = wait / 100.0;
                break;
            case ArcadeEvent::Appear:
                ok = number(it.a) && byte(it.b) && byte(it.c) && byte(it.d) && vector(it.at) && vector(it.velocity) && valid<Flung>(it.b) && it.c < cars && it.d <= cars &&
                     sane(it.at, 1000.0) && sane(it.velocity, 200.0);
                --it.d;
                break;
            case ArcadeEvent::End: ok = number(it.a) && byte(it.b) && vector(it.at) && valid<Ending>(it.b) && sane(it.at, 1000.0); break;
            case ArcadeEvent::Start: ok = byte(it.a) && byte(it.b) && byte(it.c) && it.a < cars && valid<Effect>(it.b) && it.c < std::max(cars, 2); break;
            case ArcadeEvent::Fresh: ok = true; break;
            default: ok = byte(it.a) && byte(it.b) && byte(it.c) && byte(it.d) && valid<Note>(it.a) && it.b < cars && it.c < cars && valid<Loot>(it.d); break;
        }
        if (!ok) {
            return false;
        }
        events.push_back(it);
    }
    return true;
}

// --- Crates -------------------------------------------------------------------------

int Arcade::laps_for(double lap_length) { return std::clamp(static_cast<int>(std::lround(kDistance / lap_length)), 2, 20); }

Arcade::Arcade(const OvalTrack& track, int cars, std::uint32_t seed)
    : track_(track), lap_(track.lap_length()), cars_(at(cars)), done_(at(cars), false), influences_(at(cars)), kicks_(at(cars)) {
    dice_.state = seed * 2654435761u | 1u;
    place_crates();
}

void Arcade::place_crates() {
    const double half = track_.track_width * 0.5;
    const auto tilt = [&](double along) { return std::abs(track_.height_at(along, half)) + std::abs(track_.height_at(along, -half)); };
    const int rows = std::max(static_cast<int>((lap_ - kFirstRow) / kRowSpacing), 1);
    for (int row = 0; row < rows; ++row) {
        // The most level place about there, clear of the start and of where the eight crosses itself.
        const double wanted = kFirstRow + row * (lap_ - kFirstRow) / rows;
        double along = -1.0, least = track_.made ? 1e9 : 1.0;  // one that's drawn may lean all the way round
        for (double off = -75.0; off <= 75.0; off += 5.0) {
            const double there = wanted + off;
            const double cost = tilt(there) + std::abs(off) * 0.001;
            if (cost < least && there > kFirstRow * 0.5 && there < lap_ - 20.0 && std::abs(track_.past_crossing(there)) > half + 6.0) {
                least = cost;
                along = there;
            }
        }
        const bool near = std::any_of(crates_.begin(), crates_.end(), [&](const CrateSpot& it) { return std::abs(std::remainder(it.on.along - along, lap_)) < 40.0; });
        if (along < 0.0 || near) {
            continue;
        }
        for (int i = 0; i < kAcross; ++i) {
            const double lateral = (i / (kAcross - 1.0) - 0.5) * (track_.track_width - 5.0);
            crates_.push_back({{along, lateral}, track_.point_at(along, lateral), 0.0});
        }
    }
}

void Arcade::open_crates(const RaceRound& race) {
    for (int id = 0; id < count(); ++id) {
        const Car& me = car(id);
        if (!me.alive) {
            continue;
        }
        for (std::size_t i = 0; i < crates_.size(); ++i) {
            const CrateSpot& it = crates_[i];
            if (it.back_in > 0.0 || std::abs(std::remainder(me.on.along - it.on.along, lap_)) > kReachAlong || std::abs(me.on.lateral - it.on.lateral) > kReachAcross) {
                continue;
            }
            ArcadeEvent taken;
            taken.kind = ArcadeEvent::Crate;
            taken.a = static_cast<int>(i);
            hear(taken);
            // With their hands full it's only smashed.
            if (me.has == Loot::None && !done_[at(id)]) {
                const double rank = count() > 1 ? (race.place(id) - 1) / (count() - 1.0) : 0.5;
                give(id, open_crate(rank, 1.0 - me.condition, dice_.roll()));
            }
            break;
        }
    }
}

// --- What happens -------------------------------------------------------------------

void Arcade::hear(const ArcadeEvent& event) {
    ArcadeEvent it = event;
    switch (it.kind) {
        case ArcadeEvent::Crate:
            if (at(it.a) >= crates_.size()) {
                return;
            }
            crates_[at(it.a)].back_in = kCrateBack;
            break;
        case ArcadeEvent::Carry: {
            if (at(it.a) >= cars_.size()) {
                return;
            }
            Car& who = car(it.a);
            who.has = static_cast<Loot>(it.b);
            who.uses = it.c;
            who.opening = it.wait;
            who.holding = 0.0;
            break;
        }
        case ArcadeEvent::Appear: {
            if (at(it.c) >= cars_.size() || it.d >= count() || things_.size() > kMostThings) {
                return;
            }
            Thing made;
            made.number = it.a;
            made.what = static_cast<Flung>(it.b);
            made.owner = it.c;
            made.target = it.d;
            made.at = it.at;
            made.velocity = it.velocity;
            made.along = car(it.c).on.along;
            keep_on_track(made);
            made.was = made.at;
            things_.push_back(made);
            break;
        }
        case ArcadeEvent::End: {
            const auto gone = std::find_if(things_.begin(), things_.end(), [&](const Thing& each) { return each.number == it.a; });
            // What it was, for whoever shows it.
            it.c = static_cast<int>(gone != things_.end() ? gone->what : Flung::Bomb);
            if (gone != things_.end()) {
                things_.erase(gone);
            }
            if (static_cast<Ending>(it.b) == Ending::Bang) {
                for (int id = 0; id < count(); ++id) {
                    const Vec3 out = car(id).pose.origin - it.at;
                    if (out.length() < kBangReach && !car(id).is(Effect::Safe) && !car(id).is(Effect::Armor)) {
                        const double kick = kBangKick * (1.0 - out.length() / kBangReach);
                        kicks_[at(id)] += flat(out).normalized() * kick + Vec3{0.0, kick * 0.45, 0.0};
                    }
                }
            }
            break;
        }
        case ArcadeEvent::Start: {
            const auto effect = static_cast<Effect>(it.b);
            if (at(it.a) >= cars_.size() || (effect == Effect::Hooked && at(it.c) >= cars_.size())) {
                return;
            }
            Car& who = car(it.a);
            who.left[at(it.b)] = lasts(effect);
            if (effect == Effect::Spin) {
                stop(who, Effect::Nitro);
                stop(who, Effect::Hooked);
                who.spins = it.c == 0 ? 1.0 : -1.0;
            } else if (effect == Effect::Hooked) {
                who.hooked = it.c;
            } else if (effect == Effect::Safe) {
                stop(who, Effect::Armor);  // it did its job
            }
            break;
        }
        case ArcadeEvent::Fresh:
            for (Car& who : cars_) {
                const Car was = who;
                who = Car();
                who.pose = was.pose;
                who.bot = was.bot;
                who.half_width = was.half_width;
                who.half_length = was.half_length;
                who.on = was.on;
            }
            for (CrateSpot& each : crates_) {
                each.back_in = 0.0;
            }
            things_.clear();
            orders_.clear();
            influences_.assign(cars_.size(), {});
            kicks_.assign(cars_.size(), {});
            done_.assign(cars_.size(), false);
            break;
        default: break;
    }
    events_.push_back(it);
}

std::vector<ArcadeEvent> Arcade::take_events() {
    std::vector<ArcadeEvent> all;
    all.swap(events_);
    return all;
}

std::vector<Arcade::Order> Arcade::take_orders() {
    std::vector<Order> all;
    all.swap(orders_);
    return all;
}

void Arcade::carry(int id, Loot what, int uses, double wait) {
    ArcadeEvent it;
    it.kind = ArcadeEvent::Carry;
    it.a = id;
    it.b = static_cast<int>(what);
    it.c = uses;
    it.wait = wait;
    hear(it);
}

void Arcade::restart() {
    ArcadeEvent it;
    it.kind = ArcadeEvent::Fresh;
    hear(it);
}

void Arcade::give(int id, Loot what) { carry(id, what, loot(what).uses, kOpening); }

void Arcade::start(int id, Effect effect, int other) {
    ArcadeEvent it;
    it.kind = ArcadeEvent::Start;
    it.a = id;
    it.b = static_cast<int>(effect);
    it.c = other;
    hear(it);
}

void Arcade::note(Note what, int id, int by, Loot with) {
    ArcadeEvent it;
    it.kind = ArcadeEvent::Told;
    it.a = static_cast<int>(what);
    it.b = id;
    it.c = by;
    it.d = static_cast<int>(with);
    hear(it);
}

void Arcade::stop(Car& who, Effect effect) {
    who.left[static_cast<std::size_t>(effect)] = 0.0;
    if (effect == Effect::Hooked) {
        who.hooked = -1;
    }
}

// --- Using them ------------------------------------------------------------------------

std::string arcade_news(const ArcadeEvent& told, int me, const std::vector<std::string>& names) {
    const auto name = [&](int id) { return at(id) < names.size() ? names[at(id)] : std::string("Somebody"); };
    const int id = told.b, by = told.c;
    const auto with = static_cast<Loot>(told.d);
    if (told.kind != ArcadeEvent::Told || (id != me && by != me)) {
        return {};
    }
    switch (static_cast<Note>(told.a)) {
        case Note::Towed: return "Wrecked! The tow truck set you back on the track";
        case Note::Blocked: return id == me ? "Your armor stopped it!" : name(id) + " was armored";
        default: break;
    }
    std::string what = loot(with).name;
    std::transform(what.begin(), what.end(), what.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    if (with == Loot::Toolbox) {
        what = "wrench";  // that's what comes flying
    }
    if (id == me && by == me) {
        return "Your own " + what + "!";
    }
    if (with == Loot::Hook) {
        return id == me ? name(by) + " hooked you!" : "You hooked " + name(id) + "!";
    }
    if (with == Loot::Mud) {
        return id == me ? name(by) + " threw mud at you!" : "Mud in their eyes!";
    }
    const bool vowel = std::string("aeiou").find(what.empty() ? 'x' : what[0]) != std::string::npos;
    return id == me ? name(by) + " got you with " + (vowel ? "an " : "a ") + what + "!" : "You got " + name(id) + "!";
}

bool Arcade::use(int id, const RaceRound& race, bool back) {
    if (id < 0 || id >= count()) {
        return false;
    }
    const Car& me = car(id);
    if (me.has == Loot::None || me.opening > 0.0 || !me.alive || race.home(id) || me.is(Effect::Spin)) {
        return false;
    }
    switch (me.has) {
        case Loot::Nitro: start(id, Effect::Nitro); break;
        case Loot::Oil: throw_it(id, Flung::Oil, true); break;
        case Loot::Wrench:
        case Loot::Toolbox: throw_it(id, Flung::Wrench, back); break;
        case Loot::Bomb: throw_it(id, Flung::Bomb, back); break;
        case Loot::Tire: throw_it(id, Flung::Tire, back); break;
        case Loot::Hook: {
            const int ahead = next_ahead(id, kHookReach);
            if (ahead < 0) {
                return false;  // nobody to hook: keep it
            }
            start(id, Effect::Hooked, ahead);
            note(Note::GotHit, ahead, id, Loot::Hook);
            break;
        }
        case Loot::Mud: throw_mud(id, race); break;
        case Loot::Armor: start(id, Effect::Armor); break;
        case Loot::Repair: orders_.push_back({Order::Mend, id, {}, 0.0}); break;
        default: break;
    }
    const int left = me.uses - 1;
    carry(id, left > 0 ? me.has : Loot::None, std::max(left, 0), 0.0);
    return true;
}

int Arcade::nearest(int id, double reach, double way) const {
    double best = reach;
    int found = -1;
    for (int other = 0; other < count(); ++other) {
        if (other == id || !car(other).alive || done_[at(other)]) {
            continue;
        }
        const double gap = std::remainder(car(other).on.along - car(id).on.along, lap_) * way;
        if (gap > 1.5 && gap < best) {
            best = gap;
            found = other;
        }
    }
    return found;
}

void Arcade::throw_it(int id, Flung what, bool back) {
    const Car& me = car(id);
    const Vec3 way = flat(back ? me.pose.back : -me.pose.back).normalized();
    const Vec3 going = flat(me.velocity);
    ArcadeEvent it;
    it.kind = ArcadeEvent::Appear;
    it.a = next_;
    it.b = static_cast<int>(what);
    it.c = id;
    it.d = -1;
    it.at = me.pose.origin + way * (me.half_length + 0.8);
    switch (what) {
        case Flung::Wrench:
            it.velocity = way * (std::max(going.dot(way), 0.0) + 24.0);
            it.d = back ? next_behind(id, kWrenchSees) : next_ahead(id, kWrenchSees);
            break;
        case Flung::Tire: it.velocity = way * (std::max(going.dot(way), 0.0) + 14.0); break;
        case Flung::Bomb: it.velocity = going + way * (back ? 9.0 : 15.0) + Vec3{0.0, 5.5, 0.0}; break;
        default: it.at += way * 1.6; break;
    }
    next_ = next_ % 65535 + 1;
    if (things_.size() >= kMostThings) {
        end(things_.front().number, Ending::Gone, things_.front().at);
    }
    hear(it);
}

// Everybody ahead gets an eyeful; from the front, whoever's behind.
void Arcade::throw_mud(int id, const RaceRound& race) {
    const int place = race.place(id);
    std::vector<int> victims;
    for (int other = 0; other < count(); ++other) {
        if (race.place(other) < place && !done_[at(other)]) {
            victims.push_back(other);
        }
    }
    for (int other = 0; victims.empty() && other < count(); ++other) {
        if (race.place(other) == place + 1) {
            victims.push_back(other);
        }
    }
    for (const int other : victims) {
        if (car(other).alive && !blocked(other, id, Loot::Mud)) {
            start(other, Effect::Muddy);
            note(Note::GotHit, other, id, Loot::Mud);
        }
    }
}

// --- What it does to the cars -------------------------------------------------------------

bool Arcade::blocked(int id, int by, Loot with) {
    if (car(id).is(Effect::Safe)) {
        return true;
    }
    if (!car(id).is(Effect::Armor)) {
        return false;
    }
    start(id, Effect::Safe);
    note(Note::Blocked, id, by, with);
    return true;
}

bool Arcade::spin_out(int id, int by, Loot with) {
    if (car(id).is(Effect::Safe) || car(id).is(Effect::Spin) || !car(id).alive || blocked(id, by, with)) {
        return false;
    }
    start(id, Effect::Spin, dice_.roll() < 0.5 ? 0 : 1);
    note(Note::GotHit, id, by, with);
    return true;
}

void Arcade::Influence::on(BodyState& body, bool grounded, double dt) const {
    if (spinning) {
        body.angular_velocity += body.pose.up * (spin_rate - body.angular_velocity.dot(body.pose.up));
        const double kept = std::exp(-kSpinSlows * dt);
        body.linear_velocity = {body.linear_velocity.x * kept, body.linear_velocity.y, body.linear_velocity.z * kept};
    }
    body.linear_velocity += kick;
    if (grounded) {
        body.linear_velocity += pull * dt;
    }
}

void Arcade::go_through_effects(double dt) {
    for (int id = 0; id < count(); ++id) {
        Car& me = car(id);
        Influence& mine = influences_[at(id)];
        for (int i = 0; i < static_cast<int>(Effect::Count); ++i) {
            const auto effect = static_cast<Effect>(i);
            if (!me.is(effect)) {
                continue;
            }
            me.left[at(i)] -= dt;
            if (effect == Effect::Spin) {
                // Once round, and out of it facing the way it was going.
                const double part = std::clamp(1.0 - me.left[at(i)] / lasts(effect), 0.0, 1.0);
                mine.spinning = true;
                mine.spin_rate = 2.0 * kPi / lasts(effect) * (1.0 - std::cos(2.0 * kPi * part)) * me.spins;
            } else if (effect == Effect::Nitro && -me.velocity.dot(me.pose.back) < kNitroTop) {
                mine.pull += -me.pose.back * kNitroPush;
            } else if (effect == Effect::Hooked) {
                reel_in(id, dt);
            }
            if (me.left[at(i)] <= 0.0) {
                stop(me, effect);
                if (effect == Effect::Spin) {
                    me.left[static_cast<std::size_t>(Effect::Safe)] = lasts(Effect::Safe);
                }
            }
        }
        mine.grip = (me.is(Effect::Spin) ? kSpinGrip : me.is(Effect::Nitro) ? kNitroGrip : 1.0) / kNitroGrip;
    }
}

void Arcade::reel_in(int id, double) {
    Car& me = car(id);
    if (me.hooked < 0 || !car(me.hooked).alive) {
        stop(me, Effect::Hooked);
        return;
    }
    const Car& other = car(me.hooked);
    const Vec3 line = flat(other.pose.origin - me.pose.origin);
    if (line.length() < me.half_length + other.half_length + 1.0 || line.length() > kHookReach * 1.3) {
        stop(me, Effect::Hooked);
        return;
    }
    const Vec3 way = line.normalized();
    if (me.velocity.dot(way) < other.velocity.dot(way) + kHookFaster) {
        influences_[at(id)].pull += way * kHookPush;
    }
    if (other.velocity.dot(way) > 4.0) {
        influences_[at(me.hooked)].pull += way * -kHookDrag;
    }
}

// --- What's on the track ---------------------------------------------------------------------

void Arcade::step(double dt, const RaceRound& race, bool decides) {
    for (int id = 0; id < count(); ++id) {
        Car& me = car(id);
        me.on = track_.coords(me.pose.origin, me.on.along);
        me.opening = std::max(me.opening - dt, 0.0);
        done_[at(id)] = race.home(id);
        // Wrecked cars are out of any other race; here the tow truck brings them back.
        me.dead_for = me.alive ? 0.0 : me.dead_for + dt;
        if (decides && me.dead_for > kTowAfter && !done_[at(id)]) {
            me.dead_for = -2.0;  // until it's there
            orders_.push_back({Order::Tow, id, {}, 0.0});
            start(id, Effect::Safe);
            note(Note::Towed, id, id, Loot::None);
        }
        influences_[at(id)] = {};
        influences_[at(id)].kick = kicks_[at(id)];
        kicks_[at(id)] = {};
    }
    for (CrateSpot& it : crates_) {
        it.back_in = std::max(it.back_in - dt, 0.0);
    }
    if (decides) {
        open_crates(race);
    }
    go_through_effects(dt);
    move_things(dt, decides);
    if (!decides) {
        return;
    }
    for (int id = 0; id < count(); ++id) {
        Car& me = car(id);
        if (!me.bot || me.has == Loot::None || me.opening > 0.0) {
            continue;
        }
        me.holding += dt;
        if (me.holding < 0.6 + std::fmod(id * 0.37, 1.0) * 1.6) {
            continue;
        }
        const int way = bot_uses(id);
        if (way != 0) {
            use(id, race, way < 0);
        }
    }
}

void Arcade::move_things(double dt, bool decides) {
    std::vector<int> numbers;
    for (Thing& it : things_) {
        it.age += dt;
        it.was = it.at;
        if (it.what != Flung::Oil) {
            fly(it, dt);
        }
        numbers.push_back(it.number);
    }
    for (const int number : numbers) {
        const auto found = std::find_if(things_.begin(), things_.end(), [&](const Thing& each) { return each.number == number; });
        if (found == things_.end()) {
            continue;
        }
        const Thing it = *found;
        const double life = kLife[static_cast<int>(it.what)];
        if (!decides) {
            // The host says when it's over; it only waits for that.
            if (it.age > life + 1.0) {
                things_.erase(found);
            }
            continue;
        }
        if (it.age >= life || it.bounces < 0) {
            end(number, it.what == Flung::Bomb ? Ending::Bang : Ending::Gone, it.at);
            continue;
        }
        const int hit = car_at(it);
        if (hit < 0) {
            continue;
        }
        if (it.what == Flung::Bomb) {
            end(number, Ending::Bang, it.at);
        } else if (it.what == Flung::Oil) {
            if (spin_out(hit, it.owner, Loot::Oil)) {
                found->age += life * 0.34;  // three cars take most of it away
            }
        } else {
            if (spin_out(hit, it.owner, it.what == Flung::Tire ? Loot::Tire : Loot::Wrench)) {
                orders_.push_back({Order::Hit, hit, it.at, kHitDamage});
            }
            end(number, Ending::Hit, it.at);
        }
    }
}

void Arcade::fly(Thing& it, double dt) const {
    if (it.what == Flung::Wrench && it.target >= 0) {
        const Vec3 to = car(it.target).pose.origin - it.at;
        const double off = std::remainder(std::atan2(to.x, to.z) - std::atan2(it.velocity.x, it.velocity.z), 2.0 * kPi);
        if (std::abs(off) < 1.2) {  // past it otherwise
            it.velocity = it.velocity.rotated({0.0, 1.0, 0.0}, std::clamp(off, -kWrenchTurn * dt, kWrenchTurn * dt));
        }
    }
    if (it.what == Flung::Bomb) {
        it.velocity.y -= kBombFalls * dt;
    }
    it.at += it.velocity * dt;
    keep_on_track(it);
}

// Follows the ground and minds the walls.
void Arcade::keep_on_track(Thing& it) const {
    const int what = static_cast<int>(it.what);
    TrackCoords on = track_.coords(it.at, it.along);
    it.along = on.along;
    const double edge = track_.track_width * 0.5 - kRadius[what] * (it.what == Flung::Oil ? 0.3 : 1.0);
    if (std::abs(on.lateral) > edge && track_.walled(on.along)) {
        const double side = on.lateral > 0.0 ? 1.0 : -1.0;
        const Vec3 back = track_.point_at(on.along, side * edge);
        it.at = {back.x, it.at.y, back.z};
        const Vec3 out = flat(track_.pose_at(on.along).right).normalized() * side;
        const double into = it.velocity.dot(out);
        if (into > 0.0) {
            if (it.what == Flung::Wrench) {
                it.bounces = -1;  // that's the end of it
            } else {
                it.velocity += out * (-into * (it.what == Flung::Tire ? 1.9 : 1.5));
                ++it.bounces;
            }
        }
        on.lateral = side * edge;
    }
    const double ground = track_.point_at(on.along, on.lateral).y + kHeight[what];
    if (it.what != Flung::Bomb) {
        it.at.y = ground;
    } else if (it.at.y < ground) {
        it.at.y = ground;
        // It hops on and then rolls, hardly slower: whoever threw it is right
        // behind at full speed.
        const double hop = std::abs(it.velocity.y) * 0.35;
        const double kept = hop > 0.5 ? 0.93 : 0.998;
        it.velocity = {it.velocity.x * kept, hop > 0.5 ? hop : 0.0, it.velocity.z * kept};
    }
}

int Arcade::car_at(const Thing& it) const {
    const double radius = kRadius[static_cast<int>(it.what)];
    for (int id = 0; id < count(); ++id) {
        const Car& each = car(id);
        if ((each.pose.origin - it.at).length() > 6.0 || (id == it.owner && it.age < kOwnerSafe)) {
            continue;
        }
        const Vec3 in = each.pose.to_local(it.at);
        // Of a slick it takes a wheel in it, and a car on the ground.
        const double wide = each.half_width + radius * (it.what == Flung::Oil ? 0.6 : 1.0);
        const double deep = it.what == Flung::Oil ? (each.half_length + radius) * 0.6 : each.half_length + radius;
        if (std::abs(in.x) < wide && std::abs(in.z) < deep && std::abs(in.y) < 1.5) {
            return id;
        }
    }
    return -1;
}

void Arcade::end(int number, Ending how, const Vec3& where) {
    const auto found = std::find_if(things_.begin(), things_.end(), [&](const Thing& each) { return each.number == number; });
    const int owner = found != things_.end() ? found->owner : 0;
    ArcadeEvent it;
    it.kind = ArcadeEvent::End;
    it.a = number;
    it.b = static_cast<int>(how);
    it.at = where;
    hear(it);
    if (how != Ending::Bang) {
        return;
    }
    for (int id = 0; id < count(); ++id) {
        const double away = (car(id).pose.origin - where).length();
        if (away >= kBangReach || car(id).is(Effect::Safe)) {
            continue;
        }
        if (away < kBangSpin && !spin_out(id, owner, Loot::Bomb)) {
            continue;  // armored
        }
        orders_.push_back({Order::Hit, id, where, kBangDamage * (1.0 - away / kBangReach)});
    }
}

// --- Bots ----------------------------------------------------------------------------------------

double Arcade::bot_lane(int id) const {
    const Car& me = car(id);
    const double edge = track_.track_width * 0.5 - 2.5;
    for (const Thing& it : things_) {
        const double gap = std::remainder(it.along - me.on.along, lap_);
        if (it.what != Flung::Oil || gap < 1.0 || gap > 45.0 || id % 4 == 0) {
            continue;  // one in four never looks
        }
        const double lateral = track_.coords(it.at, it.along).lateral;
        if (std::abs(lateral - me.on.lateral) < 3.2) {
            const double side = me.on.lateral >= lateral ? 1.0 : -1.0;
            return lateral + 3.6 * (std::abs(lateral + side * 3.6) > edge ? -side : side);
        }
    }
    if (me.has != Loot::None || done_[at(id)]) {
        return std::nan("");
    }
    double best = 12.0, found = std::nan("");
    for (std::size_t i = 0; i < crates_.size(); ++i) {
        const CrateSpot& it = crates_[i];
        const double gap = std::remainder(it.on.along - me.on.along, lap_);
        if (gap < 2.0 || gap > 70.0) {
            continue;
        }
        // Its own favourite among them, or they'd all go for the same one.
        double cost = std::abs(it.on.lateral - me.on.lateral) * 1.4 + static_cast<double>((at(id) * 7 + i * 3) % 5) * 0.9;
        cost += it.back_in > gap / std::max(me.velocity.length(), 5.0) ? 20.0 : 0.0;
        if (cost < best) {
            best = cost;
            found = it.on.lateral;
        }
    }
    return found;
}

int Arcade::bot_uses(int id) const {
    const Car& me = car(id);
    const bool tired = me.holding > 14.0;
    switch (me.has) {
        case Loot::Nitro: return track_.distance_to_turn(me.on.along) > 60.0 || tired ? 1 : 0;
        case Loot::Oil: return next_behind(id, 28.0) >= 0 || tired ? 1 : 0;
        case Loot::Wrench:
        case Loot::Toolbox:
        case Loot::Tire:
        case Loot::Bomb: {
            const double reach = me.has == Loot::Bomb ? 24.0 : 38.0;
            const int ahead = next_ahead(id, reach);
            if (ahead >= 0 && in_line(id, ahead, 1.0)) {
                return 1;
            }
            const int behind = next_behind(id, reach * 0.7);
            if (behind >= 0 && me.holding > 4.0 && in_line(id, behind, -1.0)) {
                return -1;
            }
            return tired ? 1 : 0;
        }
        case Loot::Hook: return next_ahead(id, kHookReach * 0.8) >= 0 ? 1 : 0;
        case Loot::Repair: return me.condition < 0.8 || tired ? 1 : 0;
        default: return 1;
    }
}

// Whether `other` is about where a throw would go.
bool Arcade::in_line(int id, int other, double way) const {
    const Vec3 to = car(id).pose.to_local(car(other).pose.origin);
    return -to.z * way > 3.0 && std::abs(to.x) < 1.5 + std::abs(to.z) * 0.14;
}

}  // namespace dh::port
