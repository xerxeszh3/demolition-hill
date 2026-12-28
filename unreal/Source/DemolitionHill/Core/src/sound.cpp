// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/sound.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "dh/port/mods.hpp"

namespace dh::port {

namespace {

// --- One car (car_audio.gd) ---
constexpr double kKnock = 1200.0;  // N s
constexpr double kCrash = 3500.0;
constexpr double kWreck = 9000.0;
constexpr double kBiggest = 22000.0;
constexpr std::size_t kShotsPerCar = 6;
// A hit this soon after another, and no harder, is the same contact.
constexpr double kRubSeconds = 0.3;
constexpr double kOwnEngineDb = 3.0;
constexpr double kPackRankDb[] = {0.0, -3.0, -8.0, -14.0};
constexpr double kRankSeconds = 0.2;
// So many of the pack run as GasEngines, besides your own.
constexpr std::size_t kCloseEngines = 2;
constexpr double kCloseMetres = 40.0;
constexpr double kSilent = -50.0;  // dB
constexpr double kSoundSpeed = 343.0;
// A GasEngine evens out its own level, so how far down the foot is has to be
// put back: this much less with it off, once it's well above idle.
constexpr double kNoLoadDb = -7.0;
constexpr double kLoadFrom = 900.0, kLoadFull = 2200.0;  // rpm
constexpr double kLeastOpen = 0.2;  // it takes a pedal below this for a closed one
constexpr double kShiftLoad = 0.35;  // an automatic keeps its foot down
// A hurt engine cuts out for a moment, the more often the worse it is.
constexpr double kStumblesBelow = 0.6;  // health
constexpr double kSeldom = 3.0, kOften = 0.6;  // s between them
constexpr double kStumbleThrottle = 0.05, kStumbleRevs = 0.93;

struct LoopKind {
    const char* clip;
    Reach reach;
};
// In the order of Car's loops.
const LoopKind kLoops[] = {{"roll_dirt", {6.0, 80.0}}, {"slide_dirt", {8.0, 110.0}}, {"gravel_spray", {6.0, 80.0}},
                           {"squeal", {8.0, 100.0}},   {"roll_steel", {7.0, 90.0}},  {"scrape_metal", {9.0, 120.0}},
                           {kRain, {5.0, 90.0}}};
constexpr Reach kEngineReach{9.0, 200.0};
constexpr Reach kImpactReach{10.0, 260.0};

struct Span {
    double low, high;
};
struct Exhaust {
    int cylinders;
    Span muffler, rasp, pipe, bright, body, lope, clatter, gearing;
};
// EngineVoice is what's left of these from afar.
constexpr Exhaust kStockV8{8, {700, 900}, {0.1, 0.2}, {2.7, 3.1}, {4000, 5000}, {110, 135}, {0.1, 0.25}, {0.1, 0.3}, {0.9, 1.0}};
constexpr Exhaust kOpenHeaderV8{8, {2000, 2500}, {0.55, 0.75}, {1.5, 1.9}, {7000, 8000}, {85, 105}, {0.6, 0.9}, {0.1, 0.3}, {0.95, 1.08}};
constexpr Exhaust kCammedV8{8, {1250, 1550}, {0.4, 0.6}, {2.1, 2.5}, {6000, 7000}, {140, 165}, {0.85, 1.0}, {0.1, 0.3}, {0.92, 1.0}};
constexpr Exhaust kGlasspackV8{8, {1000, 1200}, {0.25, 0.45}, {3.4, 3.8}, {5000, 6000}, {220, 265}, {0.25, 0.45}, {0.05, 0.15}, {1.05, 1.15}};
constexpr Exhaust kStraightSix{6, {900, 1100}, {0.15, 0.35}, {3.0, 3.4}, {4500, 5500}, {185, 215}, {0.0, 0.2}, {0.25, 0.45}, {1.02, 1.15}};
constexpr Exhaust kHoledSix{6, {1800, 2200}, {0.5, 0.7}, {2.0, 2.4}, {6500, 7500}, {290, 330}, {0.3, 0.5}, {0.3, 0.5}, {0.88, 1.0}};
constexpr Exhaust kBuzzyFour{4, {1600, 2000}, {0.5, 0.7}, {1.4, 1.7}, {7500, 8500}, {310, 350}, {0.05, 0.25}, {0.2, 0.4}, {1.08, 1.18}};
constexpr Exhaust kWornFour{4, {900, 1100}, {0.2, 0.4}, {1.9, 2.3}, {5000, 6000}, {240, 280}, {0.4, 0.6}, {0.7, 0.9}, {1.0, 1.12}};

// The same engines with everything in them, for close up.
GasSpec stock_v8() {
    GasSpec out;
    out.litres = 5.7;
    out.exhaust_opens = 122.0, out.exhaust_shuts = 378.0, out.intake_opens = 342.0, out.intake_shuts = 594.0;
    out.headers = {0.38, 0.52, 0.34, 0.60, 0.46, 0.40, 0.64, 0.42};  // cast manifolds
    out.header_bore = 0.042;
    out.exhaust = {{1.5, 0.057, 5500, 0.96}, {0.55, 0.170, 2300, 0.92}, {1.3, 0.054, 6000, 0.96}};
    out.crossover = 0.5, out.steep = 0.75, out.crackle = 0.15;
    out.trim = {0.00104, 0.0127, 0.867};
    return out;
}
GasSpec open_header_v8() {
    GasSpec out;
    out.litres = 5.9, out.inertia = 0.34;
    out.exhaust_opens = 110.0, out.exhaust_shuts = 392.0, out.intake_opens = 328.0, out.intake_shuts = 604.0;
    out.burn_varies = 0.09;
    out.headers = {0.75, 0.80, 0.70, 0.85, 0.78, 0.72, 0.88, 0.76};
    out.header_bore = 0.048;
    out.exhaust = {{0.40, 0.085, 12000, 0.99}, {0.30, 0.085, 12000, 0.99}};
    out.steep = 1.25, out.hiss = 1.3, out.crackle = 0.55;
    out.trim = {0.000649, 0.0104, 0.794};
    return out;
}
GasSpec cammed_v8() {
    GasSpec out;
    out.litres = 6.6;
    out.exhaust_opens = 110.0, out.exhaust_shuts = 394.0, out.intake_opens = 326.0, out.intake_shuts = 606.0;
    out.burn_varies = 0.08;
    out.exhaust = {{1.1, 0.070, 8000, 0.97}, {0.45, 0.140, 3000, 0.93}, {0.35, 0.068, 8000, 0.97}};
    out.crossover = 0.3, out.crackle = 0.4, out.idle_level = 0.75;
    out.trim = {0.000498, 0.0109, 0.888};
    return out;
}
GasSpec glasspack_v8() {
    GasSpec out;
    out.litres = 5.0;
    out.headers = {0.40, 0.55, 0.36, 0.62, 0.48, 0.42, 0.66, 0.44};
    out.header_bore = 0.044;
    out.exhaust = {{1.5, 0.060, 8000, 0.97}, {0.70, 0.085, 4000, 0.95}, {1.3, 0.060, 8000, 0.97}};
    out.crackle = 0.5;
    out.trim = {0.000404, 0.00858, 0.624};
    return out;
}
GasSpec straight_six() {
    GasSpec out;
    out.cylinders = 6, out.litres = 4.1, out.bore_stroke = 1.0, out.inertia = 0.30;
    out.exhaust_opens = 122.0, out.exhaust_shuts = 378.0, out.intake_opens = 342.0, out.intake_shuts = 592.0;
    out.headers = {0.45, 0.36, 0.42, 0.40, 0.48, 0.38};
    out.header_bore = 0.040;
    out.exhaust = {{1.6, 0.055, 5500, 0.96}, {0.50, 0.160, 2500, 0.92}, {1.3, 0.050, 6000, 0.96}};
    out.steep = 0.8, out.crackle = 0.15, out.clatter = 0.24;
    out.trim = {0.00092, 0.0100, 0.736};
    return out;
}
GasSpec holed_six() {
    GasSpec out = straight_six();
    out.burn_varies = 0.08;
    out.exhaust = {{1.2, 0.055, 8000, 0.97}, {0.30, 0.090, 7000, 0.97}, {0.20, 0.055, 10000, 0.98}};
    out.steep = 1.15, out.hiss = 1.4, out.crackle = 0.5;
    out.trim = {0.000301, 0.0107, 0.944};
    return out;
}
GasSpec buzzy_four() {
    GasSpec out;
    out.cylinders = 4, out.litres = 1.8, out.bore_stroke = 1.05, out.compression = 9.5, out.idle = 800.0, out.inertia = 0.12;
    out.exhaust_opens = 122.0, out.exhaust_shuts = 380.0, out.intake_opens = 342.0, out.intake_shuts = 598.0;
    out.headers = {0.60, 0.64, 0.62, 0.66};
    out.header_bore = 0.038;
    out.exhaust = {{1.4, 0.048, 9000, 0.97}, {0.30, 0.100, 6000, 0.95}, {0.25, 0.048, 10000, 0.98}};
    out.steep = 1.15, out.crackle = 0.4, out.intake_level = 0.45, out.idle_level = 0.7;
    out.trim = {0.000843, 0.00871, 0.567};
    return out;
}
GasSpec worn_four() {
    GasSpec out;
    out.cylinders = 4, out.litres = 2.2, out.bore_stroke = 0.95, out.idle = 750.0, out.inertia = 0.15;
    out.exhaust_opens = 122.0, out.exhaust_shuts = 378.0, out.intake_opens = 342.0, out.intake_shuts = 592.0;
    out.burn_varies = 0.10;
    out.headers = {0.34, 0.42, 0.38, 0.46};
    out.header_bore = 0.038;
    out.exhaust = {{1.6, 0.046, 5500, 0.96}, {0.40, 0.150, 2600, 0.92}, {1.1, 0.045, 6000, 0.96}};
    out.steep = 0.85, out.crackle = 0.25, out.clatter = 0.42, out.idle_level = 0.55;
    out.trim = {0.00216, 0.00951, 1.02};
    return out;
}
GasSpec truck_diesel() {
    GasSpec out;
    out.diesel = true;
    out.litres = 7.3, out.bore_stroke = 0.98, out.compression = 18.0, out.idle = 600.0, out.redline = 4000.0, out.inertia = 0.9;
    out.exhaust_opens = 126.0, out.exhaust_shuts = 372.0, out.intake_opens = 348.0, out.intake_shuts = 580.0;
    out.headers = {0.36, 0.46, 0.33, 0.52, 0.42, 0.38, 0.56, 0.40};
    out.header_bore = 0.046;
    out.exhaust = {{1.6, 0.076, 4500, 0.96}, {0.70, 0.200, 2200, 0.93}, {1.6, 0.080, 5000, 0.97}};
    out.crossover = 0.6, out.steep = 0.8;
    out.boost = 1.0, out.spool = 1.4, out.whistle = 1.3;
    out.clatter = 0.55;
    out.block = {620.0, 1450.0, 2700.0};
    out.trim = {0.00067, 0.0137, 0.127};
    return out;
}

struct Choice {
    Exhaust far;
    GasSpec (*near)();
};
std::vector<Choice> engines_for(BodyStyle style) {
    if (const ModCar* mod = mod_car(static_cast<int>(style)); mod != nullptr && mod->engine >= 0) {
        // In the order of what a recipe can ask for (mods.cpp).
        const Choice all[kModEngines] = {{kBuzzyFour, buzzy_four}, {kWornFour, worn_four}, {kStraightSix, straight_six}, {kHoledSix, holed_six},
                                         {kStockV8, stock_v8}, {kGlasspackV8, glasspack_v8}, {kCammedV8, cammed_v8}, {kOpenHeaderV8, open_header_v8}};
        return {all[mod->engine]};
    }
    switch (built_on(style)) {
        case BodyStyle::Hatch: return {{kBuzzyFour, buzzy_four}, {kWornFour, worn_four}};
        case BodyStyle::Muscle: return {{kOpenHeaderV8, open_header_v8}, {kCammedV8, cammed_v8}};
        case BodyStyle::Van: return {{kStraightSix, straight_six}, {kWornFour, worn_four}, {kStockV8, stock_v8}};
        default: return {{kStockV8, stock_v8}, {kGlasspackV8, glasspack_v8}, {kHoledSix, holed_six}, {kStraightSix, straight_six}, {kCammedV8, cammed_v8}};
    }
}

// Seeds next to each other should still give different cars.
Dice dice_for(std::uint32_t seed) {
    Dice dice{(seed * 2654435761u) | 1u};
    for (int i = 0; i < 4; ++i) {
        dice.roll(0.0, 1.0);
    }
    return dice;
}

// --- The crowd (crowd_audio.gd) ---
constexpr double kReactionGap = 2.5;  // s, so a pile-up isn't a wall of cheers
constexpr double kCalmSeconds = 9.0;
constexpr double kBigHit = 9000.0;
constexpr double kGaspAt = 0.15;  // a rider this far round gets a gasp, not a shrug
constexpr Reach kCrowdReach{22.0, 600.0, 12.0, 7000.0, -10.0};

// --- The desk (settings.gd) ---
constexpr double kBusTrim[kBusCount] = {0.0, -10.5, -8.0, -2.0, -6.0};

// Ids: loops first, then whatever goes off once.
constexpr std::uint32_t kCrowdIds = 1u << 16;
constexpr std::uint32_t kRainId = kCrowdIds - 1;
constexpr std::uint32_t kShotIds = 1u << 20;
constexpr std::uint32_t kHornIds = kRainId - 256;
constexpr Reach kHornReach{16.0, 280.0};
constexpr double kHornDb = 1.0;
constexpr int kPlainShot = -3, kItemShot = -4;  // instead of a car: in your ears, or out there
constexpr Reach kPlainReach{9.0, 200.0, 20.0, 12000.0, 0.0};
constexpr double kOutsideGain = 0.6, kOutsideTreble = 0.35;  // through the car's body and windows
constexpr double kOwnTreble = 0.7;
constexpr double kFromInside = 7.0;  // m; one's own car isn't louder for sitting in it
constexpr double kFlatHorn = 0.1;  // how far a battered car's sinks
constexpr Reach kRainReach{9.0, 200.0, -8.0, 9000.0, 0.0};  // all round, so as loud as it gets

double toward(double from, double to, double step) {
    return from < to ? std::min(from + step, to) : std::max(from - step, to);
}

bool soft_ground(int surface) {
    using vehicle::Surface;
    return surface < static_cast<int>(Surface::Concrete) || surface >= static_cast<int>(Surface::Snow);
}

}  // namespace

// --- Recordings ---------------------------------------------------------------

namespace {
struct Takes {
    const char* kind;
    int count;
};
constexpr Takes kTakes[] = {{"crash_heavy", 6}, {"crash_medium", 7}, {"crash_light", 6}, {"glass", 3}, {"debris", 3}, {"crowd_cheer", 4}, {"crowd_gasp", 2}};
}  // namespace

const std::vector<std::string>& SoundBank::names() {
    static const std::vector<std::string> all = [] {
        std::vector<std::string> out{"crowd_murmur", "crowd_excited", "horn"};
        for (const LoopKind& loop : kLoops) {
            if (loop.clip != kRain) {
                out.push_back(loop.clip);
            }
        }
        for (const Takes& each : kTakes) {
            for (int i = 1; i <= each.count; ++i) {
                out.push_back(std::string(each.kind) + "_" + std::to_string(i));
            }
        }
        return out;
    }();
    return all;
}

Horn horn_of(BodyStyle style) {
    switch (built_on(style)) {
        case BodyStyle::Hatch: return Horn::Meep;
        case BodyStyle::Muscle:
        case BodyStyle::Wagon: return Horn::Deep;
        default: return Horn::Pair;
    }
}

std::string horn_name(Horn which) { return "car_horn_" + std::to_string(static_cast<int>(which)); }

// A disc that buzzes against its housing: a lot of overtones, loudest where the
// trumpet rings. All pitches are whole numbers, so a second of it has no seam.
Clip horn_noise(Horn which) {
    struct Make {
        std::vector<int> notes;  // Hz
        double rings, width;     // Hz
    };
    const Make make = which == Horn::Meep ? Make{{466}, 2700.0, 1100.0} : which == Horn::Deep ? Make{{311, 392}, 2000.0, 900.0}
        : which == Horn::Truck ? Make{{156, 196, 233}, 950.0, 700.0} : Make{{349, 440}, 2300.0, 1000.0};
    Clip out;
    const auto length = static_cast<std::size_t>(out.rate);
    std::vector<double> raw(length);
    for (std::size_t note = 0; note < make.notes.size(); ++note) {
        for (int k = 1; k * make.notes[note] < 9000; ++k) {
            const double hz = k * make.notes[note], off = (hz - make.rings) / make.width;
            const double level = 0.22 / std::sqrt(static_cast<double>(k)) + 1.0 / (1.0 + off * off);
            // So the overtones don't all peak at once.
            const double phase = 1.7 * k * k + 2.1 * static_cast<double>(note);
            for (std::size_t i = 0; i < length; ++i) {
                raw[i] += level * std::sin(2.0 * kPi * std::fmod(hz * static_cast<double>(i) / out.rate, 1.0) + phase);
            }
        }
    }
    double most = 0.0;
    for (const double sample : raw) {
        most = std::max(most, std::abs(sample));
    }
    out.samples.resize(length);
    std::transform(raw.begin(), raw.end(), out.samples.begin(), [most](double sample) { return static_cast<float>(std::tanh(1.6 * sample / most) * 0.85); });
    return out;
}

Clip rain_noise() {
    constexpr double kSeconds = 5.0, kSeam = 0.4;
    Clip out;
    const auto length = static_cast<std::size_t>(kSeconds * out.rate), seam = static_cast<std::size_t>(kSeam * out.rate);
    std::vector<double> raw(length + seam);
    std::uint32_t state = 2463534242u;
    const auto roll = [&state] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<double>(state) / 4294967296.0;
    };
    // A steady hiss, from 500 Hz up and falling off from 5 kHz...
    double low = 0.0, dull = 0.0;
    const double low_step = 1.0 - std::exp(-2.0 * kPi * 500.0 / out.rate), dull_step = 1.0 - std::exp(-2.0 * kPi * 5000.0 / out.rate);
    for (double& sample : raw) {
        const double noise = roll() * 2.0 - 1.0;
        low += (noise - low) * low_step;
        dull += (noise - low - dull) * dull_step;
        sample = dull * 0.42;
    }
    // ... and single drops that hit something close by.
    for (std::size_t at = 0; at < raw.size(); at += static_cast<std::size_t>((0.0008 + 0.0085 * roll()) * out.rate)) {
        const double pitch = 2.0 * kPi * (900.0 + 3400.0 * roll()) / out.rate, loud = 0.04 + 0.3 * std::pow(roll(), 5.0), fades = out.rate * (0.0012 + 0.003 * roll());
        for (std::size_t i = 0; i < 700 && at + i < raw.size(); ++i) {
            raw[at + i] += std::sin(pitch * static_cast<double>(i)) * loud * std::exp(-static_cast<double>(i) / fades);
        }
    }
    // What would come after the end fades into the beginning.
    out.samples.resize(length);
    for (std::size_t i = 0; i < length; ++i) {
        const double t = i < seam ? static_cast<double>(i) / static_cast<double>(seam) * 0.5 * kPi : 0.5 * kPi;
        out.samples[i] = static_cast<float>(raw[i] * std::sin(t) + (i < seam ? raw[length + i] * std::cos(t) : 0.0));
    }
    return out;
}

