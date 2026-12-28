// SPDX-License-Identifier: GPL-3.0-or-later
// What somebody's car is made of and wears, so that others can have it on their
// screens. It goes round as the keys of recipes; whoever doesn't know one asks
// for it, once, and reads it as carefully as a file of their own. What can't be
// had is left off, and the car is then the one of ours that it's made from.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "dh/port/gear.hpp"
#include "dh/port/link.hpp"
#include "dh/port/mods.hpp"

namespace dh::port {

constexpr int kMostRacingNumber = 99;

struct ModRef {
    ModKind kind = ModKind::Car;
    ModKey key = 0;
    bool operator==(const ModRef&) const = default;
};

struct Outfit {
    ModKey car = 0, job = 0;  // 0: one of ours, plain paint
    std::array<ModKey, kMounts> gear{};
    int number = 1;
    bool operator==(const Outfit&) const = default;
    std::vector<ModRef> mods() const;
};

// From the numbers things have here, and back to them.
Outfit outfit_of(int style, int job, const GearSet& gear, int number);
int style_in(const Outfit& outfit, int otherwise);
int job_in(const Outfit& outfit);
GearSet gear_in(const Outfit& outfit);

void write(Writer& w, const Outfit& outfit);
bool read(Reader& in, Outfit& outfit);

// What's known here. Ours is all that dh/port/mods.hpp has; tests have others.
class Catalogue {
public:
    virtual ~Catalogue() = default;
    virtual bool has(const ModRef& it) const;
    virtual bool find(const ModRef& it, std::string& id, std::string& text) const;
    virtual bool take(const ModRef& it, const std::string& id, const std::string& text);  // false: it's no good
    static Catalogue& ours();

    Outfit known(const Outfit& of) const;  // without what isn't
};

// One end of a connection, for what's too long for one message, and for recipes.
class Courier {
public:
    static void send(Link& link, const Bytes& message);
    // Everything that arrives. True with a whole message for somebody else;
    // parts of one, questions for recipes and the answers stay in here.
    bool take(Link& link, Catalogue& here, const Bytes& message, double now, Bytes& whole);
    // Every frame: asks for the first of them that isn't known here, one at a time.
    void want(Link& link, const Catalogue& here, const std::vector<ModRef>& all, double now);
    // Each is known, or can't be had.
    bool settled(const Catalogue& here, const std::vector<ModRef>& all) const;

private:
    bool refused(const ModRef& it) const;
    void give_up();
    Bytes parts_;
    bool spoilt_ = false;  // the one that's coming is too long
    ModRef asked_;         // key 0: nothing
    double asked_at_ = 0.0;
    std::vector<ModRef> refused_;
};

}  // namespace dh::port
