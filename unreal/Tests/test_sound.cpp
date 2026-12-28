// SPDX-License-Identifier: GPL-3.0-or-later
// The sound without an engine: what's played when, and how loud the mix comes
// out. `sound_tests out.wav` also writes a made-up half minute to listen to.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "dh/port/mods.hpp"
#include "dh/port/sound.hpp"

using namespace dh::port;
namespace vehicle = dh::vehicle;

namespace {

constexpr int kRate = 48000;
constexpr double kFrame = 1.0 / 60.0;
int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

// The real recordings; the crowd's are Ogg, so a bit of noise stands in.
std::shared_ptr<SoundBank> load_bank() {
    auto bank = std::make_shared<SoundBank>();
    for (const std::string& name : SoundBank::names()) {
        std::ifstream file(std::string(SOUND_DIR) + "/" + name + ".wav", std::ios::binary);
        const std::vector<char> data((std::istreambuf_iterator<char>(file)), {});
        Clip clip;
        if (!read_wav(reinterpret_cast<const std::uint8_t*>(data.data()), data.size(), clip)) {
            check(name.rfind("crowd", 0) == 0, name + ".wav can't be read");
            std::uint32_t seed = 12345;
            clip.samples.resize(44100 * 5);
            float low = 0.0f;
            for (float& sample : clip.samples) {
                seed = seed * 1664525u + 1013904223u;
                low += (static_cast<float>(seed) / 2147483648.0f - 1.0f - low) * 0.2f;
                sample = low * 0.9f;
            }
        }
        bank->add(name, std::move(clip));
    }
    bank->add(kRain, rain_noise());
    for (int i = 1; i < static_cast<int>(Horn::Count); ++i) {
        bank->add(horn_name(static_cast<Horn>(i)), horn_noise(static_cast<Horn>(i)));
    }
    for (const std::string& name : item_noises()) {
        bank->add(name, item_noise(name));
    }
    return bank;
}

CarNoise car_at(const Vec3& at, bool yours = false) {
    CarNoise car;
    car.pose.origin = at;
    car.rpm = 3500.0;
    car.throttle = 1.0;
    car.yours = yours;
    for (WheelTrace& wheel : car.wheels) {
        wheel = {true, at, static_cast<int>(vehicle::Surface::PackedDirt), 0.0, 0.0};
    }
    return car;
}

Impact knock(double impulse, double damage = 0.0) {
    Impact out;
    out.impulse = impulse;
    out.damage = damage;
    return out;
}

int count(const MixCue& cue, Bus bus, bool loops) {
    return static_cast<int>(std::count_if(cue.voices.begin(), cue.voices.end(), [&](const VoiceCue& v) { return v.bus == bus && v.loop == loops; }));
}

struct Studio {
    std::shared_ptr<SoundBank> bank;
    std::vector<EngineMake> makes;
    SoundScene scene;
    Mixer mixer;
    Ear ear;
    Volumes volumes;
    std::vector<float> heard;