void SoundBank::add(const std::string& name, Clip clip) {
    clips_[name] = std::make_shared<const Clip>(std::move(clip));
}

std::shared_ptr<const Clip> SoundBank::find(const std::string& name) const {
    const auto found = clips_.find(name);
    return found == clips_.end() ? nullptr : found->second;
}

int SoundBank::takes(const std::string& kind) {
    for (const Takes& each : kTakes) {
        if (kind == each.kind) {
            return each.count;
        }
    }
    return 0;
}

std::shared_ptr<const Clip> SoundBank::take(const std::string& kind, int index) const {
    const int count = takes(kind);
    return count > 0 ? find(kind + "_" + std::to_string(((index % count) + count) % count + 1)) : find(kind);
}

// --- Engines --------------------------------------------------------------------

namespace {
// In the engine's own revs, which are `gearing` times the simulated ones.
void revs_like(EngineMake& make, const vehicle::EngineParams& engine) {
    make.voice.redline_rpm = make.gas.redline = engine.redline_rpm * make.gearing;
    const double idles = engine.idle_rpm / vehicle::EngineParams{}.idle_rpm;
    make.voice.idle_rpm *= idles;
    make.gas.idle *= idles;
}
}  // namespace

EngineMake engine_for(BodyStyle style, std::uint32_t seed) {
    Dice dice = dice_for(seed);
    const std::vector<Choice> choices = engines_for(style);
    const auto which = static_cast<std::size_t>(dice.roll(0.0, static_cast<double>(choices.size())));
    const Choice& choice = choices[std::min(which, choices.size() - 1)];
    const Exhaust& has = choice.far;
    const auto pick = [&dice](const Span& span) { return dice.roll(span.low, span.high); };
    EngineMake out;
    out.voice.cylinders = has.cylinders;
    out.voice.seed = dice.state;
    out.voice.muffler_hz = pick(has.muffler);
    out.voice.rasp = pick(has.rasp);
    out.voice.pipe_length_m = pick(has.pipe);
    out.voice.bank_offset_ms = dice.roll(0.6, 1.5);
    out.voice.brightness_hz = pick(has.bright);
    out.voice.body_hz = pick(has.body);
    out.voice.lope = pick(has.lope);
    out.voice.clatter = pick(has.clatter);
    out.gearing = pick(has.gearing);
    out.gas = choice.near();
    revs_like(out, car_setup(style).params.engine);
    // No two exhausts are bent alike.
    out.gas.seed = out.voice.seed;
    for (GasPipe& pipe : out.gas.exhaust) {
        pipe.length *= dice.roll(0.88, 1.14);
        pipe.loss_hz *= dice.roll(0.85, 1.2);
    }
    for (double& header : out.gas.headers) {
        header *= dice.roll(0.93, 1.07);
    }
    out.gas.clatter *= dice.roll(0.7, 1.4);
    out.gas.burn_varies *= dice.roll(0.8, 1.4);
    return out;
}

