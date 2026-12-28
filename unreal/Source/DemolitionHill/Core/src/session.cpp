// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/session.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <random>

#include "dh/port/car_specs.hpp"
#include "dh/port/tyres.hpp"

namespace dh::port {
namespace {

constexpr double kAskAgain = 0.4;       // s
constexpr double kJoinWithin = 12.0;    // s
constexpr double kSilence = 25.0;       // s; a slow PC says nothing while it loads
constexpr double kAnswerWithin = 6.0;   // s for the newly welcome to say something
constexpr std::size_t kMostStrangers = 32;
constexpr std::size_t kMostNameBytes = 40;
constexpr std::size_t kCodeLetters = 10;
constexpr std::size_t kMostHeldInputs = 256;
constexpr std::size_t kPropsAtOnce = 250;

enum Kind : std::uint8_t { kWho = 1, kHere, kHello, kWelcome, kRefused, kTalk, kBye };
enum Message : std::uint8_t { kRoster = 1, kStart, kLobby, kNews, kLook, kReady, kProps };

std::uint64_t any_number() {
    static std::random_device source;
    std::uint64_t value = 0;
    while (value == 0) {
        value = static_cast<std::uint64_t>(source()) << 32 | source();
    }
    return value;
}

Writer packet(Kind kind) {
    Writer w;
    w.u8('D');
    w.u8('H');
    w.u8(kind);
    return w;
}
bool open(Reader& in, std::uint8_t& kind) {
    std::uint8_t d = 0, h = 0;
    return in.u8(d) && in.u8(h) && d == 'D' && h == 'H' && in.u8(kind);
}
Bytes wrap(const Bytes& talk) {
    Writer w = packet(kTalk);
    w.raw(talk);
    return w.bytes();
}

void write(Writer& w, const Look& look) {
    w.u8(static_cast<std::uint8_t>(look.style));
    w.u8(static_cast<std::uint8_t>(look.paint));
    w.u8(static_cast<std::uint8_t>(look.person));
    w.u8(static_cast<std::uint8_t>(look.tyres));
    write(w, look.outfit);
}
bool read(Reader& in, Look& look) {
    std::uint8_t style = 0, paint = 0, person = 0, tyres = 0;
    if (!in.u8(style) || !in.u8(paint) || !in.u8(person) || !in.u8(tyres) || style >= static_cast<int>(BodyStyle::Count) || person >= kPeople || tyres >= kTyreSets) {
        return false;
    }
    look = {style, paint, person, tyres, {}};
    return read(in, look.outfit);
}

// Four bytes each: anything that's within its limits, and nothing else.
constexpr std::uint32_t kAcross = 2 * OwnTrack::kPropReach + 1;
std::uint32_t packed(const OwnTrack::Prop& it) {
    const auto x = static_cast<std::uint32_t>(it.x + OwnTrack::kPropReach), z = static_cast<std::uint32_t>(it.z + OwnTrack::kPropReach);
    return ((static_cast<std::uint32_t>(it.what) * 360U + static_cast<std::uint32_t>(it.turn)) * kAcross + x) * kAcross + z;
}
static_assert(static_cast<std::uint64_t>(PropIs::Count) * 360U * kAcross * kAcross < 0xffffffffULL);
bool unpacked(std::uint32_t from, OwnTrack::Prop& it) {
    const std::uint32_t z = from % kAcross, x = from / kAcross % kAcross, rest = from / kAcross / kAcross;
    it = {static_cast<int>(rest / 360U), static_cast<int>(x) - OwnTrack::kPropReach, static_cast<int>(z) - OwnTrack::kPropReach, static_cast<int>(rest % 360U)};
    return it.what < static_cast<int>(PropIs::Count);
}
std::uint32_t sum_of(const std::vector<OwnTrack::Prop>& props) {
    std::uint32_t sum = 2166136261U;
    for (const OwnTrack::Prop& each : props) {
        sum = (sum ^ packed(each)) * 16777619U;
    }
    return sum;
}

void write(Writer& w, const OwnTrack& track) {
    w.text(track.name, kMostNameBytes);
    for (const int each : {track.width, track.banking, track.scenery, track.start, static_cast<int>(track.corners.size())}) {
        w.u8(static_cast<std::uint8_t>(each));
    }
    for (const OwnTrack::Corner& each : track.corners) {
        w.u16(static_cast<std::uint16_t>(each.x + OwnTrack::kReach));
        w.u16(static_cast<std::uint16_t>(each.z + OwnTrack::kReach));
        w.u8(static_cast<std::uint8_t>(each.radius));
    }
    w.u16(static_cast<std::uint16_t>(track.props.size()));
    if (!track.props.empty()) {
        w.u32(sum_of(track.props));
    }
}
bool read(Reader& in, OwnTrack& track, const std::vector<OwnTrack::Prop>& props) {
    std::uint8_t width = 0, banking = 0, scenery = 0, start = 0, count = 0;
    if (!in.text(track.name, kMostNameBytes) || !in.u8(width) || !in.u8(banking) || !in.u8(scenery) || !in.u8(start) || !in.u8(count) || count > OwnTrack::kMostCorners) {
        return false;
    }
    track.width = width;
    track.banking = banking;
    track.scenery = scenery;
    track.start = start;
    track.corners.assign(count, {});
    for (OwnTrack::Corner& each : track.corners) {
        std::uint16_t x = 0, z = 0;
        std::uint8_t radius = 0;
        if (!in.u16(x) || !in.u16(z) || !in.u8(radius)) {
            return false;
        }
        each = {x - OwnTrack::kReach, z - OwnTrack::kReach, radius};
    }
    std::uint16_t beside = 0;
    std::uint32_t sum = 0;
    if (!in.u16(beside) || (beside > 0 && (!in.u32(sum) || beside != props.size() || sum != sum_of(props)))) {
        return false;
    }
    track.props = beside > 0 ? props : std::vector<OwnTrack::Prop>{};
    track.name = clean_name(track.name);
    OwnTrack tidy = track;
    tidy.tidy();
    // Only what can be raced: what's wrong with it is for whoever drew it.
    return tidy == track && look_over(track).good();
}

void write(Writer& w, const Plan& plan) {
    w.u8(static_cast<std::uint8_t>((plan.hill ? 1 : 0) | (plan.eight ? 2 : 0) | (plan.derby ? 4 : 0) | (plan.road ? 8 : 0) | (plan.county ? 16 : 0) | (plan.arcade ? 32 : 0) | (plan.own.any() ? 64 : 0)));
    w.u8(static_cast<std::uint8_t>(plan.time));
    w.u8(static_cast<std::uint8_t>(plan.weather));
    w.u8(static_cast<std::uint8_t>(plan.paving));
    w.u8(static_cast<std::uint8_t>(plan.laps));
    w.u8(static_cast<std::uint8_t>(plan.bots));
    if (plan.own.any()) {
        write(w, plan.own);
    }
}
bool read(Reader& in, Plan& plan, const std::vector<OwnTrack::Prop>& props) {
    std::uint8_t bits = 0, time = 0, weather = 0, paving = 0, laps = 0, bots = 0;
    if (!in.u8(bits) || !in.u8(time) || !in.u8(weather) || !in.u8(paving) || !in.u8(laps) || !in.u8(bots) || bits > 127 || std::popcount(bits & 95u) > 1 || ((bits & 32) != 0 && (bits & 5) != 0) ||
        time >= static_cast<int>(Daytime::Count) || weather >= static_cast<int>(Weather::Count) || paving > 2 || laps < 1 || bots >= kMostCars) {
        return false;
    }
    plan = {(bits & 1) != 0, time, paving, laps, bots, (bits & 2) != 0, (bits & 4) != 0, weather, (bits & 8) != 0, (bits & 16) != 0, (bits & 32) != 0, {}};
    return (bits & 64) == 0 || read(in, plan.own, props);
}

}  // namespace

Address read_address(const std::string& text) {
    const std::size_t from = text.find_first_not_of(' ');
    if (from == std::string::npos) {
        return 0;
    }
    const char* at = text.data() + from;
    const char* end = text.data() + text.find_last_not_of(' ') + 1;
    const auto number = [&](std::uint32_t most, std::uint32_t& value) {
        const auto [next, error] = std::from_chars(at, end, value);
        const bool good = error == std::errc() && value <= most;
        at = next;
        return good;
    };
    const auto next_is = [&](char c) { return at < end && *at++ == c; };
    std::uint32_t ip = 0, port = kNetPort;
    for (int i = 0; i < 4; ++i) {
        std::uint32_t part = 0;
        if ((i > 0 && !next_is('.')) || !number(255, part)) {
            return 0;
        }
        ip = ip << 8 | part;
    }
    if (at < end && (!next_is(':') || !number(65535, port))) {
        return 0;
    }
    return at == end && ip != 0 && port != 0 ? address_of(ip, static_cast<std::uint16_t>(port)) : 0;
}

std::string write_address(Address address) {
    const auto ip = static_cast<std::uint32_t>(address >> 16);
    const auto port = static_cast<std::uint16_t>(address);
    std::string text = std::to_string(ip >> 24) + "." + std::to_string(ip >> 16 & 255) + "." + std::to_string(ip >> 8 & 255) + "." + std::to_string(ip & 255);
    return port == kNetPort ? text : text + ":" + std::to_string(port);
}

std::string read_code(const std::string& text) {
    // No vowels, and nothing that's easily misread.
    static const std::string letters = "23456789BCDFGHJKMNPQRSTVWXYZ";
    std::string code;
    for (char each : text) {
        if (each == ' ' || each == '-') {
            continue;
        }
        each = each >= 'a' && each <= 'z' ? static_cast<char>(each - 'a' + 'A') : each;
        if (code.size() == kCodeLetters || letters.find(each) == std::string::npos) {
            return {};
        }
        code += each;
    }
    return code.size() == kCodeLetters ? code : std::string();
}

std::string write_code(const std::string& code) {
    return code.size() == kCodeLetters ? code.substr(0, 5) + "-" + code.substr(5) : code;
}

std::string clean_name(const std::string& raw) {
    std::string clean;
    int letters = 0;
    for (std::size_t i = 0; i < raw.size() && letters < kMostNameLetters;) {
        const auto lead = static_cast<unsigned char>(raw[i]);
        const std::size_t size = lead < 0x80 ? 1 : lead >= 0xc2 && lead < 0xe0 ? 2 : lead >= 0xe0 && lead < 0xf0 ? 3 : lead >= 0xf0 && lead < 0xf5 ? 4 : 0;
        bool whole = size > 0 && i + size <= raw.size();
        for (std::size_t k = 1; whole && k < size; ++k) {
            whole = (static_cast<unsigned char>(raw[i + k]) & 0xc0) == 0x80;
        }
        const bool control = lead < 32 || lead == 127 || (whole && lead == 0xc2 && static_cast<unsigned char>(raw[i + 1]) < 0xa0);
        const std::size_t step = whole ? size : 1;
        if (whole && !control && !(clean.empty() && lead == ' ')) {
            if (clean.size() + size > kMostNameBytes) {
                break;
            }
            clean.append(raw, i, size);
            ++letters;
        }
        i += step;
    }
    while (!clean.empty() && clean.back() == ' ') {
        clean.pop_back();
    }
    return clean.empty() ? "Driver" : clean;
}

int RoundConfig::car_of(int player) const {
    for (std::size_t i = 0; i < cars.size(); ++i) {
        if (cars[i].player == player && player >= 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Bytes encode_round(const RoundConfig& round) {
    Writer w;
    w.u8(round.number);
    write(w, round.plan);
    w.u32(round.seed);
    w.u8(static_cast<std::uint8_t>(round.cars.size()));
    for (const RoundCar& car : round.cars) {
        w.u8(static_cast<std::uint8_t>(car.player < 0 ? 255 : car.player));
        w.text(car.name, kMostNameBytes);
        w.u8(static_cast<std::uint8_t>(car.style));
        w.u8(static_cast<std::uint8_t>(car.person));
        w.u8(static_cast<std::uint8_t>(car.tyres));
        for (const double each : car.color) {
            w.half(each);
        }
        write(w, car.outfit);
    }
    return w.bytes();
}

bool decode_round(Reader& in, RoundConfig& round, const std::vector<OwnTrack::Prop>& props) {
    std::uint8_t count = 0;
    if (!in.u8(round.number) || !read(in, round.plan, props) || !in.u32(round.seed) || !in.u8(count) || count < 1 || count > kMostCars) {
        return false;
    }
    round.cars.assign(count, {});
    for (RoundCar& car : round.cars) {
        std::uint8_t player = 0, style = 0, person = 0, tyres = 0;
        if (!in.u8(player) || !in.text(car.name, kMostNameBytes) || !in.u8(style) || !in.u8(person) || !in.u8(tyres) || style >= static_cast<int>(BodyStyle::Count) || person >= kPeople || tyres >= kTyreSets) {
            return false;
        }
        car.player = player == 255 ? -1 : player;
        car.name = clean_name(car.name);
        car.style = style;
        car.person = person;
        car.tyres = tyres;
        for (double& each : car.color) {
            if (!in.half(each)) {
                return false;
            }
            each = std::clamp(each, 0.0, 1.0);
        }
        if (!read(in, car.outfit)) {
            return false;
        }
    }
    return in.remaining() == 0;
}

Bytes ask_who_hosts() {
    Writer w = packet(kWho);
    for (int i = 0; i < 90; ++i) {
        w.u8(0);  // no answer is longer than the question
    }
    return w.bytes();
}

bool read_found(const Packet& packet, Found& found) {
    Reader in(packet.data);
    std::uint8_t kind = 0, players = 0;
    if (!open(in, kind) || kind != kHere || !in.text(found.version, 20) || !in.text(found.name, kMostNameBytes) || !in.u8(players) || !in.flag(found.playing)) {
        return false;
    }
    found.name = clean_name(found.name);
    found.version = clean_name(found.version);
    found.players = players;
    found.at = packet.peer;
    return true;
}

HostSession::HostSession(const std::string& name, const Look& look, Catalogue& here) : here_(&here) {
    players_.push_back({0, clean_name(name), look, 0});
}

const Player* HostSession::player(int id) const {
    const auto at = std::find_if(players_.begin(), players_.end(), [id](const Player& p) { return p.id == id; });
    return at == players_.end() ? nullptr : &*at;
}

std::string HostSession::unique(const std::string& name, int id) const {
    const std::string clean = clean_name(name);
    std::string candidate = clean;
    const auto taken = [&](const std::string& it) {
        return std::any_of(players_.begin(), players_.end(), [&](const Player& p) { return p.id != id && p.name == it; });
    };
    for (int n = 2; taken(candidate); ++n) {
        std::string stem = clean;
        const std::string tail = " " + std::to_string(n);
        // Drop whole letters until it fits.
        while (clean_name(stem + tail) != stem + tail) {
            do {
                stem.pop_back();
            } while (!stem.empty() && (static_cast<unsigned char>(stem.back()) & 0xc0) == 0x80);
            if (!stem.empty() && static_cast<unsigned char>(stem.back()) >= 0xc0) {
                stem.pop_back();
            }
        }
        candidate = stem + tail;
    }
    return candidate;
}

Bytes HostSession::roster() const {
    Writer w;
    w.u8(kRoster);
    write(w, plan_);
    w.u8(playing_ ? 1 : 0);
    w.u8(static_cast<std::uint8_t>(players_.size()));
    for (const Player& each : players_) {
        w.u8(static_cast<std::uint8_t>(each.id));
        w.text(each.name, kMostNameBytes);
        write(w, each.look);
        w.u8(static_cast<std::uint8_t>(std::min(each.points, 255)));
    }
    return w.bytes();
}

void HostSession::send_plan(Peer& peer, const Bytes& message, const Plan& plan) {
    const std::vector<OwnTrack::Prop>& props = plan.own.props;
    if (!props.empty() && peer.props != props) {
        for (std::size_t from = 0; from < props.size(); from += kPropsAtOnce) {
            const std::size_t count = std::min(props.size() - from, kPropsAtOnce);
            Writer w;
            w.u8(kProps);
            w.u16(static_cast<std::uint16_t>(from));
            w.u8(static_cast<std::uint8_t>(count));
            for (std::size_t i = 0; i < count; ++i) {
                w.u32(packed(props[from + i]));
            }
            peer.link.send(w.bytes());
        }
        peer.props = props;
    }
    Courier::send(peer.link, message);
}

void HostSession::tell_roster() {
    const Bytes all = roster();
    for (Peer& peer : peers_) {
        if (peer.id >= 0) {
            send_plan(peer, all, plan_);
        }
    }
}

void HostSession::set_look(const Look& look) {
    if (!(players_.front().look == look)) {
        players_.front().look = look;
        tell_roster();
    }
}

void HostSession::set_plan(const Plan& plan) {
    if (!(plan_ == plan)) {
        plan_ = plan;
        tell_roster();
    }
}

void HostSession::add_points(int id, int points) {
    for (Player& each : players_) {
        if (each.id == id) {
            each.points += points;
            tell_roster();
        }
    }
}

const RoundConfig& HostSession::start(RoundConfig round) {
    round.number = static_cast<std::uint8_t>(round_.number + 1);
    round_ = std::move(round);
    playing_ = true;
    inputs_.clear();
    const Bytes all = roster();
    Writer w;
    w.u8(kStart);
    w.raw(encode_round(round_));
    for (Peer& peer : peers_) {
        peer.in_round = round_.car_of(peer.id) >= 0;
        peer.ready = false;
        if (peer.id >= 0) {
            send_plan(peer, all, plan_);
            if (peer.in_round) {
                send_plan(peer, w.bytes(), round_.plan);
            }
        }
    }
    return round_;
}

void HostSession::back_to_lobby() {
    playing_ = false;
    Writer w;
    w.u8(kLobby);
    for (Peer& peer : peers_) {
        if (peer.in_round) {
            peer.link.send(w.bytes());
        }
        peer.in_round = peer.ready = false;
    }
    tell_roster();
}

bool HostSession::lineup_changed() const {
    int here = 0;
    for (const Player& each : players_) {
        here += round_.car_of(each.id) >= 0 ? 1 : 0;
    }
    const auto in_it = std::count_if(round_.cars.begin(), round_.cars.end(), [](const RoundCar& c) { return c.player >= 0; });
    return here != static_cast<int>(players_.size()) || here != static_cast<int>(in_it);
}

std::vector<int> HostSession::loading() const {
    std::vector<int> all;
    for (const Peer& peer : peers_) {
        if (peer.in_round && !peer.ready) {
            all.push_back(peer.id);
        }
    }
    return all;
}

std::vector<HostSession::Input> HostSession::take_inputs() {
    std::vector<Input> all;
    all.swap(inputs_);
    return all;
}

bool HostSession::watching(int id) const {
    return std::any_of(peers_.begin(), peers_.end(), [id](const Peer& p) { return p.id == id && p.in_round && p.ready; });
}

void HostSession::show(int id, const Bytes& snapshot, double now) {
    for (Peer& peer : peers_) {
        if (peer.id == id && peer.in_round && peer.ready) {
            for (const Bytes& each : peer.link.pack(now, snapshot)) {
                send(peer.at, wrap(each));
            }
        }
    }
}

void HostSession::tell(const Bytes& news) {
    Writer w;
    w.u8(kNews);
    w.raw(news);
    for (Peer& peer : peers_) {
        if (peer.in_round && peer.ready) {
            peer.link.send(w.bytes());
        }
    }
}

void HostSession::receive(const Packet& packet, double now) {
    Reader in(packet.data);
    std::uint8_t kind = 0;
    if (!open(in, kind)) {
        return;
    }
    if (kind == kWho && packet.data.size() >= 90) {
        Writer w = port::packet(kHere);
        w.text(kNetVersion, 20);
        w.text(players_.front().name, kMostNameBytes);
        w.u8(static_cast<std::uint8_t>(players_.size()));
        w.u8(playing_ ? 1 : 0);
        send(packet.peer, w.bytes());
        return;
    }
    if (kind == kHello) {
        hello(packet, in, now);
        return;
    }
    if (kind != kTalk && kind != kBye) {
        return;
    }
    for (std::size_t i = 0; i < peers_.size(); ++i) {
        Peer& peer = peers_[i];
        if (peer.at != packet.peer) {
            continue;
        }
        if (kind == kBye) {
            std::uint64_t token = 0;
            Reader copy = in;
            if (copy.u64(token) && token == peer.link.token()) {
                drop(i);
                return;
            }
            continue;
        }
        std::vector<Bytes> messages;
        Bytes loose;
        Reader copy = in;
        if (!peer.link.unpack(copy, now, messages, loose)) {
            continue;
        }
        if (peer.id < 0) {
            welcome(packet.peer, peer.link.token());
        }
        // `peers_` may have changed.
        const auto it = std::find_if(peers_.begin(), peers_.end(), [&](const Peer& p) { return p.at == packet.peer && p.id >= 0; });
        if (it == peers_.end()) {
            return;
        }
        for (const Bytes& each : messages) {
            Bytes whole;
            if (it->courier.take(it->link, *here_, each, now, whole)) {
                hear(*it, whole);
            }
        }
        if (!loose.empty() && it->in_round && it->ready && inputs_.size() < kMostHeldInputs) {
            inputs_.push_back({it->id, std::move(loose)});
        }
        return;
    }
}

void HostSession::hello(const Packet& packet, Reader& in, double now) {
    std::string version, name;
    std::uint64_t nonce = 0;
    Look look;
    if (!in.u64(nonce) || !in.text(version, 20)) {
        return;
    }
    const auto refuse = [&](const std::string& why) {
        Writer w = port::packet(kRefused);
        w.u64(nonce);
        w.text(why);
        send(packet.peer, w.bytes());
    };
    if (version != kNetVersion) {
        refuse("You have version " + clean_name(version) + " and the host has " + kNetVersion + ". Update to play together.");
        return;
    }
    if (!in.text(name, kMostNameBytes) || !read(in, look)) {
        return;
    }
    auto known = std::find_if(peers_.begin(), peers_.end(), [&](const Peer& p) { return p.at == packet.peer && p.nonce == nonce; });
    if (known == peers_.end()) {
        const auto strangers = static_cast<std::size_t>(std::count_if(peers_.begin(), peers_.end(), [](const Peer& p) { return p.id < 0; }));
        const bool back = std::any_of(peers_.begin(), peers_.end(), [&](const Peer& p) { return p.at == packet.peer && p.id >= 0; });
        if ((players_.size() >= static_cast<std::size_t>(kMostPlayers) && !back) || strangers >= kMostStrangers) {
            refuse("The game is full.");
            return;
        }
        Peer peer;
        peer.at = packet.peer;
        peer.nonce = nonce;
        peer.link = Link(any_number(), now);
        peer.name = clean_name(name);
        peer.look = look;
        peer.since = now;
        peers_.push_back(std::move(peer));
        known = std::prev(peers_.end());
    }
    Writer w = port::packet(kWelcome);
    w.u64(nonce);
    w.u64(known->link.token());
    send(packet.peer, w.bytes());
}

// It has our token, so it really is where it says: in it comes.
void HostSession::welcome(Address at, std::uint64_t token) {
    // The same place again: it lost the connection and is back.
    for (std::size_t i = peers_.size(); i-- > 0;) {
        if (peers_[i].at == at && peers_[i].id >= 0) {
            drop(i);
        }
    }
    const auto it = std::find_if(peers_.begin(), peers_.end(), [&](const Peer& p) { return p.at == at && p.link.token() == token; });
    if (players_.size() >= static_cast<std::size_t>(kMostPlayers)) {
        goodbye(*it, "The game is full.");
        peers_.erase(it);
        return;
    }
    Peer& peer = *it;
    while (player(next_id_) != nullptr || next_id_ == 0) {
        next_id_ = (next_id_ + 1) % 250;
    }
    peer.id = next_id_;
    next_id_ = (next_id_ + 1) % 250;
    players_.push_back({peer.id, unique(peer.name, peer.id), peer.look, 0});
    see(peer);
    tell_roster();
}

bool HostSession::see(const Peer& peer) {
    Look look = peer.look;
    look.outfit = here_->known(look.outfit);
    for (Player& each : players_) {
        if (each.id == peer.id && !(each.look == look)) {
            each.look = look;
            return true;
        }
    }
    return false;
}

void HostSession::hear(Peer& peer, const Bytes& message) {
    Reader in(message);
    std::uint8_t kind = 0, round = 0;
    if (!in.u8(kind)) {
        return;
    }
    if (kind == kReady && in.u8(round)) {
        peer.ready = peer.in_round && round == round_.number;
    } else if (kind == kLook) {
        Look look;
        if (read(in, look)) {
            peer.look = look;
            if (see(peer)) {
                tell_roster();
            }
        }
    }
}

void HostSession::goodbye(const Peer& peer, const std::string& why) {
    Writer w = packet(kBye);
    w.u64(peer.link.token());
    w.text(why);
    for (int i = 0; i < 3; ++i) {
        send(peer.at, w.bytes());
    }
}

void HostSession::drop(std::size_t index) {
    const int id = peers_[index].id;
    peers_.erase(peers_.begin() + static_cast<std::ptrdiff_t>(index));
    if (id >= 0) {
        std::erase_if(players_, [id](const Player& p) { return p.id == id; });
        tell_roster();
    }
}

void HostSession::update(double now) {
    for (std::size_t i = peers_.size(); i-- > 0;) {
        const Peer& peer = peers_[i];
        if (peer.id < 0 ? now - peer.since > kAnswerWithin : peer.link.silent_for(now) > kSilence || peer.link.clogged()) {
            goodbye(peer, "The host heard nothing from you for too long.");
            drop(i);
        }
    }
    bool news = false;
    for (Peer& peer : peers_) {
        if (peer.id >= 0) {
            peer.courier.want(peer.link, *here_, peer.look.outfit.mods(), now);
            news = see(peer) || news;  // something of it has come
        }
    }
    if (news) {
        tell_roster();
    }
    for (Peer& peer : peers_) {
        if (peer.id >= 0) {
            for (const Bytes& each : peer.link.pack(now)) {
                send(peer.at, wrap(each));
            }
        }
    }
}

std::vector<Packet> HostSession::take() {
    std::vector<Packet> all;
    all.swap(out_);
    return all;
}

void HostSession::close() {
    for (const Peer& peer : peers_) {
        goodbye(peer, "The host left.");
    }
    peers_.clear();
    players_.resize(1);
}

GuestSession::GuestSession(Address host, const std::string& name, const Look& look, double now, Catalogue& here)
    : here_(&here), host_(host), name_(clean_name(name)), look_(look), nonce_(any_number()), began_(now) {}

void GuestSession::end(const std::string& why) {
    if (why_.empty()) {
        why_ = why.empty() ? "The host left." : why;
        in_ = false;
        out_.clear();
    }
}

void GuestSession::update(double now) {
    if (over()) {
        return;
    }
    if (!in_ && now - began_ > kJoinWithin) {
        end(welcomed_ ? "The host stopped answering." : "No answer from " + write_address(host_) + ". Is the host waiting, and are you both on the same network or VPN?");
        return;
    }
    if (!welcomed_) {
        if (now - asked_ >= kAskAgain) {
            asked_ = now;
            Writer w = packet(kHello);
            w.u64(nonce_);
            w.text(kNetVersion, 20);
            w.text(name_, kMostNameBytes);
            write(w, look_);
            out_.push_back({host_, w.bytes()});
        }
        return;
    }
    if (link_.silent_for(now) > kSilence || link_.clogged()) {
        end("Lost the connection to the host.");
        return;
    }
    // What's about to be on the track first, then what the others in the lobby have.
    std::vector<ModRef> all = to_come();
    for (const Player& each : players_) {
        const std::vector<ModRef> its = each.look.outfit.mods();
        all.insert(all.end(), its.begin(), its.end());
    }
    courier_.want(link_, *here_, all, now);
    for (const Bytes& each : link_.pack(now)) {
        out_.push_back({host_, wrap(each)});
    }
}

void GuestSession::receive(const Packet& packet, double now) {
    if (packet.peer != host_ || over()) {
        return;
    }
    Reader in(packet.data);
    std::uint8_t kind = 0;
    std::uint64_t number = 0;
    if (!open(in, kind)) {
        return;
    }
    if ((kind == kWelcome || kind == kRefused) && !welcomed_) {
        if (!in.u64(number) || number != nonce_) {
            return;
        }
        std::string why;
        if (kind == kRefused) {
            end(in.text(why) ? why : "The host said no.");
        } else if (in.u64(number)) {
            welcomed_ = true;
            link_ = Link(number, now);
            Writer w;  // anything will do to show we have the token
            w.u8(kLook);
            write(w, look_);
            link_.send(w.bytes());
        }
        return;
    }
    if (!welcomed_) {
        return;
    }
    if (kind == kBye) {
        std::string why;
        if (in.u64(number) && number == link_.token()) {
            in.text(why);
            end(why);
        }
        return;
    }
    if (kind != kTalk) {
        return;
    }
    std::vector<Bytes> messages;
    Bytes loose;
    if (!link_.unpack(in, now, messages, loose)) {
        return;
    }
    for (const Bytes& each : messages) {
        Bytes whole;
        if (courier_.take(link_, *here_, each, now, whole)) {
            hear(whole);
        }
    }
    if (!loose.empty()) {
        snapshots_.push_back(std::move(loose));
    }
}

void GuestSession::hear(const Bytes& message) {
    Reader in(message);
    std::uint8_t kind = 0;
    if (!in.u8(kind)) {
        return;
    }
    if (kind == kRoster) {
        Plan plan;
        bool playing = false;
        std::uint8_t count = 0;
        if (!read(in, plan, props_) || !in.flag(playing) || !in.u8(count) || count > kMostPlayers) {
            return;
        }
        std::vector<Player> all(count);
        for (Player& each : all) {
            std::uint8_t id = 0, points = 0;
            if (!in.u8(id) || !in.text(each.name, kMostNameBytes) || !read(in, each.look) || !in.u8(points)) {
                return;
            }
            each.id = id;
            each.name = clean_name(each.name);
            each.points = points;
        }
        if (!in_ && !all.empty()) {
            in_ = true;
            id_ = all.back().id;  // whoever has just come is last
        }
        players_ = std::move(all);
        plan_ = plan;
        playing_ = playing;
    } else if (kind == kStart) {
        RoundConfig round;
        if (decode_round(in, round, props_) && round.car_of(id_) >= 0) {
            start_ = std::move(round);
            ended_ = false;
            snapshots_.clear();
            news_.clear();
        }
    } else if (kind == kProps) {
        std::uint16_t from = 0;
        std::uint8_t count = 0;
        if (!in.u16(from) || !in.u8(count) || from + count > OwnTrack::kMostProps || (from > 0 && from != props_.size())) {
            return;
        }
        props_.resize(from);
        for (int i = 0; i < count; ++i) {
            std::uint32_t one = 0;
            OwnTrack::Prop it;
            if (!in.u32(one) || !unpacked(one, it)) {
                return;
            }
            props_.push_back(it);
        }
    } else if (kind == kLobby) {
        ended_ = true;
        start_.reset();
    } else if (kind == kNews) {
        news_.emplace_back(message.begin() + 1, message.end());
    }
}

void GuestSession::set_look(const Look& look) {
    if (!(look_ == look)) {
        look_ = look;
        if (welcomed_) {
            Writer w;
            w.u8(kLook);
            write(w, look_);
            link_.send(w.bytes());
        }
    }
}

std::vector<ModRef> GuestSession::to_come() const {
    std::vector<ModRef> all;
    if (start_) {
        for (const RoundCar& each : start_->cars) {
            const std::vector<ModRef> its = each.outfit.mods();
            all.insert(all.end(), its.begin(), its.end());
        }
    }
    return all;
}

std::optional<RoundConfig> GuestSession::take_start() {
    std::optional<RoundConfig> it;
    if (courier_.settled(*here_, to_come())) {
        it.swap(start_);
    }
    return it;
}

bool GuestSession::take_end() {
    const bool it = ended_;
    ended_ = false;
    return it;
}

void GuestSession::ready(std::uint8_t round) {
    Writer w;
    w.u8(kReady);
    w.u8(round);
    link_.send(w.bytes());
}

void GuestSession::steer(const Bytes& input, double now) {
    if (in_) {
        for (const Bytes& each : link_.pack(now, input)) {
            out_.push_back({host_, wrap(each)});
        }
    }
}

std::vector<Bytes> GuestSession::take_snapshots() {
    std::vector<Bytes> all;
    all.swap(snapshots_);
    return all;
}

std::vector<Bytes> GuestSession::take_news() {
    std::vector<Bytes> all;
    all.swap(news_);
    return all;
}

std::vector<Packet> GuestSession::take() {
    std::vector<Packet> all;
    all.swap(out_);
    return all;
}

void GuestSession::leave() {
    if (welcomed_ && !over()) {
        Writer w = packet(kBye);
        w.u64(link_.token());
        end("You left.");
        for (int i = 0; i < 3; ++i) {
            out_.push_back({host_, w.bytes()});
        }
    } else {
        end("You left.");
    }
}

double BadRoad::roll() {
    dice_ ^= dice_ << 13;
    dice_ ^= dice_ >> 17;
    dice_ ^= dice_ << 5;
    return dice_ / 4294967296.0;
}

void BadRoad::put(Packet packet, double now) {
    if (roll() >= loss) {
        late_.push_back({now + lag + jitter * roll(), std::move(packet)});
    }
}

std::vector<Packet> BadRoad::take(double now) {
    std::vector<Packet> due;
    std::stable_sort(late_.begin(), late_.end(), [](const Late& a, const Late& b) { return a.due < b.due; });
    std::size_t count = 0;
    while (count < late_.size() && late_[count].due <= now) {
        due.push_back(std::move(late_[count++].packet));
    }
    late_.erase(late_.begin(), late_.begin() + static_cast<std::ptrdiff_t>(count));
    return due;
}

}  // namespace dh::port