    Studio(std::shared_ptr<SoundBank> from, std::vector<EngineMake> engines, std::vector<Vec3> seats = {})
        : bank(std::move(from)), makes(std::move(engines)), scene(bank, gearings(makes), std::move(seats), 5) {
        mixer.prepare(kRate, makes);
    }
    static std::vector<double> gearings(const std::vector<EngineMake>& makes) {
        std::vector<double> out;
        for (const EngineMake& make : makes) {
            out.push_back(make.gearing);
        }
        return out;
    }
    MixCue frame(const std::vector<CarNoise>& cars, const RoundNoise& round = {}) {
        MixCue cue = scene.update(kFrame, ear, cars, round, volumes);
        mixer.cue(cue);
        const std::size_t from = heard.size();
        heard.resize(from + static_cast<std::size_t>(kRate * kFrame) * 2);
        mixer.render(heard.data() + from, static_cast<int>(kRate * kFrame));
        return cue;
    }
    // dB of the last `seconds`.
    double level(double seconds) const {
        const std::size_t from = heard.size() - std::min(heard.size(), static_cast<std::size_t>(seconds * kRate) * 2);
        double sum = 0.0;
        for (std::size_t i = from; i < heard.size(); ++i) {
            sum += static_cast<double>(heard[i]) * heard[i];
        }
        return 10.0 * std::log10(sum / static_cast<double>(heard.size() - from) + 1e-12);
    }
};

std::vector<EngineMake> engines(int cars) {
    std::vector<EngineMake> out;
    for (int i = 0; i < cars; ++i) {
        out.push_back(engine_for(static_cast<BodyStyle>(i % static_cast<int>(BodyStyle::Count)), static_cast<std::uint32_t>(i + 1)));
    }
    return out;
}

void test_engines() {
    for (std::uint32_t seed = 1; seed < 30; ++seed) {
        check(engine_for(BodyStyle::Hatch, seed).voice.cylinders == 4, "hatches run four-cylinder engines");
        check(engine_for(BodyStyle::Muscle, seed).voice.cylinders == 8, "muscle cars run V8s");
    }
    const EngineMake a = engine_for(BodyStyle::Sedan, 11), b = engine_for(BodyStyle::Sedan, 11), c = engine_for(BodyStyle::Sedan, 12);
    check(a.voice.seed == b.voice.seed && a.voice.muffler_hz == b.voice.muffler_hz, "same seed, same engine");
    check(a.voice.seed != c.voice.seed, "different cars, different engines");
    const EngineMake truck = truck_engine(7);
    check(truck.voice.cylinders == 8 && truck.voice.muffler_hz < 700.0 && truck.gearing < 1.0, "the truck has a big, mellow V8");
}

// --- Engines from close up ---

struct Sound {
    std::vector<float> samples;
    double level = 0.0;  // dB
    double most = 0.0;
    double seconds = 0.0;  // to make
    // How much of one pitch there is, dB against the whole.
    double pitch(double hz) const {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const double window = 1.0 - std::cos(2.0 * dh::port::kPi * static_cast<double>(i) / static_cast<double>(samples.size()));
            re += samples[i] * window * std::cos(2.0 * dh::port::kPi * hz * static_cast<double>(i) / kRate);
            im += samples[i] * window * std::sin(2.0 * dh::port::kPi * hz * static_cast<double>(i) / kRate);
        }
        return 20.0 * std::log10(std::hypot(re, im) / static_cast<double>(samples.size()) + 1e-12) - level;
    }
};
template <class Engine>
Sound hold(Engine& engine, double rpm, double throttle, double roughness = 0.0) {
    engine.set_rpm(rpm);
    engine.set_throttle(throttle);
    engine.set_roughness(roughness);
    Sound out;
    std::vector<float> settle(kRate);
    out.samples.resize(kRate);
    const auto started = std::chrono::steady_clock::now();
    engine.render(settle.data(), kRate);
    engine.render(out.samples.data(), kRate);
    out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() / 2.0;
    double sum = 0.0;
    for (const float sample : out.samples) {
        check(std::isfinite(sample), "every sample of an engine is a number");
        sum += static_cast<double>(sample) * sample;
        out.most = std::max(out.most, std::abs(static_cast<double>(sample)));
    }
    out.level = 10.0 * std::log10(sum / kRate + 1e-12);
    return out;
}

void test_gas() {
    // One of every kind, whatever the dice did to it.
    struct Kind {
        EngineMake make;
        std::array<double, 3> trim;
        Sound idle, cruise, flat_out, synth_idle, synth_flat_out, battered, lifted;
    };
    std::map<std::string, std::vector<EngineMake>> kinds;
    const auto add = [&kinds](const EngineMake& make) {
        char name[64];
        std::snprintf(name, sizeof(name), "%d cylinders, %.1f l, %zu pipes, crackle %.2f", make.gas.cylinders, make.gas.litres, make.gas.exhaust.size(), make.gas.crackle);
        kinds[name].push_back(make);
    };
    for (std::uint32_t seed = 1; seed < 60; ++seed) {
        add(engine_for(static_cast<BodyStyle>(seed % static_cast<std::uint32_t>(BodyStyle::Count)), seed));
    }
    add(truck_engine(3));
    check(kinds.size() == 9, "nine kinds of engine");
    std::vector<std::pair<std::string, std::future<Kind>>> made;
    for (const auto& [name, makes] : kinds) {
        made.emplace_back(name, std::async(std::launch::async, [makes = makes] {
            Kind out;
            out.make = makes[0];
            out.trim = {1.0, 1.0, 1.0};
            const std::size_t some = std::min<std::size_t>(makes.size(), 4);
            for (std::size_t i = 0; i < some; ++i) {
                const std::array<double, 3> one = GasEngine::measure(makes[i].gas, kRate);
                for (std::size_t k = 0; k < 3; ++k) {
                    out.trim[k] *= std::pow(one[k], 1.0 / static_cast<double>(some));
                }
            }
            GasEngine gas(out.make.gas, kRate);
            dh::EngineSynth synth(out.make.voice, kRate);
            const double most = 0.96 * out.make.gas.redline;
            out.idle = hold(gas, 700.0 * out.make.gearing, 0.0);
            out.cruise = hold(gas, 3000.0, 0.5);
            out.flat_out = hold(gas, most, 1.0);
            out.battered = hold(gas, 3000.0, 0.5, 0.9);
            out.lifted = hold(gas, 3000.0, 0.0);
            out.synth_idle = hold(synth, 700.0 * out.make.gearing, 0.0);
            out.synth_flat_out = hold(synth, most, 1.0);
            return out;
        }));
    }
    for (auto& [name, future] : made) {
        const Kind kind = future.get();
        const double fires = 3000.0 / 120.0 * kind.make.gas.cylinders;
        std::printf("%-42s idle %.1f dB (synth %.1f), flat out %.1f (%.1f), lifted %.1f; firing %.1f dB; %.1f%% of a core; trim {%.3g, %.3g, %.3g}\n", name.c_str(), kind.idle.level,
                    kind.synth_idle.level, kind.flat_out.level, kind.synth_flat_out.level, kind.lifted.level, kind.cruise.pitch(fires), kind.flat_out.seconds * 100.0, kind.trim[0], kind.trim[1], kind.trim[2]);
        for (std::size_t k = 0; k < 3; ++k) {
            check(std::abs(20.0 * std::log10(kind.trim[k] / kind.make.gas.trim[k])) < 3.0, name + ": its trim is out of date");
        }
        check(std::abs(kind.flat_out.level - kind.synth_flat_out.level) < 5.0, name + ": flat out it's as loud as from afar");
        check(std::abs(kind.idle.level - kind.synth_idle.level) < 7.0, name + ": so it is at idle");
        check(kind.flat_out.level > kind.idle.level + 3.0, name + ": louder flat out than at idle");
        check(kind.lifted.level < kind.cruise.level - 1.0, name + ": quieter off the throttle");
        // Everything it does comes round once per two turns, so its beats stand
        // out from what's between them. Which ones is what makes a V8 burble.
        double beats = -200.0, between = -200.0;
        for (int order = 1; order <= 2 * kind.make.gas.cylinders; ++order) {
            beats = std::max(beats, kind.cruise.pitch(25.0 * order)), between = std::max(between, kind.cruise.pitch(25.0 * (order + 0.5)));
        }
        check(beats > between + 12.0, name + ": it fires as often as it should");
        check(std::abs(kind.battered.level - kind.cruise.level) < 8.0, name + ": battered, it still runs");
        check(kind.idle.most < 0.99 && kind.flat_out.most < 0.99, name + ": it doesn't clip");
        check(kind.flat_out.seconds < 0.4, name + ": fast enough");
    }
    GasEngine engine(engine_for(BodyStyle::Muscle, 4).gas, kRate);
    check(hold(engine, 3000.0, 1.0).level > -30.0, "running");
    check(hold(engine, 0.0, 0.0).most == 0.0, "stopped is silent");
}