EngineMake truck_engine(std::uint32_t seed) {
    // A big, slow-turning diesel-ish V8: deep, muffled, knocking.
    EngineMake out;
    out.voice.cylinders = 8;
    out.voice.seed = dice_for(seed).state;
    out.voice.muffler_hz = 620.0;
    out.voice.rasp = 0.1;
    out.voice.pipe_length_m = 3.4;
    out.voice.brightness_hz = 4200.0;
    out.voice.body_hz = 85.0;
    out.voice.lope = 0.2;
    out.voice.clatter = 1.0;
    out.gas = truck_diesel();
    out.gas.seed = out.voice.seed;
    out.gearing = 0.8;
    revs_like(out, truck_setup(vehicle::Paving::Clay).params.engine);
    return out;
}

double engine_load(const vehicle::DriverInput& pedals, const vehicle::VehicleTelemetry& now, const vehicle::EngineParams& engine) {
    const bool automatic = pedals.gear == vehicle::kAutomatic;
    if (now.engine_rpm >= engine.redline_rpm) {
        return 0.0;
    }
    const double pedal = std::clamp(automatic && now.gear < 0 ? pedals.brake : pedals.throttle, 0.0, 1.0);
    // Nobody keeps their foot down while they shift, though nobody has to lift it.
    return now.shifting ? pedal * (automatic ? kShiftLoad : 0.0) : pedal;
}

