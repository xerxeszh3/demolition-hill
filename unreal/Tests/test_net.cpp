// SPDX-License-Identifier: GPL-3.0-or-later
// Playing over the network without a network: packets go from hand to hand,
// late or not at all.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "dh/port/session.hpp"
#include "dh/port/snapshot.hpp"
#include "test_body.hpp"

using namespace dh::port;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

std::uint32_t dice = 1234567u;
std::uint32_t roll() {
    dice ^= dice << 13;
    dice ^= dice >> 17;
    dice ^= dice << 5;
    return dice;
}
double share() { return roll() / 4294967296.0; }

constexpr Address kHostAt = address_of(0x0a000001, kNetPort);
Address guest_at(int i) { return address_of(0x0a000100u + static_cast<std::uint32_t>(i), 50000); }

void test_link() {
    Link a(77, 0.0), b(77, 0.0);
    BadRoad there(3), back(5);
    there.lag = back.lag = 0.05;
    there.jitter = back.jitter = 0.08;
    there.loss = back.loss = 0.3;
    int sent = 0, got = 0, loose_got = 0;
    bool in_order = true;
    for (double now = 0.0; now < 120.0; now += 1.0 / 60.0) {
        if (sent < 700 && share() < 0.3) {
            Writer w;
            w.u32(static_cast<std::uint32_t>(sent++));
            for (std::uint32_t k = roll() % 500; k > 0; --k) {
                w.u8(1);
            }
            a.send(w.bytes());
        }
        for (const Bytes& p : a.pack(now, Bytes{9})) {
            check(p.size() <= kPacketMost, "a packet is too big");
            there.put({1, p}, now);
        }
        for (const Bytes& p : b.pack(now)) {
            back.put({2, p}, now);
        }
        std::vector<Bytes> messages;
        Bytes loose;
        for (const Packet& p : there.take(now)) {
            Reader in(p.data);
            check(b.unpack(in, now, messages, loose), "a good packet is refused");
            loose_got += loose.empty() ? 0 : 1;
        }
        for (const Bytes& m : messages) {
            Reader in(m);
            std::uint32_t number = 0;
            in.u32(number);
            in_order &= number == static_cast<std::uint32_t>(got++);
        }
        messages.clear();
        for (const Packet& p : back.take(now)) {
            Reader in(p.data);
            a.unpack(in, now, messages, loose);
        }
    }
    check(sent == 700 && got == sent && in_order, "messages: " + std::to_string(got) + " of " + std::to_string(sent) + (in_order ? "" : ", out of order"));
    check(a.waiting() == 0, "all is known to have arrived");
    check(loose_got > 4500 && loose_got < 5600, "loose ones come or don't: " + std::to_string(loose_got));
    // More messages than there are numbers, on a good road.
    Link c(1, 0.0), d(1, 0.0);
    int through = 0;
    for (int i = 0; i < 70000; ++i) {
        const double now = i * 0.01;
        c.send({static_cast<std::uint8_t>(i)});
        std::vector<Bytes> messages, none;
        Bytes loose;
        for (const Bytes& p : c.pack(now)) {
            Reader in(p);
            d.unpack(in, now, messages, loose);
        }
        for (const Bytes& p : d.pack(now)) {
            Reader in(p);
            c.unpack(in, now, none, loose);
        }
        for (const Bytes& m : messages) {
            check(m[0] == static_cast<std::uint8_t>(through++), "order after the numbers start over");
        }
    }
    check(through == 70000, "numbers start over: " + std::to_string(through));
    Link other(78, 0.0);
    Reader in(c.pack(1e6).front());
    std::vector<Bytes> messages;
    Bytes loose;
    check(!other.unpack(in, 0.0, messages, loose), "somebody else's packet is refused");
}

void test_words() {
    check(read_address("192.168.1.5") == address_of(0xc0a80105u, kNetPort), "an address");
    check(read_address(" 10.0.0.2:27016 ") == address_of(0x0a000002u, 27016), "an address with its port");
    for (const char* wrong : {"", "hello", "1.2.3", "1.2.3.4.5", "1.2.3.256", "1.2.3.4:", "1.2.3.4:0", "1.2.3.4:70000", "1.2.3.4 5", "0.0.0.0", "1.2.3.4x"}) {
        check(read_address(wrong) == 0, std::string("no address: ") + wrong);
    }
    for (const char* right : {"100.64.3.9", "127.0.0.1:5"}) {
        check(write_address(read_address(right)) == right, right);
    }
    for (const char* right : {"BCDFG-23456", "bcdfg23456", " bc dfg-234 56 "}) {
        check(read_code(right) == "BCDFG23456" && read_address(right) == 0, std::string("a code: ") + right);
    }
    for (const char* wrong : {"", "BCDFG-2345", "BCDFG-234567", "ABCDFG2345", "BCDFG-1234O", "192.168.1.5", "10.10.10.10", "BCDFG-2345\xc3\xa9"}) {
        check(read_code(wrong).empty(), std::string("no code: ") + wrong);
    }
    check(write_code("BCDFG23456") == "BCDFG-23456" && write_code("").empty(), "a code to read out");
    check(clean_name("  Bob\n\t ") == "Bob", "a name with control characters");
    check(clean_name("") == "Driver" && clean_name(" \x01 ") == "Driver", "no name");
    check(clean_name("J\xc3\xb6rg \xe2\x98\x83") == "J\xc3\xb6rg \xe2\x98\x83", "letters of all kinds");
    check(clean_name("a\xff\xc3") == "a", "broken letters");
    check(clean_name(std::string(50, 'x')).size() == 20, "a long name");
    std::string snow;
    for (int i = 0; i < 30; ++i) {
        snow += "\xe2\x98\x83";
    }
    check(clean_name(snow).size() <= 40 && clean_name(clean_name(snow)) == clean_name(snow), "a long name of long letters");
}

// Everybody and the roads between them.
struct Net {
    HostSession host;
    std::vector<std::unique_ptr<GuestSession>> guests;
    std::vector<bool> cut;
    BadRoad road;
    double now = 0.0;

    explicit Net(const Look& look = {1, 2}, Catalogue& here = Catalogue::ours()) : host("Host", look, here) {}

    GuestSession& join(const std::string& name, const Look& look = {3, 4, 6, 2}, Catalogue& here = Catalogue::ours()) {
        guests.push_back(std::make_unique<GuestSession>(kHostAt, name, look, now, here));
        cut.push_back(false);
        return *guests.back();
    }
    void carry(const Packet& p, Address from) {
        // On the road the address is where it goes; the other end needs where it's from.
        Writer w;
        w.u64(from);
        w.raw(p.data);
        road.put({p.peer, w.bytes()}, now);
    }
    void step(double dt = 1.0 / 60.0) {
        now += dt;
        host.update(now);
        for (const Packet& p : host.take()) {
            carry(p, kHostAt);
        }
        for (std::size_t i = 0; i < guests.size(); ++i) {
            guests[i]->update(now);
            for (const Packet& p : guests[i]->take()) {
                if (!cut[i]) {
                    carry(p, guest_at(static_cast<int>(i)));
                }
            }
        }
        for (const Packet& p : road.take(now)) {
            Reader in(p.data);
            Packet arrives;
            in.u64(arrives.peer);
            in.raw(arrives.data, in.remaining());
            if (p.peer == kHostAt) {
                host.receive(arrives, now);
            }
            for (std::size_t i = 0; i < guests.size(); ++i) {
                if (p.peer == guest_at(static_cast<int>(i)) && !cut[i]) {
                    guests[i]->receive(arrives, now);
                }
            }
        }
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) {
            step();
        }
    }
};