// Every car's engine revs out where the car's own does, a mod's as well.
void test_redlines() {
    std::vector<BodyStyle> styles;
    for (int i = 0; i < static_cast<int>(BodyStyle::Count); ++i) {
        styles.push_back(static_cast<BodyStyle>(i));
    }
    for (const char* text : {R"({"name": "Mod A", "base": "hatch", "engine": "stock_v8"})", R"({"name": "Mod B", "base": "muscle", "drive": {"power": 1.3}})"}) {
        Troubles troubles;
        const int number = admit_car("sound-" + std::to_string(styles.size()), text, troubles);
        check(number >= 0, "the mod car is turned down" + (troubles.empty() ? std::string() : ": " + troubles[0]));
        check(mod_car(number) != nullptr, "the mod car isn't there");
        if (number >= 0) {
            styles.push_back(static_cast<BodyStyle>(number));
        }
    }
    for (const BodyStyle style : styles) {
        const CarSetup setup = car_setup(style);
        const vehicle::EngineParams& its = setup.params.engine;
        double low = 1e9, high = 0.0;
        for (std::uint32_t seed = 1; seed < 40; ++seed) {
            const EngineMake make = engine_for(style, seed);
            check(std::abs(make.gas.redline - its.redline_rpm * make.gearing) < 1.0 && make.voice.redline_rpm == make.gas.redline, std::string(setup.name) + ": its engine has another car's redline");
            low = std::min(low, make.gas.redline), high = std::max(high, make.gas.redline);
        }
        std::printf("%s: redline %.0f, heard as %.0f to %.0f\n", setup.name, its.redline_rpm, low, high);
        check(low > its.redline_rpm * 0.88, std::string(setup.name) + " sounds lazy at its limit");
        check(high < its.redline_rpm * 1.2, std::string(setup.name) + " sounds over-revved at its limit");
    }
    const EngineMake truck = truck_engine(7);
    check(std::abs(truck.gas.redline - truck_setup(vehicle::Paving::Clay).params.engine.redline_rpm * truck.gearing) < 1.0, "the truck's engine has another redline");
}