double engine_roughness(double health) {
    const double hurt = 1.0 - std::clamp(health, 0.0, 1.0);
    // Past 1 it's worse than the engines were made for, and still runs.
    return hurt < 0.3 ? hurt * 0.4 : hurt < 0.5 ? 0.12 + (hurt - 0.3) * 2.4 : 0.6 + (hurt - 0.5) * 2.0;
}

// --- Hits -----------------------------------------------------------------------

const char* impact_kind(double impulse) {
    return impulse >= kWreck ? "crash_heavy" : impulse >= kCrash ? "crash_medium" : impulse >= kKnock ? "crash_light" : nullptr;
}

// In step with the impulse, so a nudge stays a nudge and a wreck is a shock.
double impact_db(double impulse) {
    return std::clamp(19.0 * std::log10(std::max(impulse, 1.0) / kWreck) + 6.0, -14.0, 13.5);
}

double impact_pitch(double impulse) {
    return 1.2 - 0.4 * std::clamp(std::log(std::max(impulse, 1.0) / kKnock) / std::log(kBiggest / kKnock), 0.0, 1.0);
}

std::vector<Vec3> grandstand_seats(const OvalTrack& track) {
    // Along the oval's back straight; on the eight it looks into the crossing.
    std::vector<Vec3> seats;
    if (track.road) {
        for (const OvalTrack::Stand& stand : track.stands()) {
            for (int i = -1; i <= 1; ++i) {
                seats.push_back(stand.at.to_world({track.track_width * 0.5 + 7.0, 3.0, i * stand.length * 0.36}));
            }
        }
        return seats;
    }
    const double out = track.turn_radius + track.track_width * 0.5 + 7.0;
    if (track.arena) {
        // One on either side.
        return {{-out, 3.0, -9.0}, {out, 3.0, -9.0}, {-out, 3.0, 9.0}, {out, 3.0, 9.0}};
    }
    for (int i = -1; i <= 1; ++i) {
        seats.push_back({-out, 3.0, i * track.straight_length * 0.25});
    }
    return seats;
}