RoundConfig round_for(const HostSession& host, int bots, bool hill) {
    RoundConfig round;
    round.plan.hill = hill;
    round.seed = 5;
    for (const Player& each : host.players()) {
        round.cars.push_back({each.id, each.name, each.look.style, {0.5, 0.25, 0.0}, each.look.person, each.look.tyres, each.look.outfit});
    }
    for (int i = 0; i < bots; ++i) {
        round.cars.push_back({-1, "Bot", 2, {0.0, 1.0, 0.5}, 9});
    }
    return round;
}

void test_session() {
    Net net;
    net.road.lag = 0.04;
    net.road.loss = 0.1;
    GuestSession& a = net.join("Driver");
    GuestSession& b = net.join("Driver");
    GuestSession& c = net.join("Host");
    net.run(4.0);
    check(a.in() && b.in() && c.in(), "three friends get in");
    check(net.host.players().size() == 4 && a.players() == net.host.players() && c.players() == net.host.players(), "all see the same people");
    std::vector<std::string> names;
    for (const Player& each : net.host.players()) {
        names.push_back(each.name);
    }
    std::sort(names.begin(), names.end());
    check(names == std::vector<std::string>{"Driver", "Driver 2", "Host", "Host 2"}, "no two names are the same");
    for (GuestSession* each : {&a, &b, &c}) {
        const Player* me = net.host.player(each->id());
        check(me != nullptr && me->look == Look{3, 4, 6, 2} && each->id() != 0, "a guest knows who it is");
    }
    b.set_look({5, 9, 0, kTyreSets - 1});
    Plan plan;
    plan.hill = false;
    plan.paving = 2;
    plan.laps = 10;
    plan.eight = true;
    plan.time = static_cast<int>(Daytime::Morning);
    plan.weather = static_cast<int>(Weather::Fog);
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && net.host.player(b.id())->look == Look{5, 9, 0, kTyreSets - 1} && c.players() == net.host.players(), "changes get round");
    check(!a.take_start(), "no round yet");
    plan.eight = false;
    plan.derby = true;
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && c.plan().derby, "a derby next");
    plan.derby = false;
    plan.road = true;
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && c.plan().road, "or the road course");
    plan.arcade = true;
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && c.plan().arcade, "with crates across it");
    plan.road = false;
    plan.county = true;
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && c.plan().county && c.plan().arcade, "or the long way round");
    plan.county = false;
    plan.own = OwnTrack::examples()[1];
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && c.plan().own == OwnTrack::examples()[1] && c.plan().arcade, "or one that somebody has drawn");
    // With things beside it, as many as there may be: they go ahead in messages of their own.
    plan.own.name = "Dressed";
    TrackDrawing drawing(plan.own);
    for (int i = 0; i < 4000 && drawing.track().props.size() < static_cast<std::size_t>(OwnTrack::kMostProps); ++i) {
        const int at = drawing.add_prop(i % static_cast<int>(PropIs::Count), -290.0 + i * 37 % 581, -290.0 + i * 101 % 577);
        if (!drawing.look().good()) {
            drawing.remove_prop(at);
        }
    }
    plan.own = drawing.track();
    check(plan.own.props.size() == static_cast<std::size_t>(OwnTrack::kMostProps), "too few things to try");
    net.host.set_plan(plan);
    net.run(3.0);
    check(a.plan() == plan && b.plan() == plan && c.plan() == plan, "or one with things beside it");
    plan.own.props.resize(3);
    net.host.set_plan(plan);
    plan.laps = 7;
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && c.plan() == plan, "or with less");
    {
        RoundConfig one;
        one.plan = plan;
        one.plan.arcade = false;
        one.cars.push_back({0, "One"});
        const Bytes sent = encode_round(one);
        RoundConfig back;
        Reader in(sent), again(sent), wrong(sent);
        std::vector<OwnTrack::Prop> others = plan.own.props;
        others[1].turn = (others[1].turn + 1) % 360;
        check(decode_round(in, back, plan.own.props) && back == one, "a round with things beside the track");
        check(!decode_round(again, back) && !decode_round(wrong, back, others), "a round with other things there");
    }
    plan.own.props.clear();
    net.host.set_plan(plan);
    net.run(2.0);
    check(a.plan() == plan && c.plan().own.props.empty(), "or none again");
    for (int bits = 0; bits < 128; ++bits) {
        RoundConfig one;
        one.plan.hill = (bits & 1) != 0;
        one.plan.eight = (bits & 2) != 0;
        one.plan.derby = (bits & 4) != 0;
        one.plan.road = (bits & 8) != 0;
        one.plan.county = (bits & 16) != 0;
        one.plan.arcade = (bits & 32) != 0;
        one.plan.own = (bits & 64) != 0 ? OwnTrack::fresh("Mine") : OwnTrack{};
        one.cars.push_back({});
        one.cars[0].name = "One";
        const int layouts = one.plan.hill + one.plan.eight + one.plan.derby + one.plan.road + one.plan.county + one.plan.own.any();
        const bool sense = layouts <= 1 && !(one.plan.arcade && (one.plan.hill || one.plan.derby));
        const Bytes sent = encode_round(one);
        Reader in(sent);
        RoundConfig back;
        check(decode_round(in, back) == sense && (!sense || back == one), "a plan of " + std::to_string(bits));
    }

    // The most there can be, for one round.
    RoundConfig crowded;
    crowded.plan.hill = false;
    crowded.plan.own = OwnTrack::fresh(std::string(kMostNameLetters, 'W'));
    while (crowded.plan.own.corners.size() < static_cast<std::size_t>(OwnTrack::kMostCorners)) {
        crowded.plan.own.corners.push_back({-100, 110 - 5 * static_cast<int>(crowded.plan.own.corners.size()), 45});
    }
    std::reverse(crowded.plan.own.corners.begin() + 4, crowded.plan.own.corners.end());
    for (int i = 0; i < kMostCars; ++i) {
        crowded.cars.push_back({i, clean_name("\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96\xc3\x84\xc3\x96"), 1, {0.5, 0.25, 0.0}, 3, 1, {~0ULL, ~1ULL, {1, 2, 3, 4, 5, 6}, 99}});
    }
    crowded.plan.own.props = drawing.track().props;
    const Bytes most = encode_round(crowded);
    std::printf("the largest round takes %zu bytes\n", most.size() + 1);
    {
        Link one(5, 0.0), other(5, 0.0);
        Courier there;
        Bytes whole;
        Courier::send(one, most);
        std::vector<Bytes> messages;
        Bytes loose;
        for (const Bytes& p : one.pack(1.0)) {
            Reader in(p);
            other.unpack(in, 1.0, messages, loose);
        }
        int wholes = 0;
        for (const Bytes& each : messages) {
            wholes += there.take(other, Catalogue::ours(), each, 1.0, whole) ? 1 : 0;
        }
        check(messages.size() > 1 && wholes == 1 && whole == most, "the largest round doesn't arrive in one piece");
    }
    // Tracks that can't be raced, or aren't what they should be, don't get in.
    for (int i = 0; i < 6; ++i) {
        RoundConfig bad;
        bad.plan.hill = false;
        bad.plan.own = OwnTrack::fresh("Bad");
        OwnTrack& it = bad.plan.own;
        i == 0 ? void(it.corners.resize(2)) : i == 1 ? void(it.corners[0].x = 251) : i == 2 ? void(it.width = 200) : i == 3 ? void(it.start = 9) : i == 4 ? void(it.scenery = 3) : std::swap(it.corners[0], it.corners[1]);
        bad.cars.push_back({0, "One"});
        const Bytes sent = encode_round(bad);
        Reader in(sent);
        RoundConfig back;
        check(!decode_round(in, back), "a bad track gets in, " + std::to_string(i));
    }

    RoundConfig first = round_for(net.host, 3, false);
    first.plan.own = drawing.track();
    const RoundConfig round = net.host.start(first);
    net.run(2.0);
    const auto got = a.take_start();
    check(round.plan.own.props.size() > 300 && got && *got == round && got->car_of(a.id()) == net.host.round().car_of(a.id()) && a.playing() && b.take_start(), "the round begins for everyone");
    check(!a.take_start(), "... once");
    check(net.host.loading().size() == 3, "nobody's there yet");
    a.steer({1, 2, 3}, net.now);
    net.run(0.5);
    check(net.host.take_inputs().empty(), "no steering before that");
    a.ready(round.number);
    b.ready(static_cast<std::uint8_t>(round.number + 1));
    c.ready(round.number);
    net.run(1.0);
    check(net.host.loading() == std::vector<int>{b.id()}, "one's still loading");
    b.ready(round.number);
    net.run(1.0);
    check(net.host.loading().empty() && !net.host.lineup_changed(), "all there");
    a.steer({1, 2, 3}, net.now);
    a.steer({1, 2, 3}, net.now);
    a.steer({1, 2, 3}, net.now);
    net.run(0.5);
    const auto inputs = net.host.take_inputs();
    check(!inputs.empty() && inputs.front().player == a.id() && inputs.front().data == Bytes{1, 2, 3}, "steering");
    for (int i = 0; i < 10; ++i) {
        net.host.show(a.id(), {static_cast<std::uint8_t>(i)}, net.now);
        net.host.tell({static_cast<std::uint8_t>(i), 7});
    }
    net.run(1.0);
    const auto news = c.take_news();
    check(a.take_snapshots().size() >= 5 && b.take_snapshots().empty(), "pictures go to one");
    check(news.size() == 10 && news[9] == Bytes{9, 7}, "news goes to all");

    GuestSession& late = net.join("Late");
    net.run(4.0);  // a lost packet or two holds it up
    check(late.in() && late.playing() && !late.take_start() && net.host.lineup_changed(), "coming late means waiting");
    net.host.add_points(a.id(), 2);
    net.host.back_to_lobby();
    net.run(1.0);
    check(a.take_end() && !a.take_end() && !late.take_end() && !late.playing() && net.host.player(a.id())->points == 2 && late.players() == net.host.players(), "back to the lobby");
    net.host.start(round_for(net.host, 0, false));
    net.run(1.0);
    check(late.take_start() && a.take_start()->plan.hill == false, "now all are in it");

    b.leave();
    net.run(1.0);
    check(b.over() && net.host.players().size() == 4 && net.host.lineup_changed(), "one leaves");
    net.cut[2] = true;
    net.run(24.0);
    check(net.host.players().size() == 4 && !c.over(), "a silent one is waited for");
    net.run(3.0);
    check(net.host.players().size() == 3 && c.over(), "but not for ever: " + c.why());
    net.host.close();
    net.run(1.0);
    check(a.over() && a.why() == "The host left." && late.over() && net.host.players().size() == 1, "the host leaves");

    Net full;
    for (int i = 0; i < 17; ++i) {
        full.join("Driver");
    }
    full.run(3.0);
    int in = 0, refused = 0;
    for (const auto& each : full.guests) {
        in += each->in() ? 1 : 0;
        refused += each->over() && each->why() == "The game is full." ? 1 : 0;
    }
    check(in == 15 && refused == 2 && full.host.players().size() == 16, "sixteen at most: " + std::to_string(in) + " in, " + std::to_string(refused) + " refused");
    RoundConfig big = round_for(full.host, 0, true);
    for (RoundCar& car : big.cars) {
        car.name = clean_name(std::string(20, 'W'));
    }
    full.host.start(big);
    full.run(1.0);
    check(full.guests[14]->take_start().has_value() || full.guests[13]->take_start().has_value(), "a full round fits a message");
    // The same place again, as after a crash.
    full.guests[3] = std::make_unique<GuestSession>(kHostAt, "Back", Look{}, full.now);
    full.run(3.0);
    check(full.host.players().size() == 16 && full.guests[3]->in(), "back again: " + std::to_string(full.host.players().size()));

    Net none;
    none.road.loss = 1.0;
    GuestSession& lonely = none.join("Lonely");
    none.run(13.0);
    check(lonely.over() && lonely.why().find("No answer") == 0, "nobody there: " + lonely.why());

    // Older versions, and people looking round.
    HostSession host("Host", {});
    Writer old;
    old.u8('D');
    old.u8('H');
    old.u8(3);
    old.u64(42);
    old.text("0.1");
    host.receive({guest_at(0), old.bytes()}, 0.0);
    auto out = host.take();
    check(out.size() == 1 && host.players().size() == 1, "another version is refused");
    host.receive({guest_at(0), ask_who_hosts()}, 0.0);
    out = host.take();
    Found found;
    check(out.size() == 1 && read_found({kHostAt, out[0].data}, found) && found.name == "Host" && found.same_version() && found.players == 1 && !found.playing && found.at == kHostAt, "found on the network");
    check(out[0].data.size() <= ask_who_hosts().size(), "no more comes back than went out");
}