// The same pedal is the same work, whoever shifts.
void test_load() {
    const vehicle::EngineParams engine = car_setup(BodyStyle::Sedan).params.engine;
    vehicle::DriverInput pedals;
    vehicle::VehicleTelemetry now;
    now.engine_rpm = 3000.0;
    const auto load = [&](double throttle, double brake, int asked, int gear, bool shifting = false) {
        pedals.throttle = throttle, pedals.brake = brake, pedals.gear = asked;
        now.gear = gear, now.shifting = shifting;
        return engine_load(pedals, now, engine);
    };
    using vehicle::kAutomatic;
    for (const double pedal : {0.0, 0.4, 1.0}) {
        check(load(pedal, 0.0, kAutomatic, 2) == pedal && load(pedal, 0.0, 2, 2) == pedal, "forwards the pedal isn't the load");
        check(load(0.0, pedal, kAutomatic, -1) == pedal && load(pedal, 0.0, -1, -1) == pedal, "backwards the boxes sound different");
    }
    check(load(1.0, 0.0, kAutomatic, -1) == 0.0 && load(0.0, 1.0, kAutomatic, 2) == 0.0, "it pulls while it brakes");
    check(load(1.0, 0.0, 2, 2, true) == 0.0 && load(1.0, 0.0, kAutomatic, 2, true) < 0.5, "a shift isn't heard");
    now.engine_rpm = engine.redline_rpm;
    check(load(1.0, 0.0, kAutomatic, 1) == 0.0 && load(1.0, 0.0, 1, 1) == 0.0, "the rev limit isn't heard");
}

// Your own car held at some revs, as it comes out of the mixer.
struct Held {
    double level = 0.0;  // dB
    double odd = 0.0;    // 0..1, how much of it isn't the same again a cycle later
    int stumbles = 0;
};
Held held(const EngineMake& make, double rpm, double throttle, double health, double seconds) {
    Studio at(std::make_shared<SoundBank>(), {make});
    at.volumes = {0.5, 1.0, 0.0, 0.0, 0.0};
    std::vector<CarNoise> cars{car_at({0.0, -1.5, -7.0}, true)};
    cars[0].rpm = rpm / make.gearing;
    cars[0].throttle = throttle;
    cars[0].engine = health;
    Held out;
    bool was = false;
    for (int i = 0; i < 60 + static_cast<int>(60.0 * seconds); ++i) {
        const bool cut = at.frame(cars).engines[0].rpm < rpm * 0.97;
        out.stumbles += i >= 60 && cut && !was ? 1 : 0;
        was = cut;
    }
    out.level = at.level(seconds);
    const auto cycle = static_cast<std::size_t>(std::lround(120.0 / rpm * kRate));
    double all = 0.0, change = 0.0;
    for (std::size_t i = static_cast<std::size_t>(kRate) + cycle; i < at.heard.size() / 2; ++i) {
        const double x = at.heard[i * 2], before = at.heard[(i - cycle) * 2];
        all += x * x, change += (x - before) * (x - before);
    }
    out.odd = change / (2.0 * all + 1e-12);
    return out;
}

void test_load_and_damage() {
    std::map<std::string, EngineMake> kinds;
    for (std::uint32_t seed = 1; seed < 60; ++seed) {
        const EngineMake make = engine_for(static_cast<BodyStyle>(seed % static_cast<std::uint32_t>(BodyStyle::Count)), seed);
        char name[64];
        std::snprintf(name, sizeof(name), "%d cylinders, %.1f l, crackle %.2f", make.gas.cylinders, make.gas.litres, make.gas.crackle);
        kinds.emplace(name, make);
    }
    struct All {
        Held coasts, part, full, light, half, hurt, last;
    };
    std::vector<std::pair<std::string, std::future<All>>> made;
    for (const auto& [name, make] : kinds) {
        made.emplace_back(name, std::async(std::launch::async, [make = make] {
            constexpr double kRevs = 3000.0;
            return All{held(make, kRevs, 0.0, 1.0, 3.0), held(make, kRevs, 0.4, 1.0, 3.0), held(make, kRevs, 1.0, 1.0, 10.0), held(make, kRevs, 1.0, 0.8, 10.0),
                       held(make, kRevs, 1.0, 0.5, 10.0), held(make, kRevs, 1.0, 0.3, 10.0), held(make, kRevs, 1.0, 0.1, 10.0)};
        }));
    }
    for (auto& [name, future] : made) {
        const All it = future.get();
        std::printf("%-36s coasting %.1f dB, part throttle %.1f, full %.1f; odd at full health %.2f, 80%% %.2f, 50%% %.2f, 30%% %.2f, 10%% %.2f; stumbles in 10 s %d %d %d %d %d\n", name.c_str(), it.coasts.level, it.part.level,
                    it.full.level, it.full.odd, it.light.odd, it.half.odd, it.hurt.odd, it.last.odd, it.full.stumbles, it.light.stumbles, it.half.stumbles, it.hurt.stumbles, it.last.stumbles);
        check(it.part.level > it.coasts.level + 2.5, name + ": part throttle sounds like coasting");
        check(it.full.level > it.part.level + 2.5, name + ": full throttle sounds like part throttle");
        check(it.light.odd < it.full.odd + 0.25 && it.light.stumbles == 0, name + ": a scratch has it running rough");
        check(it.half.odd > it.full.odd + 0.25 && it.half.stumbles >= 1, name + ": half dead it sounds healthy");
        check(it.hurt.odd > it.full.odd + 0.4 && it.hurt.stumbles >= 4, name + ": at 30% it isn't in trouble");
        check(it.last.stumbles > it.half.stumbles, name + ": it doesn't get worse");
    }
}

