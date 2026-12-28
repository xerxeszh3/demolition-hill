// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/outfit.hpp"

#include <algorithm>

namespace dh::port {
namespace {

// Beside the messages of session.cpp.
enum Message : std::uint8_t { kPart = 200, kWant, kRecipe };

constexpr std::size_t kPartMost = kMessageMost - 2;  // what it is, and whether there's more
constexpr std::size_t kLongest = kMostRecipe + 1024;
constexpr double kPatience = 20.0;       // s without a sign of it
constexpr std::size_t kMostWaiting = 200;  // messages, before a question goes unanswered
constexpr std::size_t kMostRefused = 256;

ModKey& key_in(Outfit& outfit, std::size_t i) { return i == 0 ? outfit.car : i == 1 ? outfit.job : outfit.gear[i - 2]; }
constexpr std::size_t kKeys = 2 + static_cast<std::size_t>(kMounts);
static_assert(kKeys == 8, "a bit each");
ModKind kind_of(std::size_t i) { return i == 0 ? ModKind::Car : i == 1 ? ModKind::Paint : ModKind::Gear; }

}  // namespace

std::vector<ModRef> Outfit::mods() const {
    std::vector<ModRef> all;
    Outfit copy = *this;
    for (std::size_t i = 0; i < kKeys; ++i) {
        if (key_in(copy, i) != 0) {
            all.push_back({kind_of(i), key_in(copy, i)});
        }
    }
    return all;
}

Outfit outfit_of(int style, int job, const GearSet& gear, int number) {
    Outfit out;
    out.car = key_of(ModKind::Car, style);
    out.job = key_of(ModKind::Paint, job);
    for (std::size_t i = 0; i < out.gear.size(); ++i) {
        out.gear[i] = key_of(ModKind::Gear, gear[i]);
    }
    out.number = std::clamp(number, 1, kMostRacingNumber);
    return out;
}

int style_in(const Outfit& outfit, int otherwise) {
    const int its = find_mod(ModKind::Car, outfit.car);
    return its < 0 ? otherwise : its;
}

int job_in(const Outfit& outfit) { return find_mod(ModKind::Paint, outfit.job); }

GearSet gear_in(const Outfit& outfit) {
    GearSet out = kNoGear;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const int its = find_mod(ModKind::Gear, outfit.gear[i]);
        const Gear* const it = port::gear(its);
        out[i] = it != nullptr && it->mount == static_cast<Mount>(i) ? its : -1;
    }
    return out;
}

void write(Writer& w, const Outfit& outfit) {
    Outfit copy = outfit;
    unsigned bits = 0;
    for (std::size_t i = 0; i < kKeys; ++i) {
        bits |= key_in(copy, i) != 0 ? 1U << i : 0U;
    }
    w.u8(static_cast<std::uint8_t>(outfit.number));
    w.u8(static_cast<std::uint8_t>(bits));
    for (std::size_t i = 0; i < kKeys; ++i) {
        if (key_in(copy, i) != 0) {
            w.u64(key_in(copy, i));
        }
    }
}

bool read(Reader& in, Outfit& outfit) {
    std::uint8_t number = 0, bits = 0;
    if (!in.u8(number) || !in.u8(bits) || number < 1 || number > kMostRacingNumber) {
        return false;
    }
    outfit = {};
    outfit.number = number;
    for (std::size_t i = 0; i < kKeys; ++i) {
        if ((bits >> i & 1U) != 0 && (!in.u64(key_in(outfit, i)) || key_in(outfit, i) == 0)) {
            return false;
        }
    }
    return true;
}

bool Catalogue::has(const ModRef& it) const { return find_mod(it.kind, it.key) >= 0; }

bool Catalogue::find(const ModRef& it, std::string& id, std::string& text) const { return recipe_of(it.kind, find_mod(it.kind, it.key), id, text); }

bool Catalogue::take(const ModRef& it, const std::string& id, const std::string& text) {
    Troubles troubles;
    return room_for_theirs(it.kind) && admit(it.kind, id, text, troubles) >= 0;
}

Catalogue& Catalogue::ours() {
    static Catalogue all;
    return all;
}