// What one player has, so that several can be in one program. What comes in is
// read as in the game.
class Drawer : public Catalogue {
public:
    bool has(const ModRef& it) const override { return at(it) != nullptr; }
    bool find(const ModRef& it, std::string& id, std::string& text) const override {
        const One* const one = at(it);
        if (one == nullptr) {
            return false;
        }
        id = one->id;
        text = lies ? one->text + " " : one->text;
        ++given;
        return true;
    }
    bool take(const ModRef& it, const std::string& id, const std::string& text) override {
        Troubles troubles;
        ++offered;
        if (admit(it.kind, id, text, troubles) < 0) {
            return false;
        }
        all.push_back({it, id, text});
        return true;
    }
    ModKey add(ModKind kind, const std::string& id, const std::string& text) {
        const ModRef it{kind, key_for(kind, id, text)};
        all.push_back({it, id, text});
        return it.key;
    }
    bool lies = false;
    mutable int given = 0;
    int offered = 0;

private:
    struct One {
        ModRef it;
        std::string id, text;
    };
    const One* at(const ModRef& it) const {
        const auto found = std::find_if(all.begin(), all.end(), [&](const One& each) { return each.it == it; });
        return found == all.end() ? nullptr : &*found;
    }
    std::vector<One> all;
};

std::string some_car(const std::string& name, std::size_t long_as = 0) { return "{\"comment\": \"" + std::string(long_as, 'x') + "\", \"name\": \"" + name + "\", \"base\": \"suv\", \"size\": {\"wheel_radius\": 0.6}}"; }
std::string some_job(const std::string& name) { return "{\"name\": \"" + name + "\", \"parts\": [{\"is\": \"disc\", \"at\": [2.7, 1.0], \"radius\": 0.3, \"color\": \"red\"}]}"; }
std::string some_gear(const std::string& name) { return "{\"name\": \"" + name + "\", \"mount\": \"roof\", \"parts\": [{\"is\": \"box\", \"at\": [0, 0.1, 0], \"size\": [0.3, 0.2, 0.3], \"color\": \"red\"}]}"; }