// --- The scene ------------------------------------------------------------------

SoundScene::SoundScene(std::shared_ptr<const SoundBank> bank, std::vector<double> gearings, std::vector<Vec3> seats, std::uint32_t seed)
    : bank_(std::move(bank)), gearings_(std::move(gearings)), seats_(std::move(seats)), dice_(dice_for(seed)), cars_(gearings_.size()) {}

std::shared_ptr<const Clip> SoundScene::any(const std::string& kind) {
    const int count = std::max(SoundBank::takes(kind), 1);
    int index = std::min(static_cast<int>(dice_.roll(0.0, count)), count - 1);
    const auto last = last_take_.find(kind);
    if (last != last_take_.end() && last->second == index) {
        index = (index + 1) % count;  // never the same one twice running
    }
    last_take_[kind] = index;
    return bank_->take(kind, index);
}

void SoundScene::shoot(const std::string& kind, int car, const Vec3& at, double db, double pitch) {
    const std::shared_ptr<const Clip> clip = any(kind);
    if (!clip) {
        return;
    }
    if (car >= 0) {
        std::size_t going = 0;
        for (const Shot& each : shots_) {
            going += each.car == car ? 1 : 0;
        }
        if (going >= kShotsPerCar) {
            shots_.erase(std::find_if(shots_.begin(), shots_.end(), [car](const Shot& each) { return each.car == car; }));
        }
    }
    const double tuned = pitch * dice_.roll(0.94, 1.06);
    shots_.push_back({kShotIds + (next_shot_++ & 0xffffffu), clip, car, at, db, tuned, clip->length() / tuned + 0.2});
}