void test_hits() {
    check(impact_kind(900.0) == nullptr, "a brush is only a scrape");
    check(std::strcmp(impact_kind(2000.0), "crash_light") == 0, "a knock");
    check(std::strcmp(impact_kind(5000.0), "crash_medium") == 0, "a crash");
    check(std::strcmp(impact_kind(30000.0), "crash_heavy") == 0, "a wreck");
    const double steps[] = {1200.0, 2500.0, 5000.0, 9000.0, 16000.0};
    for (std::size_t i = 1; i < std::size(steps); ++i) {
        check(impact_db(steps[i]) > impact_db(steps[i - 1]) + 4.0, "a harder hit is clearly louder");
        check(impact_pitch(steps[i]) < impact_pitch(steps[i - 1]), "a harder hit is deeper");
    }
    check(impact_db(16000.0) - impact_db(1200.0) > 20.0, "a wreck dwarfs a knock");
}

void test_contacts(const std::shared_ptr<SoundBank>& bank) {
    Studio rub(bank, engines(1));
    CarNoise car = car_at({0.0, 0.0, -7.0}, true);
    car.velocity = {0.0, 0.0, -10.0};
    car.knocks = {knock(7000.0), knock(7000.0), knock(7000.0)};
    MixCue cue = rub.frame({car});
    check(count(cue, Bus::Impacts, false) == 1, "one contact is one bang");
    car.knocks.clear();
    bool scrapes = false;
    for (int i = 0; i < 10; ++i) {
        for (const VoiceCue& voice : rub.frame({car}).voices) {
            scrapes = scrapes || voice.clip == bank->find("scrape_metal");
        }
    }
    check(scrapes, "grinding along scrapes");
    for (int i = 0; i < 60 * 6; ++i) {
        cue = rub.frame({car});
    }
    check(count(cue, Bus::Impacts, false) == 0, "bangs come to an end");

    Studio twice(bank, engines(1));
    car.knocks = {knock(2000.0), knock(5000.0)};
    check(count(twice.frame({car}), Bus::Impacts, false) == 2, "a harder second hit is heard as well");

    car.knocks.assign(20, knock(60000.0, 50.0));
    for (int i = 0; i < 60; ++i) {
        car.knocks[0].impulse *= 1.4;
        cue = twice.frame({car});
    }
    check(count(cue, Bus::Impacts, false) <= 6, "a car makes only so many bangs at once");
}

void test_crowd(const std::shared_ptr<SoundBank>& bank) {
    Studio at(bank, engines(1), grandstand_seats(OvalTrack{}));
    const std::vector<CarNoise> cars{car_at({0.0, 0.0, -7.0}, true)};
    RoundNoise round;
    round.holds = {-1.0};
    const auto run = [&](double seconds) {
        for (double t = 0.0; t < seconds; t += kFrame) {
            at.frame(cars, round);
        }
    };
    const auto plays = [&](const std::string& kind) {
        const MixCue cue = at.frame(cars, round);
        return std::any_of(cue.voices.begin(), cue.voices.end(), [&](const VoiceCue& voice) {
            for (int i = 0; i < std::max(SoundBank::takes(kind), 1); ++i) {
                if (voice.clip == bank->take(kind, i)) {
                    return true;
                }
            }
            return false;
        });
    };
    check(!plays("horn"), "no horn on the grid");
    round.racing = true;
    check(plays("horn") && at.scene.excitement() > 0.5, "the start gets the horn and a cheer");
    run(12.0);
    check(at.scene.excitement() < 0.05, "it calms down again");
    round.holds = {0.0};
    check(plays("crowd_cheer") && at.scene.excitement() > 0.5, "boarding gets a cheer");
    run(8.0);
    round.holds = {0.8};
    run(1.0);
    round.holds = {-1.0};
    check(plays("crowd_gasp"), "losing a leader gets a gasp");
    run(6.0);
    round.finished = true;
    check(plays("horn") && at.scene.excitement() > 0.95, "the win gets the horn and all they have");
    round.finished = round.racing = false;
    run(8.0);
    round.racing = true;
    check(plays("horn"), "so does the next start");
    round.holds.clear();
    run(12.0);
    round.last_lap = 0.9;
    run(8.0);
    check(at.scene.excitement() > 0.75, "the end of a race's last lap leaves them cold");
}