void test_mods() {
    // What's written comes back, and nothing else does.
    for (int bits = 0; bits < 256; ++bits) {
        Outfit one, back;
        one.car = (bits & 1) != 0 ? 11 : 0;
        one.job = (bits & 2) != 0 ? 12 : 0;
        for (std::size_t i = 0; i < one.gear.size(); ++i) {
            one.gear[i] = (bits >> (i + 2) & 1) != 0 ? 13 + i : 0;
        }
        one.number = 1 + bits % 99;
        Writer w;
        write(w, one);
        Reader in(w.bytes());
        check(read(in, back) && back == one && in.remaining() == 0, "an outfit");
    }
    for (const Bytes& wrong : {Bytes{}, Bytes{1}, Bytes{0, 0}, Bytes{100, 0}, Bytes{1, 1, 2, 3}, Bytes{1, 1, 0, 0, 0, 0, 0, 0, 0, 0}}) {
        Outfit back;
        Reader in(wrong);
        check(!read(in, back), "no outfit");
    }
    {
        // Ours have numbers here, and an accessory only goes where it belongs.
        Troubles troubles;
        const int car = admit(ModKind::Car, "t/one", some_car("One"), troubles), roof = admit(ModKind::Gear, "t/box", some_gear("Box"), troubles);
        check(car >= static_cast<int>(BodyStyle::Count) && roof >= 0, "a car and a box");
        GearSet set = kNoGear;
        set[static_cast<std::size_t>(Mount::Roof)] = roof;
        const Outfit it = outfit_of(car, 3, set, 41);
        check(style_in(it, 1) == car && job_in(it) == 3 && gear_in(it) == set && it.number == 41 && it.mods().size() == 3, "an outfit there and back");
        const Outfit plain = outfit_of(2, -1, kNoGear, 7);
        check(style_in(plain, 2) == 2 && job_in(plain) == -1 && gear_in(plain) == kNoGear && plain.mods().empty(), "nothing on it");
        Outfit odd;
        odd.car = 99;
        odd.job = it.car;
        odd.gear[static_cast<std::size_t>(Mount::Rear)] = it.gear[static_cast<std::size_t>(Mount::Roof)];
        check(style_in(odd, 4) == 4 && job_in(odd) == -1 && gear_in(odd) == kNoGear, "what nobody knows, and a roof's box on the bumper");
        check(Catalogue::ours().known(it) == it && Catalogue::ours().known(odd).car == 0, "what's known");
    }

    Drawer hosts, as, bs, cs, ds;
    Look host{1, 2}, look_a{3, 4, 6, 2}, look_b{0, 0, 1, 1}, look_c{5, 1, 2, 0};
    host.outfit.car = hosts.add(ModKind::Car, "h/long", some_car("Long", 30000));
    look_a.outfit.car = as.add(ModKind::Car, "a/car", some_car("A's"));
    look_a.outfit.job = as.add(ModKind::Paint, "a/job", some_job("Spot"));
    look_a.outfit.gear[0] = as.add(ModKind::Gear, "a/box", some_gear("A box"));
    look_a.outfit.number = 88;
    look_c.outfit.car = cs.add(ModKind::Car, "c/car", some_car("C's"));
    cs.lies = true;
    Net net(host, hosts);
    net.road.lag = 0.05;
    net.road.jitter = 0.03;
    net.road.loss = 0.1;
    GuestSession& a = net.join("A", look_a, as);
    GuestSession& b = net.join("B", look_b, bs);
    GuestSession& c = net.join("C", look_c, cs);
    net.run(12.0);
    const auto wears = [&](const GuestSession& who) { return net.host.player(who.id())->look; };
    check(a.in() && b.in() && c.in() && wears(a) == look_a && a.players() == net.host.players() && b.players() == net.host.players(), "everybody sees what A came in");
    bool everywhere = true;
    for (const ModRef& each : look_a.outfit.mods()) {
        everywhere &= hosts.has(each) && bs.has(each) && cs.has(each);
    }
    check(everywhere, "the recipes are everywhere");
    for (const Drawer* each : {&as, &bs, &cs}) {
        check(each->has({ModKind::Car, host.outfit.car}), "a recipe of 30 KB as well");
    }
    check(wears(c).outfit.car == 0 && wears(c).style == 5 && !bs.has({ModKind::Car, look_c.outfit.car}), "what isn't what was asked for is left out");
    check(as.given == 3 && cs.given == 1 && as.offered == 1 && bs.offered == 4 && hosts.offered == 3 && hosts.given == 3 * 1 + 3 * 2, "nothing goes twice: " + std::to_string(as.given) + " " + std::to_string(cs.given) + " " + std::to_string(as.offered) + " " + std::to_string(bs.offered) + " " + std::to_string(hosts.offered) + " " + std::to_string(hosts.given));

    // Somebody changes, and the round begins before the news is everywhere.
    look_b.outfit.car = bs.add(ModKind::Car, "b/late", some_car("Late", 20000));
    b.set_look(look_b);
    for (int i = 0; i < 1200 && !hosts.has({ModKind::Car, look_b.outfit.car}); ++i) {
        net.step();
    }
    net.step();
    check(wears(b) == look_b && !as.has({ModKind::Car, look_b.outfit.car}), "the host has it first");
    const RoundConfig round = net.host.start(round_for(net.host, 1, true));
    check(round.cars[2].outfit == look_b.outfit, "the round has it");
    std::optional<RoundConfig> got_a, got_b;
    double a_at = 0.0, b_at = 0.0;
    for (int i = 0; i < 1200 && (!got_a || !got_b); ++i) {
        net.step();
        if (!got_a && (got_a = a.take_start())) {
            a_at = net.now;
            check(as.has({ModKind::Car, look_b.outfit.car}), "a round with something missing");
        }
        if (!got_b && (got_b = b.take_start())) {
            b_at = net.now;
        }
    }
    check(got_a && got_b && *got_a == round && *got_b == round && b_at < a_at, "nobody starts without everybody's car");
    check(net.host.loading().size() == 3, "until then the host waits");
    // Late to it, with everything still to come.
    GuestSession& d = net.join("D", {}, ds);
    net.run(15.0);
    check(d.in() && ds.has({ModKind::Car, look_b.outfit.car}) && ds.has({ModKind::Car, host.outfit.car}) && ds.has({ModKind::Gear, look_a.outfit.gear[0]}), "whoever comes late gets them all");
    // One nobody can read, though it's what it says it is.
    net.host.back_to_lobby();
    look_a.outfit.car = as.add(ModKind::Car, "a/bad", "{\"name\": \"Bad\", \"wings\": 2}");
    a.set_look(look_a);
    net.run(3.0);
    check(wears(a).outfit.car == 0 && wears(a).outfit.job == look_a.outfit.job && b.players() == net.host.players(), "one that's no good is left out");
    net.host.start(round_for(net.host, 0, true));
    net.run(1.0);
    check(a.take_start() && d.take_start(), "and holds nobody up");
    // A round that's over before it could begin.
    net.host.back_to_lobby();
    look_b.outfit.car = bs.add(ModKind::Car, "b/later", some_car("Later", 30000));
    b.set_look(look_b);
    for (int i = 0; i < 1200 && !hosts.has({ModKind::Car, look_b.outfit.car}); ++i) {
        net.step();
    }
    net.step();
    net.host.start(round_for(net.host, 0, true));
    net.host.back_to_lobby();
    net.run(5.0);
    check(!a.take_start() && a.take_end() && as.has({ModKind::Car, look_b.outfit.car}), "over before it began");
    check(a.in() && b.in() && c.in() && d.in(), "all still there");

    // Post that nobody asked for, in pieces that don't belong together, or too much of it.
    Drawer mine, theirs;
    Link link(3, 0.0);
    Courier post;
    Bytes whole;
    const auto recipe = [](ModKind kind, ModKey key, const std::string& id, const std::string& text) {
        Writer w;
        w.u8(202);
        w.u8(static_cast<std::uint8_t>(kind));
        w.u64(key);
        w.text(id);
        w.raw(Bytes(text.begin(), text.end()));
        return w.bytes();
    };
    const std::string text = some_car("Uninvited"), other = some_car("Another");
    const ModRef one{ModKind::Car, theirs.add(ModKind::Car, "u/one", text)}, two{ModKind::Car, theirs.add(ModKind::Car, "u/two", other)};
    check(!post.take(link, mine, recipe(one.kind, one.key, "u/one", text), 0.0, whole) && !mine.has(one) && mine.offered == 0, "nobody asked");
    post.want(link, mine, {one, two}, 0.0);
    check(link.waiting() == 1 && !post.settled(mine, {one}) && post.settled(mine, {}), "asked");
    post.want(link, mine, {one, two}, 1.0);
    check(link.waiting() == 1, "one at a time");
    post.take(link, mine, recipe(two.kind, two.key, "u/two", other), 1.0, whole);
    check(!mine.has(two), "the wrong one");
    post.take(link, mine, recipe(one.kind, one.key, "u/one", text), 1.0, whole);
    check(mine.has(one) && post.settled(mine, {one}) && !post.settled(mine, {one, two}), "the right one");
    post.want(link, mine, {one, two}, 2.0);
    post.want(link, mine, {one, two}, 21.0);
    check(link.waiting() == 2 && !post.settled(mine, {two}), "there's time");
    post.want(link, mine, {one, two}, 23.0);
    check(link.waiting() == 2 && post.settled(mine, {one, two}), "but not for ever");
    Bytes piece(1000, 7);
    piece[0] = 200;
    piece[1] = 1;
    for (int i = 0; i < 5000; ++i) {
        check(!post.take(link, mine, piece, 23.0, whole), "a piece isn't a whole");
    }
    piece[1] = 0;
    check(!post.take(link, mine, piece, 23.0, whole), "far too much");
    check(post.take(link, mine, piece, 23.0, whole) && whole.size() == 998, "and well again");
    for (int i = 0; i < 300; ++i) {
        const ModRef none{ModKind::Paint, static_cast<ModKey>(1000 + i)};
        post.want(link, mine, {none}, 24.0);
        post.take(link, mine, recipe(none.kind, none.key, "", ""), 24.0, whole);
        check(post.settled(mine, {none}), "one that nobody has");
    }
    check(link.waiting() < 300, "it stops asking");
    for (int i = 0; i < 60000; ++i) {
        Bytes data = recipe(two.kind, two.key, "u/two", other);
        data[0] = static_cast<std::uint8_t>(200 + roll() % 4);
        for (int k = 0; k < 3; ++k) {
            data[1 + roll() % (data.size() - 1)] = static_cast<std::uint8_t>(roll());
        }
        data.resize(roll() % (data.size() + 1));
        post.take(link, mine, data, 24.0, whole);
    }
    check(!mine.has(two) && link.waiting() <= 300, "garbage: " + std::to_string(link.waiting()));
}