void SoundScene::hit(int index, Car& car, const CarNoise& now, const Impact& impact) {
    const bool same = car.since_hit < kRubSeconds && impact.impulse < car.last_hit * 1.3;
    car.since_hit = 0.0;
    car.last_hit = same ? std::max(impact.impulse, car.last_hit * 0.7) : impact.impulse;
    // Grinding along a wall or another car.
    if (now.velocity.length() > 2.0) {
        car.scraping = std::max(car.scraping, std::clamp(impact.impulse / 5000.0, 0.15, 1.0));
    }
    const char* kind = impact_kind(impact.impulse);
    if (same || !kind) {
        return;
    }
    const double db = impact_db(impact.impulse);
    const double pitch = impact_pitch(impact.impulse);
    shoot(kind, index, impact.point, db, pitch);
    // Harder hits are made of more: panels crumpling under the bang, then
    // loose metal coming down.
    if (impact.impulse >= kWreck) {
        shoot("crash_medium", index, impact.point, db - 5.0, pitch);
    }
    if (impact.impulse >= kWreck * 1.6) {
        shoot("debris", index, impact.point, db - 7.0, pitch);
    }
}

// Eases a loop towards `level` (0..1). Quick to start, slower to die away.
void SoundScene::drive(Loop& loop, double level, double trim, double dt) {
    const double target = level < 0.02 ? -60.0 : 20.0 * std::log10(level) + trim;
    const bool was_silent = loop.db <= kSilent;
    loop.db = toward(loop.db, target, (target > loop.db ? 260.0 : 90.0) * dt);
    if (was_silent && loop.db > kSilent) {
        loop.start = dice_.roll(0.0, 1.0);
    }
}

void SoundScene::tyres(Car& car, const CarNoise& now, double dt) {
    const double speed = now.velocity.length();
    double dirt = 0.0, hard = 0.0, asphalt = 0.0, skid = 0.0, spin = 0.0, water = 0.0;
    for (const WheelTrace& wheel : now.wheels) {
        if (!wheel.down) {
            continue;
        }
        if (soft_ground(wheel.surface)) {
            dirt += 0.25;
        } else {
            hard += 0.25;
            asphalt += wheel.surface == static_cast<int>(vehicle::Surface::Asphalt) ? 0.25 : 0.0;
        }
        water += wheel.water * 0.25;
        spin = std::max(spin, std::abs(wheel.slip_ratio));
        // Slip angle is meaningless at a crawl.
        skid = std::max(skid, std::abs(wheel.slip_angle) * 2.2 * std::clamp(speed / 5.0, 0.0, 1.0));
    }
    const double slide = std::clamp(std::max(skid, spin * 0.8) - 0.15, 0.0, 1.0);
    const double rolling = std::clamp(speed / 20.0, 0.0, 1.0);
    drive(car.loops[Car::Roll], (dirt + asphalt * 0.45) * rolling, -8.0, dt);
    car.loops[Car::Roll].pitch = 0.75 + 0.5 * rolling;
    drive(car.loops[Car::Slide], dirt * slide, -5.0, dt);
    car.loops[Car::Slide].pitch = 0.8 + 0.4 * rolling;
    drive(car.loops[Car::Gravel], dirt * std::clamp(spin * 0.8 + slide * rolling - 0.2, 0.0, 1.0), -7.0, dt);
    drive(car.loops[Car::Squeal], hard * slide * (1.0 - 0.75 * std::min(water * 1.5, 1.0)), -8.0, dt);  // rubber hardly squeals in the wet
    drive(car.loops[Car::Hiss], std::sqrt(water) * std::clamp((speed - 2.0) / 18.0, 0.0, 1.0), -4.0, dt);
    car.loops[Car::Hiss].pitch = 0.6 + 0.35 * rolling;
    drive(car.loops[Car::Deck], (hard - asphalt) * std::clamp(speed / 8.0, 0.0, 1.0), -3.0, dt);
    car.scraping = toward(car.scraping, 0.0, dt * 3.0);
    drive(car.loops[Car::Scrape], car.scraping, -5.0, dt);
    car.loops[Car::Scrape].pitch = std::clamp(0.75 + speed * 0.025, 0.75, 1.35);
}

void SoundScene::stumble(Car& car, const CarNoise& now, double dt) {
    car.stumbles_for = std::max(car.stumbles_for - dt, 0.0);
    if (!now.alive || now.engine >= kStumblesBelow || now.throttle < 0.1) {
        return;
    }
    car.stumbles_in -= dt;
    if (car.stumbles_in <= 0.0) {
        const double worse = std::clamp(1.0 - now.engine / kStumblesBelow, 0.0, 1.0);
        car.stumbles_in = (kSeldom + (kOften - kSeldom) * std::sqrt(worse)) * dice_.roll(0.5, 1.5);
        car.stumbles_for = dice_.roll(0.07, 0.12) + 0.06 * worse;
    }
}