void test_rain(const std::shared_ptr<SoundBank>& bank) {
    const std::vector<float>& noise = bank->find(kRain)->samples;
    double sum = 0.0, most = 0.0, change = 0.0;
    for (std::size_t i = 0; i < noise.size(); ++i) {
        sum += static_cast<double>(noise[i]) * noise[i];
        most = std::max(most, static_cast<double>(std::abs(noise[i])));
        change = std::max(change, static_cast<double>(std::abs(noise[i] - noise[i == 0 ? noise.size() - 1 : i - 1])));
    }
    const double seam = std::abs(noise.front() - noise.back());
    std::printf("rain: %.1f s at %.1f dB, %.2f at most\n", bank->find(kRain)->length(), 10.0 * std::log10(sum / static_cast<double>(noise.size())), most);
    check(most < 1.0 && sum / static_cast<double>(noise.size()) > 1e-4, "rain is silent, or too loud");
    check(seam < change, "there's a click where the rain starts over");

    const auto level = [&](double rain, double water) {
        Studio at(bank, engines(1));
        at.volumes = {1.0, 0.0, 0.0, 1.0, 0.0};
        RoundNoise round;
        round.rain = rain;
        std::vector<CarNoise> cars{car_at({0.0, -1.5, -7.0}, true)};
        cars[0].velocity = {0.0, 0.0, -18.0};
        for (WheelTrace& wheel : cars[0].wheels) {
            wheel = {water >= 0.0, {}, static_cast<int>(vehicle::Surface::Asphalt), 0.02, 0.02, std::max(water, 0.0)};
        }
        for (int i = 0; i < 60 * 3; ++i) {
            at.frame(cars, round);
        }
        return at.level(1.5);
    };
    const double nothing = level(0.0, -1.0), rain = level(1.0, -1.0), dry = level(0.0, 0.0), wet = level(0.0, 0.8);
    std::printf("rain %.1f dB, tyres in the dry %.1f, in the wet %.1f\n", rain, dry, wet);
    check(nothing < -100.0 && rain > -50.0 && rain < -22.0, "rain is at a sensible level");
    check(wet > dry + 3.0 && wet < -16.0, "tyres don't hiss in the wet");
}

// What an arcade race's items sound like: loud enough, clean, and where they are.
void test_items(const std::shared_ptr<SoundBank>& bank) {
    for (const std::string& name : item_noises()) {
        const std::vector<float>& noise = bank->find(name)->samples;
        double most = 0.0, sum = 0.0;
        for (const float each : noise) {
            most = std::max(most, std::abs(static_cast<double>(each)));
            sum += each;
        }
        std::printf("%s: %.2f s\n", name.c_str(), bank->find(name)->length());
        check(most > 0.8 && most < 0.9 && std::abs(sum / static_cast<double>(noise.size())) < 0.02, name + " is off");
        check(std::abs(noise.front()) < 0.1 && std::abs(noise.back()) < 0.01, name + " clicks");
        check(bank->find(name)->length() < 3.0, name + " never ends");
    }
    SoundScene scene(bank, {1.0, 1.0}, {}, 5);
    Ear ear;
    const std::vector<CarNoise> cars{car_at({0.0, 0.0, 0.0}, true), car_at({40.0, 0.0, 0.0})};
    const auto heard = [&](ItemNoise item) {
        RoundNoise round;
        round.items = {item};
        const MixCue cue = scene.update(0.01, ear, cars, round, {});
        const auto clip = bank->find(item.kind);
        for (const VoiceCue& voice : cue.voices) {
            if (voice.clip == clip) {
                return static_cast<double>(voice.heard.left + voice.heard.right);
            }
        }
        return 0.0;
    };
    const double near = heard({"item_bang", {5.0, 0.0, 0.0}, 0.0, -1, false}), far = heard({"item_clang", {90.0, 0.0, 0.0}, 0.0, -1, false});
    check(near > far * 3.0 && far > 0.0, "a bang is as loud from far away");
    check(heard({"item_got_it", {}, 0.0, -1, true}) > 0.3, "you don't hear what you've got");
    check(heard({"item_nitro", {}, 0.0, 1, false}) > 0.0 && heard({"item_hook", {}, 0.0, 17, false}) > 0.0, "nothing from a car");
}