void test_garbage() {
    Net net;
    GuestSession& a = net.join("A");
    net.run(1.0);
    net.host.start(round_for(net.host, 1, true));
    net.run(1.0);
    a.ready(1);
    net.run(1.0);
    RoundConfig drawn = round_for(net.host, 1, false);
    drawn.plan.own = OwnTrack::examples()[0];
    const Bytes good = encode_round(round_for(net.host, 1, true)), theirs = encode_round(drawn);
    RoundConfig round;
    std::vector<Vec3> centers(4);
    Snapshot shot, back;
    shot.cars.resize(2);
    shot.bodies.resize(4);
    shot.health.resize(2);
    const Bytes picture = encode_snapshot(shot);
    check(decode_snapshot(picture, centers, 2, back), "a picture");
    int fits = 0;
    for (int i = 0; i < 60000; ++i) {
        Bytes data = i % 6 == 0 ? good : i % 6 == 3 ? theirs : i % 3 == 1 ? picture : Bytes(roll() % 60);
        for (int k = 0; k < 4 && !data.empty(); ++k) {
            data[roll() % data.size()] = static_cast<std::uint8_t>(roll());
        }
        if (roll() % 4 == 0) {
            data.resize(roll() % (data.size() + 1));
        }
        Reader in(data);
        fits += decode_round(in, round) ? 1 : 0;
        if (decode_snapshot(data, centers, 2, back)) {
            for (const BodyNow& each : back.bodies) {
                check(std::isfinite(each.state.pose.right.x + each.state.linear_velocity.length() + each.state.pose.origin.length()), "nonsense gets in");
            }
        }
        std::vector<KnockNews> knocks;
        decode_knocks(data, 0, 2, knocks);
        InputNews input;
        decode_input(data, input);
        Bytes framed = {'D', 'H', static_cast<std::uint8_t>(roll() % 9)};
        framed.insert(framed.end(), data.begin(), data.end());
        net.host.receive({i % 2 ? guest_at(0) : guest_at(static_cast<int>(roll() % 50)), framed}, net.now);
        a.receive({kHostAt, framed}, net.now);
    }
    net.host.take();
    net.run(10.0);
    check(a.in() && net.host.players().size() == 2, "nobody's thrown out by garbage");
    check(fits > 0, "some of it was fit to read");
}

void test_packing() {
    double worst = 0.0;
    for (int i = 0; i < 2000; ++i) {
        const Quat q = Quat{share() - 0.5, share() - 0.5, share() - 0.5, share() - 0.5}.normalized();
        const Quat r = turn_of(pose_from({}, q));
        worst = std::max(worst, (r * q.inverse()).normalized().angle());
        const Quat half = q.part(0.5);
        worst = std::max(worst, (half * half * q.inverse()).normalized().angle());
    }
    check(worst < 1e-6, "turns survive: " + std::to_string(worst));

    for (const int gear : {-1, 0, 1, 4, dh::vehicle::kAutomatic, 77, -5}) {
        InputNews sent, got;
        sent.input.gear = gear;
        const int wanted = gear >= -1 && gear <= 4 ? gear : dh::vehicle::kAutomatic;
        check(decode_input(encode_input(sent), got) && got.input.gear == wanted, "gear " + std::to_string(gear) + " arrives as " + std::to_string(got.input.gear));
    }

    for (int held = 0; held < 24; ++held) {
        InputNews sent, got;
        sent.input.handbrake = (held & 1) != 0;
        sent.horn = (held & 2) != 0;
        sent.back = (held & 4) != 0;
        sent.help = static_cast<Help>(held >> 3);
        sent.uses = static_cast<std::uint8_t>(held * 31);
        sent.resets = 9;
        check(decode_input(encode_input(sent), got) && got.input.handbrake == sent.input.handbrake && got.horn == sent.horn && got.back == sent.back && got.uses == sent.uses && got.resets == 9 && got.help == sent.help, "handbrake, horn, what's used and the help, " + std::to_string(held));
    }

    {
        Bytes odd = encode_input({});
        InputNews got;
        odd[6] = 24;  // help there is none of
        check(!decode_input(odd, got), "an input with an unknown kind of help is taken");
    }

    const CarSetup setup = car_setup(BodyStyle::Van);
    Snapshot shot;
    shot.round = 3;
    shot.tick = 123456;
    shot.go = 123999;
    shot.heard = 65535;
    shot.heard_ago = 0.012;
    shot.finished = true;
    shot.hill.winner = 1;
    shot.hill.truck_laps = 2.5;
    shot.cars.resize(16);
    shot.cars[1] = {0.5, true, false, true, true, 4, 5};
    shot.bodies.resize(18);
    BodyNow& body = shot.bodies[1];
    body.state.pose = pose_from({40.0, 1.5, -60.0}, Quat::about({0.1, 2.0, -0.2}));
    body.state.linear_velocity = {10.0, 0.0, -20.0};
    body.input.steer = -0.5;
    body.input.throttle = 1.0;
    std::vector<Vec3> centers(18, setup.center_of_mass);
    shot.health.assign(16, {});
    shot.health[2][3] = 77;
    Snapshot back;
    Bytes data = encode_snapshot(shot);
    check(data.size() + 11 <= kPacketMost, "sixteen cars with their health in one packet: " + std::to_string(data.size()));
    check(decode_snapshot(data, centers, 16, back), "a snapshot");
    check(back.tick == shot.tick && back.go == shot.go && back.heard == 65535 && std::abs(back.heard_ago - 0.012) < 1e-9 && back.finished && !back.flagged, "its head");
    check(back.hill.winner == 1 && back.hill.second == -1 && back.hill.cars[1].holding && std::abs(back.cars[1].hold - 0.5) < 0.01 && back.cars[1].aboard && back.cars[1].resets == 4 && back.cars[1].repairs == 5, "the round");
    check((back.bodies[1].state.pose.origin - body.state.pose.origin).length() < 0.01 && (back.bodies[1].state.pose.back - body.state.pose.back).length() < 0.01, "a pose");
    check(std::abs(back.bodies[1].input.steer + 0.5) < 0.01 && back.bodies[1].input.throttle == 1.0 && back.health[2][3] == 77, "pedals and health");
    shot.health.clear();
    shot.race.assign(16, {123.5, 61.25, 20.5, 3, true, false});
    data = encode_snapshot(shot);
    check(data.size() + 11 <= kPacketMost && decode_snapshot(data, centers, 16, back) && back.race[7].laps == 3 && back.race[7].home && back.race[7].time == 61.25, "with a race: " + std::to_string(data.size()));
    check(!decode_snapshot(data, centers, 15, back), "for another number of cars");
    shot.race.clear();
    shot.derby.assign(16, {12.5, 80.25, 7, 0, false});
    shot.derby[3] = {60.0, 61.0, 300, 2, true};
    shot.derby_time = 81.5;
    data = encode_snapshot(shot);
    check(data.size() + 11 <= kPacketMost && decode_snapshot(data, centers, 16, back) && back.race.empty() && back.derby.size() == 16 && back.derby_time == 81.5, "with a derby: " + std::to_string(data.size()));
    check(back.derby[3].hits == 300 && back.derby[3].went == 2 && back.derby[3].idle && back.derby[4].since_hit == 12.5 && back.derby[4].lasted == 80.25 && back.derby[4].went == 0, "who's out of it");
    shot.derby[3].went = 17;
    check(!decode_snapshot(encode_snapshot(shot), centers, 16, back), "the seventeenth of sixteen");

    std::vector<KnockNews> knocks(100), read;
    for (std::size_t i = 0; i < knocks.size(); ++i) {
        knocks[i].car = static_cast<int>(i % 17);
        knocks[i].impact = {{1.0, 0.25, -2.5}, Vec3{1.0, 0.0, 1.0}.normalized(), 100.0 * static_cast<double>(i), 12.5};
        knocks[i].health[4] = 55;
    }
    for (const Bytes& each : encode_knocks(9, knocks)) {
        check(each.size() + 1 <= kMessageMost && decode_knocks(each, 9, 16, read), "knocks");
        check(!decode_knocks(each, 8, 16, read), "of another round");
    }
    check(read.size() == 100 && std::abs(read[50].impact.impulse - 5000.0) < 10.0 && (read[3].impact.push - knocks[3].impact.push).length() < 0.02 && read[9].health[4] == 55, "all of them, as they were");
}

