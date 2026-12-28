// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "dh/port/conditions.hpp"
#include "dh/port/link.hpp"
#include "dh/port/outfit.hpp"
#include "dh/port/own_track.hpp"
#include "dh/port/people.hpp"

// Who plays with whom: one player hosts, the others join. Needs no sockets:
// packets go in with where they came from and come out with where they go.
// The same ideas as game/scripts/net/net_session.gd, but its own protocol.
namespace dh::port {

// Whoever plays together needs the same one: raise it with every change to
// the packets or to how the cars drive.
constexpr const char* kNetVersion = "unreal-16";
constexpr std::uint16_t kNetPort = 27015;
constexpr int kMostPlayers = 16;
constexpr int kMostCars = 16;
constexpr int kMostNameLetters = 20;

using Address = std::uint64_t;  // IPv4 << 16 | port
constexpr Address address_of(std::uint32_t ip, std::uint16_t port) { return static_cast<Address>(ip) << 16 | port; }
// "192.168.1.5" or "192.168.1.5:27016". 0 if it's neither.
Address read_address(const std::string& text);
std::string write_address(Address address);  // the port only if it isn't kNetPort

// The code of a game on the internet (unreal/Link): ten letters and digits,
// with or without the dash, in capitals or not. Empty if that's no code.
std::string read_code(const std::string& text);
std::string write_code(const std::string& code);  // BCDFG-23456

// No control characters, no broken UTF-8, not too long, never empty.
std::string clean_name(const std::string& raw);

struct Packet {
    Address peer = 0;
    Bytes data;
};

struct Look {
    int style = 0;  // one of ours: what a mod's car is made from
    int paint = 0;
    int person = 0;
    int tyres = 0;
    Outfit outfit{};
    bool operator==(const Look&) const = default;
};

struct Player {
    int id = 0;  // the host is 0
    std::string name;
    Look look;
    int points = 0;
    bool operator==(const Player&) const = default;
};

// What's to be played, as the host has set it.
struct Plan {
    bool hill = true;
    int time = 0;     // Daytime
    int paving = 0;
    int laps = 5;  // of a race
    int bots = 7;
    bool eight = false;  // a race on the figure eight
    bool derby = false;  // the last one running, in the arena
    int weather = 0;  // Weather
    bool road = false;  // a race on the road course
    bool county = false;  // a race on the long way round
    // With crates and what comes out of them: any race. At most one of the other five.
    bool arcade = false;
    // A race on a track that the host has drawn, instead of any of those. It
    // goes along whole, so nobody needs the file.
    OwnTrack own;
    bool operator==(const Plan&) const = default;
};

struct RoundCar {
    int player = -1;  // or a bot
    std::string name;
    int style = 0;
    std::array<double, 3> color{};
    int person = 0;
    int tyres = 0;
    Outfit outfit{};
    bool operator==(const RoundCar&) const = default;
};
struct RoundConfig {
    std::uint8_t number = 0;  // which round of the session, so that leftovers of the last don't count
    Plan plan;
    std::uint32_t seed = 1;
    std::vector<RoundCar> cars;

    int car_of(int player) const;  // -1: not in it
    bool operator==(const RoundConfig&) const = default;
};
Bytes encode_round(const RoundConfig& round);
// What stands beside a drawn track is too much for one message: it goes ahead
// of any plan that has it, and that only says how much, and a sum of it.
bool decode_round(Reader& in, RoundConfig& round, const std::vector<OwnTrack::Prop>& props = {});

// A game somebody's hosting nearby.
struct Found {
    Address at = 0;
    std::string name;
    std::string version;
    int players = 0;
    bool playing = false;
    bool same_version() const { return version == kNetVersion; }
};
Bytes ask_who_hosts();
bool read_found(const Packet& packet, Found& found);

class HostSession {
public:
    HostSession(const std::string& name, const Look& look, Catalogue& here = Catalogue::ours());

    // Every frame.
    void receive(const Packet& packet, double now);
    void update(double now);
    std::vector<Packet> take();

    const std::vector<Player>& players() const { return players_; }  // the host first
    const Player* player(int id) const;
    void set_look(const Look& look);
    void set_plan(const Plan& plan);
    void add_points(int player, int points);

    // Everyone here now is in it. Returns the round with its number.
    const RoundConfig& start(RoundConfig round);
    void back_to_lobby();
    bool playing() const { return playing_; }
    const RoundConfig& round() const { return round_; }
    // Somebody came or went since the round began.
    bool lineup_changed() const;
    std::vector<int> loading() const;  // in the round, but not there yet