// Many engines at one level blur into a buzz, so past the nearest couple each
// is turned down further.
void SoundScene::rank(const Ear& ear, const std::vector<CarNoise>& cars) {
    std::vector<std::size_t> others;
    for (std::size_t i = 0; i < cars.size(); ++i) {
        if (cars[i].alive && !cars[i].yours) {
            others.push_back(i);
        }
    }
    std::sort(others.begin(), others.end(), [&](std::size_t a, std::size_t b) {
        return (cars[a].pose.origin - ear.at).length() < (cars[b].pose.origin - ear.at).length();
    });
    for (std::size_t i = 0; i < others.size(); ++i) {
        cars_[others[i]].pack_db = kPackRankDb[std::min(i, std::size(kPackRankDb) - 1)];
        cars_[others[i]].close = i < kCloseEngines && (cars[others[i]].pose.origin - ear.at).length() < kCloseMetres;
    }
}

// A reaction of `strength` 0..1 lifts the mood; one hot on the heels of
// another does nothing else.
void SoundScene::react(const std::string& kind, double strength, bool force) {
    excitement_ = std::max(excitement_, strength);
    if (seats_.empty() || (since_reaction_ < kReactionGap && !force)) {
        return;
    }
    since_reaction_ = 0.0;
    shoot(kind, -1, seats_[next_seat_], 3.0 + 6.0 * strength, 1.0);
    next_seat_ = (next_seat_ + 1) % seats_.size();
}

void SoundScene::watch(double dt, const std::vector<CarNoise>& cars, const RoundNoise& round) {
    since_reaction_ += dt;
    if (!round.racing) {
        raced_ = over_ = false;  // everybody's back on the grid
        held_.clear();
    }
    const auto blow = [this] {
        if (!seats_.empty()) {
            shoot("horn", -2, seats_[seats_.size() / 2], 6.0, 1.0);
        }
    };
    if (!raced_ && round.racing) {
        raced_ = true;
        blow();
        react("crowd_cheer", 0.6);
    }
    if (!over_ && round.finished) {
        over_ = true;
        blow();
        react("crowd_cheer", 1.0, true);
        react("crowd_cheer", 1.0, true);
    }
    held_.resize(round.holds.size(), -1.0);
    double tension = round.racing && round.last_lap > 0.0 && !over_ ? 0.25 + 0.65 * round.last_lap : 0.0;
    for (std::size_t i = 0; i < round.holds.size() && round.racing; ++i) {
        const double now = round.holds[i];
        if (now >= 0.0 && held_[i] < 0.0) {
            react("crowd_cheer", 0.55);
        } else if (now < 0.0 && held_[i] >= 0.0 && !over_) {
            react(held_[i] > kGaspAt ? "crowd_gasp" : "crowd_cheer", 0.6);
        }
        held_[i] = now;
        tension = std::max(tension, now >= 0.0 ? 0.25 + 0.65 * now : 0.0);
    }
    for (const CarNoise& car : cars) {
        for (const Impact& impact : car.knocks) {
            if (impact.impulse >= kBigHit) {
                react(dice_.roll(0.0, 1.0) < 0.4 ? "crowd_gasp" : "crowd_cheer", std::clamp(impact.impulse / (kBigHit * 2.5), 0.4, 1.0));
            }
        }
    }
    excitement_ = toward(excitement_, tension, dt / kCalmSeconds);
}