void test_clock() {
    // The host stutters: it drops half a second of ticks. The clock must follow.
    SnapshotClock clock;
    double worst = 0.0, last = 0.0, uneven = 0.0;
    for (int step = 0; step < 120 * 20; ++step) {
        const double now = step / 120.0 + 100.0;
        const double host = step < 1200 ? step : std::max(1200, step - 60);
        if (step % 4 == 0 && share() > 0.05) {
            clock.add(static_cast<std::uint32_t>(std::max(host - 5.0, 0.0)), now + share() * 0.004);
        }
        if (clock.ready()) {
            const double at = clock.advance(now);
            if (step > 500 && (step < 1200 || step > 1800)) {
                worst = std::max(worst, std::abs(at - (host - 5.0)));
                uneven = std::max(uneven, std::abs(at - last - 1.0));
            }
            last = at;
        }
    }
    check(worst < 2.0, "the clock keeps time: " + std::to_string(worst) + " ticks off");
    check(uneven <= 0.2501, "evenly: " + std::to_string(uneven));
    RoundTrip trip;
    for (int i = 0; i < 400; ++i) {
        trip.sent(static_cast<std::uint16_t>(65400 + i), i * 0.016 + 1.0);
        if (i >= 10) {
            trip.heard(static_cast<std::uint16_t>(65400 + i - 10), 0.03, i * 0.016 + 1.0);
        }
    }
    check(std::abs(trip.seconds() - 0.13) < 0.005, "there and back: " + std::to_string(trip.seconds()));
}

// One host with a bot and two guests on the oval, everybody on their own PC.
struct Drive {
    double lag, jitter, loss;
    double own_mean = 0.0, own_worst = 0.0, settled = 0.0, others_mean = 0.0;
    double others_apart = 0.0;
    int jumps = 0;
    double driven = 0.0;
    double slowest = 1e9;
};