void test_horns(const std::shared_ptr<SoundBank>& bank) {
    for (int i = 1; i < static_cast<int>(Horn::Count); ++i) {
        const std::vector<float>& noise = bank->find(horn_name(static_cast<Horn>(i)))->samples;
        double sum = 0.0, most = 0.0, change = 0.0;
        for (std::size_t k = 0; k < noise.size(); ++k) {
            sum += static_cast<double>(noise[k]) * noise[k];
            most = std::max(most, static_cast<double>(std::abs(noise[k])));
            change = std::max(change, static_cast<double>(std::abs(noise[k] - noise[k == 0 ? noise.size() - 1 : k - 1])));
        }
        const double level = 10.0 * std::log10(sum / static_cast<double>(noise.size()));
        std::printf("horn %d: %.1f dB, %.2f at most\n", i, level, most);
        check(most < 0.9 && level > -14.0 && level < -5.0, "a horn is too soft or too loud");
        check(std::abs(noise.front() - noise.back()) < change, "there's a click where a horn starts over");
    }
    // Pressed for half a second: there at once, over at once, and it doesn't drown the rest.
    Studio at(bank, engines(2));
    RoundNoise round;
    std::vector<CarNoise> cars{car_at({0.0, -1.5, -7.0}, true), car_at({0.0, -1.5, -60.0}, false)};
    MixCue last;
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            last = at.frame(cars, round);
        }
    };
    const auto sounding = [&] {
        return std::count_if(last.voices.begin(), last.voices.end(), [&at](const VoiceCue& voice) { return voice.clip == at.bank->find(horn_name(Horn::Pair)); });
    };
    run(1);
    check(sounding() == 0, "nobody honks by themselves");
    cars[0].horn = Horn::Pair;
    run(3);
    check(sounding() == 1, "the horn's there at once");
    cars[1].horn = Horn::Pair;
    run(3);
    check(sounding() == 2, "somebody else's is heard from 60 m off");
    cars[0].horn = cars[1].horn = Horn::None;
    run(12);
    check(sounding() == 0, "and it stops when it's let go");
    check(horn_of(BodyStyle::Hatch) == Horn::Meep && horn_of(BodyStyle::Muscle) == Horn::Deep && horn_of(BodyStyle::Sedan) == Horn::Pair, "who has which");
}

// In the driver's seat: one's own car as loud as ever, everybody else's behind glass.
void test_inside(const std::shared_ptr<SoundBank>& bank) {
    const auto level = [&](bool inside, bool own) {
        Studio at(bank, engines(1));
        at.volumes.crowd = 0.0;
        at.ear.at = inside || !own ? Vec3{-0.37, 0.4, 0.2} : Vec3{0.0, 2.4, 7.5};
        at.ear.inside = inside;
        std::vector<CarNoise> cars{car_at(own ? Vec3{} : Vec3{4.0, 0.0, -9.0}, own)};
        for (int i = 0; i < 60 * 3; ++i) {
            at.frame(cars);
        }
        return at.level(1.5);
    };
    const double own_out = level(false, true), own_in = level(true, true), other_out = level(false, false), other_in = level(true, false);
    std::printf("your engine from behind %.1f dB, from the seat %.1f; somebody else's %.1f there without a car round it, %.1f with\n", own_out, own_in, other_out, other_in);
    check(std::abs(own_out - own_in) < 4.0, "your own engine is much louder or softer from the seat");
    check(other_in < other_out - 2.5 && other_in > other_out - 12.0, "the others aren't outside");
}

void test_hearing() {
    const Ear ear;
    const Reach reach;
    const Heard near = hear(ear, {0.0, 0.0, -9.0}, 0.0, reach), far = hear(ear, {0.0, 0.0, -90.0}, 0.0, reach);
    check(std::abs(near.left - near.right) < 1e-6 && near.left > far.left * 8.0f, "straight ahead is in the middle, further off is quieter");
    check(far.treble < 0.3f && near.treble > 0.8f, "further off is duller");
    const Heard right = hear(ear, {9.0, 0.0, 0.0}, 0.0, reach);
    check(right.right > right.left * 1.5f && right.left > 0.0f, "to the right is louder there");
    check(hear(ear, {0.0, 0.0, -250.0}, 0.0, reach).left == 0.0f, "out of reach is silent");
    check(std::isfinite(hear(ear, {}, 0.0, reach).left), "on top of the listener");
}

std::vector<CarNoise> pack(int cars, double time) {
    std::vector<CarNoise> out;
    for (int i = 0; i < cars; ++i) {
        CarNoise car = car_at(i == 0 ? Vec3{0.0, -1.5, -7.5} : Vec3{(i % 2 ? 1.0 : -1.0) * (3.0 + i % 3), -1.5, -3.5 - 2.5 * i}, i == 0);
        car.velocity = {0.0, 0.0, -14.0};
        car.rpm = 2600.0 + 900.0 * std::sin(time * 0.7 + i) + 60.0 * i;
        car.throttle = std::sin(time * 0.7 + i) > -0.3 ? 1.0 : 0.0;
        for (WheelTrace& wheel : car.wheels) {
            wheel.slip_ratio = 0.15;
            wheel.slip_angle = 0.14 + 0.1 * std::sin(time + i);
        }
        out.push_back(car);
    }
    return out;
}