MixCue SoundScene::update(double dt, const Ear& ear, const std::vector<CarNoise>& cars, const RoundNoise& round, const Volumes& volumes) {
    MixCue out;
    const auto level = [](double slider, int bus) { return slider <= 0.001 ? 0.0f : static_cast<float>(slider * db_to_gain(kBusTrim[bus])); };
    out.levels = {level(volumes.own, 0), level(volumes.pack, 1), level(volumes.effects, 2), level(volumes.effects, 3), level(volumes.crowd, 4)};
    out.master = static_cast<float>(volumes.master);

    since_rank_ += dt;
    if (since_rank_ > kRankSeconds) {
        since_rank_ = 0.0;
        rank(ear, cars);
    }
    const auto listen = [&ear](const Vec3& at, double db, const Reach& reach, bool own) {
        if (!ear.inside) {
            return hear(ear, at, db, reach);
        }
        const Vec3 ahead{ear.right.z, 0.0, -ear.right.x};
        Heard heard = hear(ear, own ? at + ahead * kFromInside : at, db, reach);
        const auto gain = static_cast<float>(own ? 1.0 : kOutsideGain);
        heard.left *= gain;
        heard.right *= gain;
        heard.treble *= static_cast<float>(own ? kOwnTreble : kOutsideTreble);
        return heard;
    };
    const auto voice = [&](std::uint32_t id, std::shared_ptr<const Clip> clip, bool loop, Bus bus, const Vec3& at, double db, const Reach& reach, double pitch, double start, bool own = false) {
        const Heard heard = listen(at, db, reach, own);
        // A bang out of earshot now may not stay so; a loop will come back.
        if (clip && (!loop || std::max(heard.left, heard.right) > 0.0005f)) {
            out.voices.push_back({id, std::move(clip), loop, bus, heard, static_cast<float>(reach.dull_hz), static_cast<float>(pitch), static_cast<float>(start)});
        }
    };
    for (std::size_t i = 0; i < cars.size() && i < cars_.size(); ++i) {
        Car& car = cars_[i];
        const CarNoise& now = cars[i];
        const Vec3& here = now.pose.origin;
        car.since_hit += dt;
        for (const Impact& impact : now.knocks) {
            hit(static_cast<int>(i), car, now, impact);
        }
        for (std::size_t k = 0; k < now.glass.size() && k < 2; ++k) {
            shoot("glass", static_cast<int>(i), now.glass[k], -2.0 - 4.0 * static_cast<double>(k), 1.0);
        }
        if (now.pieces_off > 0) {
            shoot("debris", static_cast<int>(i), {}, 0.0, 1.0);
        }
        if (now.dragging) {
            car.scraping = std::max(car.scraping, 0.4);
        }
        tyres(car, now, dt);
        for (std::size_t k = 0; k < car.loops.size(); ++k) {
            const Loop& loop = car.loops[k];
            if (loop.db > kSilent) {
                voice(static_cast<std::uint32_t>(i * Car::Loops + k), bank_->find(kLoops[k].clip), true, Bus::Effects, here, loop.db, kLoops[k].reach, loop.pitch, loop.start, now.yours);
            }
        }

        if (now.horn != Horn::None) {
            car.horn = now.horn;
        }
        car.horn_db = toward(car.horn_db, now.horn != Horn::None ? kHornDb : -80.0, (now.horn != Horn::None ? 2400.0 : 900.0) * dt);
        if (car.horn_db > kSilent) {
            const double pitch = 1.0 + 0.012 * (static_cast<double>(i * 3 % 5) - 2.0) - kFlatHorn * (1.0 - std::clamp(now.engine, 0.0, 1.0));
            voice(kHornIds + static_cast<std::uint32_t>(i), bank_->find(horn_name(car.horn)), true, Bus::Effects, here, car.horn_db, kHornReach, pitch, 0.0, now.yours);
        }

        const double wanted = !now.alive ? -80.0 : now.yours ? kOwnEngineDb : car.pack_db;
        car.engine_db = toward(car.engine_db, wanted, (now.alive ? 40.0 : 30.0) * dt);
        // Passing cars rise and fall in pitch. As revs, so the pulses bunch up
        // while the exhaust's own ring stays put.
        const Vec3 away = (here - ear.at).normalized();
        const double doppler = std::clamp((kSoundSpeed + ear.velocity.dot(away)) / (kSoundSpeed + now.velocity.dot(away)), 0.8, 1.25);
        EngineCue engine;
        engine.close = now.yours || car.close;
        stumble(car, now, dt);
        const bool cuts_out = car.stumbles_for > 0.0;
        const double load = cuts_out ? 0.0 : std::clamp(now.throttle, 0.0, 1.0);
        const double turns = std::clamp((now.rpm - kLoadFrom) / (kLoadFull - kLoadFrom), 0.0, 1.0);
        car.load_db = toward(car.load_db, engine.close ? kNoLoadDb * (1.0 - load) * turns : 0.0, 200.0 * dt);
        const double open = engine.close ? load + kLeastOpen * std::min(load / 0.1, 1.0) * (1.0 - load) : load;
        engine.rpm = now.alive ? static_cast<float>(now.rpm * gearings_[i] * doppler * (cuts_out ? kStumbleRevs : 1.0)) : 0.0f;
        engine.throttle = static_cast<float>(cuts_out ? kStumbleThrottle : open);
        // A battered engine misfires and runs lumpy.
        engine.roughness = static_cast<float>(engine_roughness(now.engine));
        engine.heard = listen(here, car.engine_db + car.load_db, kEngineReach, now.yours);
        engine.own = now.yours ? 1.0f : 0.0f;
        out.engines.push_back(engine);
    }

    for (const ItemNoise& it : round.items) {
        const bool along = it.car >= 0 && static_cast<std::size_t>(it.car) < cars.size();
        shoot(it.kind, it.plain ? kPlainShot : along ? it.car : kItemShot, along ? Vec3{} : it.at, it.db, 1.0);
    }
    watch(dt, cars, round);
    if (round.rain > 0.0) {
        voice(kRainId, bank_->find(kRain), true, Bus::Effects, ear.at, 0.0, kRainReach, 1.0, 0.0, true);
    }
    for (std::size_t i = 0; i < seats_.size(); ++i) {
        const double start = static_cast<double>(i) / static_cast<double>(seats_.size());
        const auto id = kCrowdIds + static_cast<std::uint32_t>(i) * 2;
        voice(id, bank_->find("crowd_murmur"), true, Bus::Crowd, seats_[i], 2.0 - 5.0 * excitement_, kCrowdReach, 1.0, start);
        voice(id + 1, bank_->find("crowd_excited"), true, Bus::Crowd, seats_[i], 20.0 * std::log10(std::max(excitement_, 0.001)) + 5.0, kCrowdReach, 1.0, start);
    }
    for (Shot& shot : shots_) {
        if (shot.car == kPlainShot || shot.car == kItemShot) {
            const bool plain = shot.car == kPlainShot;
            voice(shot.id, shot.clip, false, plain ? Bus::Effects : Bus::Impacts, plain ? ear.at : shot.at, shot.db, plain ? kPlainReach : kImpactReach, shot.pitch, 0.0, plain);
            shot.left -= dt;
            continue;
        }
        const bool along = shot.car >= 0 && static_cast<std::size_t>(shot.car) < cars.size();
        voice(shot.id, shot.clip, false, along ? Bus::Impacts : Bus::Crowd, along ? cars[static_cast<std::size_t>(shot.car)].pose.to_world(shot.at) : shot.at,
              shot.db, along ? kImpactReach : kCrowdReach, shot.pitch, 0.0, along && cars[static_cast<std::size_t>(shot.car)].yours);
        shot.left -= dt;
    }
    shots_.erase(std::remove_if(shots_.begin(), shots_.end(), [](const Shot& shot) { return shot.left <= 0.0; }), shots_.end());
    return out;
}

}  // namespace dh::port