void drive(Drive& what) {
    const OvalTrack oval = OvalTrack();
    constexpr int kCars = 4;
    Net net;
    net.road.lag = what.lag;
    net.road.jitter = what.jitter;
    net.road.loss = what.loss;
    net.join("A");
    net.join("B");
    net.run(3.0);
    RoundConfig setup = round_for(net.host, kCars - 3, false);
    const RoundConfig round = net.host.start(setup);
    net.run(1.0);
    for (auto& each : net.guests) {
        check(each->take_start().has_value(), "the round reaches a guest");
        each->ready(round.number);
    }
    net.run(1.0);
    std::vector<Vec3> centers;
    const auto line_up = [&](std::vector<TestCar>& cars) {
        for (int i = 0; i < kCars; ++i) {
            cars.emplace_back(static_cast<BodyStyle>(round.cars[static_cast<std::size_t>(i)].style), 0);
            cars.back().on_track(oval);
            Pose at = oval.pose_at(20.0 + i * 12.0, -2.16);
            at.origin += at.up * 0.72;
            cars.back().place(at);
        }
    };
    std::vector<TestCar> hosts;
    line_up(hosts);
    for (const TestCar& each : hosts) {
        centers.push_back(each.setup.center_of_mass);
    }
    std::vector<LineDriver> bots(kCars);
    std::vector<InputNews> heard(kCars);
    std::vector<double> heard_at(kCars, -1.0);
    struct Guest {
        int me = 0;
        TestCar car;
        GuestView view;
        LineDriver driver;
        RoundTrip trip;
        std::uint16_t number = 65500;  // starts over soon
        InputNews last;
        std::vector<std::pair<double, std::vector<Vec3>>> saw;
        GuestView::Errors before;  // what came of the kick
    };
    std::vector<Guest> guests;
    for (int g = 0; g < 2; ++g) {
        std::vector<TestCar> all;
        line_up(all);
        const int me = round.car_of(net.guests[static_cast<std::size_t>(g)]->id());
        guests.push_back({me, all[static_cast<std::size_t>(me)], GuestView(me, kCars, centers), {}, {}, 65500, {}, {}, {}});
    }
    const double dt = 1.0 / 120.0;
    std::uint32_t tick = 0;
    constexpr std::uint32_t kGo = 240;
    bool upright = true;
    std::map<std::uint32_t, std::vector<Vec3>> truth;
    for (int frame = 0; frame < 60 * 45; ++frame) {
        net.step();
        for (const HostSession::Input& each : net.host.take_inputs()) {
            InputNews news;
            const int car = round.car_of(each.player);
            if (decode_input(each.data, news) && news.round == round.number && (heard_at[static_cast<std::size_t>(car)] < 0.0 || newer(news.number, heard[static_cast<std::size_t>(car)].number))) {
                heard[static_cast<std::size_t>(car)] = news;
                heard_at[static_cast<std::size_t>(car)] = net.now;
            }
        }
        for (int s = 0; s < 2; ++s) {
            std::vector<Vec3> now;
            for (const TestCar& each : hosts) {
                now.push_back(each.body.center_of_mass);
            }
            truth[tick] = now;
            if (tick % kTicksPerSnapshot == 0) {
                for (const Guest& g : guests) {
                    Snapshot shot;
                    shot.round = round.number;
                    shot.tick = tick;
                    shot.go = kGo;
                    shot.heard = heard[static_cast<std::size_t>(g.me)].number;
                    shot.heard_ago = net.now - heard_at[static_cast<std::size_t>(g.me)];
                    shot.cars.resize(kCars);
                    for (int i = 0; i < kCars; ++i) {
                        shot.bodies.push_back({hosts[static_cast<std::size_t>(i)].body, {}});
                    }
                    net.host.show(round.cars[static_cast<std::size_t>(g.me)].player, encode_snapshot(shot), net.now);
                }
            }
            for (int i = 0; i < kCars; ++i) {
                TestCar& car = hosts[static_cast<std::size_t>(i)];
                const bool ours = round.cars[static_cast<std::size_t>(i)].player <= 0;
                dh::vehicle::DriverInput keys;
                if (tick < kGo) {
                    keys.handbrake = true;
                } else {
                    keys = ours ? bots[static_cast<std::size_t>(i)].update(oval, car.chassis, car.body) : heard[static_cast<std::size_t>(i)].input;
                }
                car.tick(keys, dt);
            }
            ++tick;
        }
        for (std::size_t g = 0; g < guests.size(); ++g) {
            Guest& it = guests[g];
            GuestSession& session = *net.guests[g];
            for (const Bytes& data : session.take_snapshots()) {
                Snapshot shot;
                if (decode_snapshot(data, centers, kCars, shot) && shot.round == round.number) {
                    it.trip.heard(shot.heard, shot.heard_ago, net.now);
                    it.view.heard(std::move(shot), net.now, it.trip.seconds());
                }
            }
            // Its frames aren't the host's: now one step, now three.
            const int steps = g == 0 ? 2 : frame % 2 == 0 ? 1 : 3;
            for (int s = 0; s < steps; ++s) {
                const Vec3 mine = it.car.body.center_of_mass;
                it.view.step(it.car.body, net.now);
                if (it.view.fix().any) {
                    it.car.body = it.view.fix().to;
                }
                const bool go = it.view.ready() && it.view.present() >= it.view.newest().go;
                it.last.input = {};
                it.last.input.handbrake = !go;
                if (go) {
                    it.last.input = it.driver.update(oval, it.car.chassis, it.car.body);
                }
                it.car.tick(it.last.input, dt);
                if (frame > 600 && it.view.ready()) {
                    std::vector<Vec3> all;
                    for (int i = 0; i < kCars; ++i) {
                        all.push_back(i == it.me ? it.view.fix().any ? it.view.fix().to.center_of_mass : mine : it.view.shown(i).state.center_of_mass);
                    }
                    it.saw.emplace_back(it.view.present(), all);
                }
                upright = upright && (it.car.body.pose.up.y > 0.5 || frame < 10);
            }
            if (frame == 60 * 12) {
                it.view.own = it.view.others = {};
                it.view.jumps = 0;
            }
            if (frame == 60 * 20) {
                // Something throws it up. It should come down and stay down.
                it.car.body.linear_velocity.y += 3.5;
                it.car.body.angular_velocity += it.car.body.pose.back * 1.0;
            }
            if (frame == 60 * 26) {
                it.before = it.view.own;
            }
            it.last.round = round.number;
            it.last.number = ++it.number;
            it.trip.sent(it.number, net.now);
            session.steer(encode_input(it.last), net.now);
            if (frame > 60 * 12) {
                what.slowest = std::min(what.slowest, it.car.body.linear_velocity.length());
            }
        }
    }
    check(upright, "a guest's car stays on its wheels");
    double mine_apart = 0.0;
    for (const Guest& it : guests) {
        for (const auto& [when, where] : it.saw) {
            const auto from = static_cast<std::uint32_t>(when);
            if (truth.count(from) == 0 || truth.count(from + 1) == 0) {
                continue;
            }
            for (std::size_t i = 0; i < where.size(); ++i) {
                const Vec3 really = truth[from][i] + (truth[from + 1][i] - truth[from][i]) * (when - from);
                double& worst = static_cast<int>(i) == it.me ? mine_apart : what.others_apart;
                worst = std::max(worst, (where[i] - really).length());
            }
        }
    }
    check(mine_apart < 1.0, "everybody's own car is where the host has it: " + std::to_string(mine_apart));
    for (const Guest& it : guests) {
        what.own_mean += it.view.own.mean() / 2.0;
        what.own_worst = std::max(what.own_worst, it.view.own.worst);
        what.settled += (it.view.own.sum - it.before.sum) / std::max(it.view.own.count - it.before.count, 1) / 2.0;
        what.others_mean += it.view.others.mean() / 2.0;
        what.jumps += it.view.jumps;
        check(it.view.own.count > 700, "corrected often enough: " + std::to_string(it.view.own.count));
    }
    std::printf("%3.0f ms each way + up to %2.0f, %.0f%% lost: own car off by %.3f m, at worst %.2f, %.3f once a kick is over; others by %.3f m, at worst %.2f from where the host had them; %d jumps; slowest %.1f m/s\n",
                what.lag * 1000.0, what.jitter * 1000.0, what.loss * 100.0, what.own_mean, what.own_worst, what.settled, what.others_mean, what.others_apart, what.jumps, what.slowest);
}

// The trailer goes round and we're on it.
void test_riding() {
    const std::vector<Vec3> centers(3, Vec3{0.0, -0.2, 0.0});  // us, the truck, the trailer
    GuestView view(0, 1, centers);
    BodyState mine;
    double now = 0.0;
    const auto at = [&](double tick, double behind) {
        BodyNow body;
        const double angle = tick / 120.0 * 0.3 - behind;
        const Quat turn = Quat::about({0.0, angle, 0.0});
        body.state.pose = pose_from({}, turn);
        body.state.pose.origin = body.state.pose.right * 40.0;
        body.state.center_of_mass = body.state.pose.to_world(centers[0]);
        body.state.linear_velocity = body.state.pose.back * -12.0;
        body.state.angular_velocity = {0.0, 0.3, 0.0};
        return body;
    };
    mine = at(0, 0.3).state;
    int rode = 0, fixes = 0;
    double wander = 0.0, off = 0.0;
    Vec3 handed;
    for (int tick = 0; tick < 1200; ++tick) {
        now += 1.0 / 120.0;
        if (tick % 4 == 0) {
            Snapshot shot;
            shot.tick = static_cast<std::uint32_t>(tick);
            shot.cars.resize(1);
            shot.cars[0].aboard = tick >= 300 && tick < 900;
            shot.bodies = {at(tick, 0.3), at(tick, 0.0), at(tick, 0.3)};
            view.heard(shot, now + 0.03, 0.08);
        }
        view.step(mine, now);
        if (view.fix().any) {
            mine = view.fix().to;
            ++fixes;
        }
        if (view.riding()) {
            ++rode;
            mine = view.shown(0).state;
            if (rode > 60) {
                wander = std::max(wander, (view.shown(0).state.center_of_mass - view.shown(2).state.center_of_mass).length());
            }
        } else {
            mine = at(view.present() + 1.0, 0.3).state;  // drives by itself, perfectly
            off = std::max(off, view.fix().any && tick > 60 ? (view.fix().to.center_of_mass - at(view.present(), 0.3).state.center_of_mass).length() : 0.0);
        }
    }
    check(rode > 590 && rode < 625, "rides while the host says so: " + std::to_string(rode));
    check(wander < 0.01, "sits still on the deck: " + std::to_string(wander));
    check(off < 0.05 && view.jumps == 0, "gets off gently: " + std::to_string(off));
    check(view.others.mean() < 0.02, "the rig is where it should be: " + std::to_string(view.others.mean()));
}