// How the desk is set, in dB with everything else turned off.
void test_mix(const std::shared_ptr<SoundBank>& bank) {
    const std::vector<Vec3> seats = grandstand_seats(OvalTrack{});
    const auto alone = [&](double own, double others, double effects, double crowd) {
        Studio at(bank, engines(8), seats);
        at.volumes = {0.8, own, others, effects, crowd};
        at.ear.velocity = {0.0, 0.0, -14.0};
        RoundNoise round;
        round.racing = true;
        for (int i = 0; i < 60 * 14; ++i) {
            at.frame(pack(8, i * kFrame), round);
        }
        return at.level(4.0);
    };
    const double own = alone(1, 0, 0, 0), others = alone(0, 1, 0, 0), effects = alone(0, 0, 1, 0), crowd = alone(0, 0, 0, 1), none = alone(0, 0, 0, 0);
    std::printf("mix: your engine %.1f dB, the pack %.1f, tyres %.1f, crowd %.1f, nothing %.1f\n", own, others, effects, crowd, none);
    check(own > -24.0 && own < -12.0, "your engine is at a sensible level");
    check(own - others > 5.0 && own - others < 18.0, "your engine leads the pack");
    check(effects > -40.0 && effects < own - 3.0, "tyres sit under the engine");
    check(crowd > -55.0 && crowd < own - 6.0, "the crowd is in the background");
    check(none < -100.0, "sliders at nothing are silent");
}

void test_crash(const std::shared_ptr<SoundBank>& bank, const char* out) {
    Studio at(bank, engines(16), grandstand_seats(OvalTrack{}));
    at.volumes.master = 1.0;
    RoundNoise round;
    double before = 0.0, during = 0.0, least = 1.0;
    const auto started = std::chrono::steady_clock::now();
    for (int i = 0; i < 60 * 24; ++i) {
        const double time = i * kFrame;
        round.racing = time > 2.0;
        round.holds = {time > 12.0 ? (time - 12.0) / 10.0 : -1.0};
        round.finished = time > 22.0;
        std::vector<CarNoise> cars = pack(16, time);
        if (i == 60 * 8) {
            before = at.level(0.5);
            cars[0].knocks = {knock(20000.0, 40.0)};
            cars[1].knocks = {knock(20000.0, 40.0)};
            cars[2].knocks = {knock(12000.0, 40.0)};
        }
        at.frame(cars, round);
        if (i == 60 * 8 + 20) {
            during = at.level(0.3);
            least = at.mixer.most_limited();
        }
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    float most = 0.0f;
    bool sane = true;
    for (const float sample : at.heard) {
        most = std::max(most, std::abs(sample));
        sane = sane && std::isfinite(sample);
    }
    std::printf("crash: %.1f dB before, %.1f during; loudest %.2f before the limiter, which took off %.1f dB; 16 engines cost %.1f%% of one core\n",
                before, during, at.mixer.peak(), -20.0 * std::log10(least), took / 24.0 * 100.0);
    check(sane, "every sample is a number");
    check(most <= 0.892f && most > 0.5f, "loud, but it never clips");
    check(during > before + 6.0, "a wreck punches through a full pack");
    check(took < 24.0 * 0.6, "it keeps up with time to spare");
    if (out) {
        std::ofstream file(out, std::ios::binary);
        const auto bytes = static_cast<std::uint32_t>(at.heard.size() * 2);
        const auto put = [&file](std::uint32_t value, int size) {
            for (int i = 0; i < size; ++i) {
                file.put(static_cast<char>(value >> (8 * i)));
            }
        };
        file << "RIFF";
        put(36 + bytes, 4);
        file << "WAVEfmt ";
        put(16, 4), put(1, 2), put(2, 2), put(kRate, 4), put(kRate * 4, 4), put(4, 2), put(16, 2);
        file << "data";
        put(bytes, 4);
        for (const float sample : at.heard) {
            put(static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(sample * 32767.0f))), 2);
        }
    }
}

void test_empty() {
    Studio at(std::make_shared<SoundBank>(), engines(2), {{0.0, 0.0, 0.0}});
    std::vector<CarNoise> cars = pack(2, 0.0);
    cars[0].knocks = {knock(20000.0, 40.0)};
    cars[1].alive = false;
    RoundNoise round;
    round.racing = true;
    for (int i = 0; i < 30; ++i) {
        at.frame(cars, round);
    }
    check(at.level(0.1) > -60.0, "engines run without any recordings");
    Clip clip;
    const std::uint8_t junk[] = "RIFF\xff\xff\xff\xffWAVEfmt \xff\xff\xff\xff";
    check(!read_wav(junk, sizeof(junk), clip) && !read_wav(junk, 3, clip), "junk isn't a recording");
}

}  // namespace

int main(int argc, char** argv) {
    const std::shared_ptr<SoundBank> bank = load_bank();
    test_engines();
    test_gas();
    test_redlines();
    test_load();
    test_load_and_damage();
    test_hits();
    test_hearing();
    test_contacts(bank);
    test_rain(bank);
    test_horns(bank);
    test_items(bank);
    test_inside(bank);
    test_crowd(bank);
    test_mix(bank);
    test_crash(bank, argc > 1 ? argv[1] : nullptr);
    test_empty();
    std::printf(failures ? "%d sound checks failed\n" : "all sound checks passed\n", failures);
    return failures ? 1 : 0;
}