    struct Input {
        int player = 0;
        Bytes data;
    };
    std::vector<Input> take_inputs();
    // Loose, to one that's in the round and there.
    void show(int player, const Bytes& snapshot, double now);
    bool watching(int player) const;
    // To everyone in the round, for certain.
    void tell(const Bytes& news);

    // Says goodbye to everybody. The last thing to take().
    void close();

private:
    struct Peer {
        Address at = 0;
        std::uint64_t nonce = 0;
        Link link;
        int id = -1;  // until it has answered
        std::string name;
        Look look;  // as it says; its Player has what of it is known here
        Courier courier;
        double since = 0.0;
        bool in_round = false;
        bool ready = false;
        std::vector<OwnTrack::Prop> props;  // the last it was told about
    };
    // With what stands beside its track, if that's news.
    void send_plan(Peer& peer, const Bytes& message, const Plan& plan);
    void tell_roster();
    void hello(const Packet& packet, Reader& in, double now);
    void welcome(Address at, std::uint64_t token);
    void goodbye(const Peer& peer, const std::string& why);
    void hear(Peer& peer, const Bytes& message);
    // True if there's something else of it to be seen than before.
    bool see(const Peer& peer);
    void drop(std::size_t index);
    Bytes roster() const;
    std::string unique(const std::string& name, int id) const;
    void send(Address to, const Bytes& data) { out_.push_back({to, data}); }

    Catalogue* here_;
    std::vector<Player> players_;
    std::vector<Peer> peers_;
    std::vector<Packet> out_;
    std::vector<Input> inputs_;
    Plan plan_;
    RoundConfig round_;
    bool playing_ = false;
    int next_id_ = 1;
};

class GuestSession {
public:
    GuestSession(Address host, const std::string& name, const Look& look, double now, Catalogue& here = Catalogue::ours());

    // Every frame.
    void receive(const Packet& packet, double now);
    void update(double now);
    std::vector<Packet> take();

    bool in() const { return in_; }
    // Not in any more, or never let in, and why.
    bool over() const { return !why_.empty(); }
    const std::string& why() const { return why_; }
    double silent_for(double now) const { return link_.silent_for(now); }

    Address host() const { return host_; }
    int id() const { return id_; }
    const std::vector<Player>& players() const { return players_; }
    const Plan& plan() const { return plan_; }
    bool playing() const { return playing_; }  // the others, perhaps without us
    void set_look(const Look& look);

    // Once for every round that begins with us in it, as soon as every mod in
    // it is here.
    std::optional<RoundConfig> take_start();
    // Once when everybody goes back to the lobby.
    bool take_end();
    void ready(std::uint8_t round);
    void steer(const Bytes& input, double now);  // loose
    std::vector<Bytes> take_snapshots();
    std::vector<Bytes> take_news();

    void leave();
    // There's no way to the host any more.
    void lose(const std::string& why) { end(why); }

private:
    void hear(const Bytes& message);
    void end(const std::string& why);
    std::vector<ModRef> to_come() const;  // in the round that's about to begin

    Catalogue* here_;
    Courier courier_;
    Address host_ = 0;
    std::string name_;
    Look look_;
    std::uint64_t nonce_ = 0;
    double began_ = 0.0;
    double asked_ = -1e9;
    bool welcomed_ = false;
    bool in_ = false;
    std::string why_;
    Link link_;
    int id_ = -1;
    std::vector<Player> players_;
    Plan plan_;
    std::vector<OwnTrack::Prop> props_;
    bool playing_ = false;
    std::optional<RoundConfig> start_;
    bool ended_ = false;
    std::vector<Packet> out_;
    std::vector<Bytes> snapshots_, news_;
};

// A bad connection, for tests: put it between take() and receive().
class BadRoad {
public:
    double lag = 0.0;     // s
    double jitter = 0.0;  // s more at most
    double loss = 0.0;    // 0..1
    explicit BadRoad(std::uint32_t seed = 1) : dice_(seed | 1u) {}
    bool bad() const { return lag > 0.0 || jitter > 0.0 || loss > 0.0; }
    void put(Packet packet, double now);
    std::vector<Packet> take(double now);

private:
    double roll();
    std::uint32_t dice_;
    struct Late {
        double due = 0.0;
        Packet packet;
    };
    std::vector<Late> late_;
};

}  // namespace dh::port