void test_told() {
    // What a guest is told is how it is.
    HillRound hill;
    HillNews news;
    news.finished = true;
    news.winner = 1;
    news.cars = {{0.25, true, false}, {1.0, true, true}};
    hill.tell(news);
    check(hill.finished() && hill.winner() == 1 && hill.second() == -1 && hill.hold(0) == 0.25 && hill.lapped(1) && !hill.lapped(5) && hill.hold(-1) == 0.0, "the hill");
    RaceRound race;
    race.start(2, 3, 300.0);
    race.tell({{310.0, 21.0, 0.0, 1, false, false}, {650.0, 41.0, 20.0, 2, false, false}});
    race.tell(true, false);
    check(race.flagged() && race.standings().front().car == 1 && race.standings().front().laps == 2, "a race");
    race.tell({{1.0, 1.0, 0.0, 1, false, false}});
    check(race.standings().size() == 2, "of other cars");
    DerbyRound derby;
    derby.start(3);
    derby.tell(70.0, {{5.0, 70.0, 9, 0, false}, {60.0, 60.0, 0, 1, true}, {45.0, 70.0, 2, 0, false}});
    check(derby.running() == 2 && !derby.finished() && derby.out(1) && derby.warned(2) && !derby.warned(0) && derby.time() == 70.0, "a derby");
    derby.tell(75.0, {{5.0, 75.0, 9, 0, false}, {60.0, 60.0, 0, 1, true}, {45.0, 75.0, 2, 2, false}});
    derby.tell(true);
    check(derby.finished() && derby.winner() == 0 && derby.second() == 2, "who won it");

    const CarSetup setup = car_setup(BodyStyle::Sedan);
    Wreck host(setup, BodyStyle::Sedan, 9), guest(setup, BodyStyle::Sedan, 9);
    guest.follow();
    int host_lost = 0, guest_lost = 0;
    for (int frame = 0; frame < 600; ++frame) {
        if (frame % 40 == 10 && frame < 500) {
            host.touch(1, {0.3, 0.1, frame % 80 == 10 ? -2.6 : 2.6}, {0.0, 0.0, frame % 80 == 10 ? 1.0 : -1.0}, 16000.0);
            guest.touch(1, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, 90000.0);
        }
        host.step(1.0 / 60.0, {}, {0.0, 0.0, -8.0}, 8.0, -0.7);
        for (const Impact& impact : host.impacts()) {
            guest.tell(impact);
            guest.tell(host.all_health());
        }
        if (frame % 20 == 0) {
            guest.tell(host.all_health());
        }
        guest.step(1.0 / 60.0, {}, {0.0, 0.0, -8.0}, 8.0, -0.7);
        host_lost += static_cast<int>(host.broken_off().size());
        guest_lost += static_cast<int>(guest.broken_off().size());
    }
    check(host_lost > 2 && guest_lost == host_lost && host.alive() == guest.alive(), "the same wreck: " + std::to_string(host_lost) + " pieces, " + std::to_string(guest_lost));
    guest.repair();
    check(guest.all_health()[0] == 100, "repaired");
}

void test_people() {
    int smoking = 0;
    for (int i = 0; i < kPeople; ++i) {
        const Person& who = person(i);
        smoking += who.smokes != Smokes::Nothing ? 1 : 0;
        check(who.neck.y > 0.45 && who.neck.y < 0.7 && who.top < 0.95, std::string(who.name) + " fits a car");
        check((who.ember.length() > 0.1) == (who.smokes != Smokes::Nothing) && who.ember.z <= 0.0, std::string(who.name) + "'s smoke is ahead of the face");
    }
    check(smoking >= 5 && smoking < kPeople, "some smoke, some don't");
    check(truck_driver({3, 5}) != 3 && truck_driver({truck_driver({})}) != truck_driver({}), "the truck's driver is nobody's double");
    for (std::uint32_t seed = 1; seed < 200; ++seed) {
        const std::vector<int> players{4, 2}, bots = crowd(15, players, 0, seed);
        std::array<int, kPeople> seen{};
        for (const int each : bots) {
            ++seen[static_cast<std::size_t>(each)];
        }
        const std::vector<int> few = crowd(8, players, 0, seed);
        std::vector<int> once = few;
        std::sort(once.begin(), once.end());
        check(bots.size() == 15 && seen[0] == 0 && *std::max_element(seen.begin(), seen.end()) <= 2, "a crowd");
        check(std::unique(once.begin(), once.end()) == once.end() && std::count(few.begin(), few.end(), 4) + std::count(few.begin(), few.end(), 2) == 0, "nobody twice");
        check(few == crowd(8, players, 0, seed), "the same from the same seed");
    }
    check(crowd(8, {}, -1, 5) != crowd(8, {}, -1, 6) && crowd(0, {}, -1, 5).empty(), "another seed, another crowd");

    const auto after = [](const Vec3& pull, double steer, double seconds, double frame) {
        HeadSway head;
        for (double t = 0.0; t < seconds; t += frame) {
            head.step(frame, pull, steer);
        }
        return head;
    };
    // Up from the neck, and ahead.
    const Vec3 brakes = after({0.0, 0.0, 9.0}, 0.0, 2.0, 0.01).pose().up, right = after({8.0, 0.0, 0.0}, 0.0, 2.0, 0.01).pose().up;
    check(brakes.z < -0.1 && right.x < -0.1, "braking throws it forwards, a right-hander to the left");
    check((-after({}, 1.0, 2.0, 0.01).pose().back).x > 0.3, "it looks into the bend");
    const HeadSway hit = after({0.0, 0.0, 400.0}, 1.0, 0.1, 0.008), slow = after({300.0, 50.0, 400.0}, -1.0, 5.0, 0.25);
    check(std::abs(hit.nod()) > 0.25 && std::abs(slow.nod()) <= 0.56 && std::abs(slow.tilt()) <= 0.46 && std::abs(slow.yaw()) <= 0.61, "no neck breaks");

    Salute arm;
    check(arm.arm() == 0, "no hands on the wheel to begin with");
    int before = 0;
    for (double t = 0.0; t < 0.5; t += 0.01) {
        arm.step(0.01, t < 0.05);  // a short honk
        check(arm.arm() >= before && arm.arm() <= before + 1, "the arm jumps");
        before = arm.arm();
    }
    check(arm.lean() > 0.15 && arm.lean() < 0.3, "nobody leans out of the window");
    check(arm.arm() == Salute::kArms - 1, "a short honk is over before anybody sees the arm");
    for (double t = 0.0; t < 2.0; t += 0.01) {
        arm.step(0.01, false);
    }
    check(arm.arm() == 0 && arm.lean() == 0.0, "the arm stays out");
    for (int style = 0; style < static_cast<int>(BodyStyle::Count); ++style) {
        const Seat seat = seat_of(static_cast<BodyStyle>(style));
        check(arm_goes_out(seat).x < seat.hips.x - 0.3 && arm_goes_out(seat).y > seat.hips.y + 0.5, "the arm goes out through the door");
    }
}

}  // namespace

int main() {
    test_people();
    test_words();
    test_link();
    test_session();
    test_mods();
    test_garbage();
    test_packing();
    test_clock();
    test_told();
    test_riding();
    Drive good{0.0, 0.0, 0.0}, fair{0.04, 0.01, 0.01}, poor{0.09, 0.04, 0.03};
    drive(good);
    drive(fair);
    drive(poor);
    check(good.own_mean < 0.02 && good.others_mean < 0.05 && good.jumps == 0, "on one network");
    check(fair.own_mean < 0.05 && fair.others_mean < 0.15 && fair.jumps == 0, "across the country");
    check(poor.own_mean < 0.15 && poor.others_mean < 0.5 && poor.jumps == 0, "on a bad line");
    check(good.settled < 0.02 && fair.settled < 0.05 && poor.settled < 0.05, "a kick is over once it's over");
    check(good.slowest > 8.0 && poor.slowest > 8.0, "nobody stands about");
    std::printf(failures == 0 ? "net: all good\n" : "net: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