Outfit Catalogue::known(const Outfit& of) const {
    Outfit out = of;
    for (std::size_t i = 0; i < kKeys; ++i) {
        ModKey& key = key_in(out, i);
        key = key != 0 && has({kind_of(i), key}) ? key : 0;
    }
    return out;
}

void Courier::send(Link& link, const Bytes& message) {
    if (message.size() <= kMessageMost) {
        link.send(message);
        return;
    }
    for (std::size_t from = 0; from < message.size(); from += kPartMost) {
        const std::size_t to = std::min(from + kPartMost, message.size());
        Bytes part{kPart, static_cast<std::uint8_t>(to < message.size() ? 1 : 0)};
        part.insert(part.end(), message.begin() + static_cast<std::ptrdiff_t>(from), message.begin() + static_cast<std::ptrdiff_t>(to));
        link.send(std::move(part));
    }
}

bool Courier::take(Link& link, Catalogue& here, const Bytes& message, double now, Bytes& whole) {
    whole = message;
    if (!message.empty() && message[0] == kPart) {
        if (message.size() < 3 || message[1] > 1) {
            return false;
        }
        asked_at_ = now;  // something's coming
        spoilt_ = spoilt_ || parts_.size() + message.size() > kLongest;
        if (!spoilt_) {
            parts_.insert(parts_.end(), message.begin() + 2, message.end());
        }
        if (message[1] == 1) {
            return false;
        }
        whole.clear();
        whole.swap(parts_);
        if (spoilt_) {
            spoilt_ = false;
            return false;
        }
        if (whole.empty() || whole[0] == kPart) {
            return false;
        }
    }
    if (whole.empty() || (whole[0] != kWant && whole[0] != kRecipe)) {
        return true;
    }
    Reader in(whole);
    std::uint8_t what = 0, kind = 0;
    ModRef it;
    if (!in.u8(what) || !in.u8(kind) || kind >= static_cast<int>(ModKind::Count) || !in.u64(it.key) || it.key == 0) {
        return false;
    }
    it.kind = static_cast<ModKind>(kind);
    std::string id, text;
    if (what == kWant) {
        if (link.waiting() < kMostWaiting) {
            const bool known = here.find(it, id, text);
            Writer w;
            w.u8(kRecipe);
            w.u8(kind);
            w.u64(it.key);
            w.text(known ? id : "");
            w.raw(known ? Bytes(text.begin(), text.end()) : Bytes());
            send(link, w.bytes());
        }
        return false;
    }
    Bytes letters;
    if (it == asked_ && in.text(id) && in.raw(letters, in.remaining())) {
        text.assign(letters.begin(), letters.end());
        // It has to be the very one that was asked for.
        if (letters.size() <= kMostRecipe && key_for(it.kind, id, text) == it.key && here.take(it, id, text)) {
            asked_ = {};
        } else {
            give_up();
        }
    }
    return false;
}

void Courier::want(Link& link, const Catalogue& here, const std::vector<ModRef>& all, double now) {
    if (asked_.key != 0) {
        if (now - asked_at_ <= kPatience) {
            return;
        }
        give_up();
    }
    const auto next = std::find_if(all.begin(), all.end(), [&](const ModRef& it) { return !here.has(it) && !refused(it); });
    if (next == all.end()) {
        return;
    }
    asked_ = *next;
    asked_at_ = now;
    Writer w;
    w.u8(kWant);
    w.u8(static_cast<std::uint8_t>(asked_.kind));
    w.u64(asked_.key);
    link.send(w.bytes());
}

bool Courier::settled(const Catalogue& here, const std::vector<ModRef>& all) const {
    return std::all_of(all.begin(), all.end(), [&](const ModRef& it) { return here.has(it) || refused(it); });
}

// Whoever has had so many that were no good gets no more questions.
bool Courier::refused(const ModRef& it) const { return refused_.size() >= kMostRefused || std::find(refused_.begin(), refused_.end(), it) != refused_.end(); }

void Courier::give_up() {
    refused_.push_back(asked_);
    asked_ = {};
}

}  // namespace dh::port
