// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "dh/audio/engine_synth.hpp"
#include "dh/port/gas_engine.hpp"
#include "dh/port/vec.hpp"

namespace dh::port {

// The game's own mixer: everything heard goes through here and comes out as
// one stereo stream, so the balance is the Godot game's and can be measured
// without an engine. Same buses, trims, ducking and limiter as
// game/scripts/autoload/settings.gd.

// One recording, mono, samples in -1..1.
struct Clip {
    std::vector<float> samples;
    double rate = 44100.0;

    double length() const { return samples.empty() ? 0.0 : samples.size() / rate; }
};
// From a 16-bit PCM WAV file. Several channels are mixed to one. False if it isn't one.
bool read_wav(const std::uint8_t* data, std::size_t size, Clip& out);

enum class Bus : int { Engines, Pack, Effects, Impacts, Crowd, Count };
constexpr int kBusCount = static_cast<int>(Bus::Count);

// Who's listening, and from where.
struct Ear {
    Vec3 at;
    Vec3 right{1.0, 0.0, 0.0};
    Vec3 velocity;
    bool inside = false;  // your own car, with its windows up
};

// How a sound carries: Godot's inverse distance model.
struct Reach {
    double unit = 9.0;          // m at which it's as loud as it says
    double farthest = 200.0;    // m
    double loudest_db = 20.0;
    double dull_hz = 9000.0;    // distance takes the edge off above this...
    double dull_db = -18.0;     // ...by up to this much
};
struct Heard {
    float left = 0.0f;
    float right = 0.0f;
    float treble = 1.0f;  // what's left above dull_hz
};
Heard hear(const Ear& ear, const Vec3& source, double db, const Reach& reach);
double db_to_gain(double db);

// What should be sounding right now. A recording keeps playing for as long as
// it's in every cue; the first time it isn't, it fades out.
struct VoiceCue {
    std::uint32_t id = 0;
    std::shared_ptr<const Clip> clip;
    bool loop = false;
    Bus bus = Bus::Effects;
    Heard heard;
    float dull_hz = 9000.0f;
    float pitch = 1.0f;
    float start = 0.0f;  // 0..1 of its length, only when it begins
};
struct EngineCue {
    float rpm = 0.0f;  // below 100 it's off
    float throttle = 0.0f;
    float roughness = 0.0f;
    Heard heard;
    float own = 0.0f;  // 1 = the car you're in, 0 = one of the pack
    bool close = false;  // near enough to be worth a GasEngine
};
struct MixCue {
    std::vector<VoiceCue> voices;
    std::vector<EngineCue> engines;
    std::array<float, kBusCount> levels{1.0f, 1.0f, 1.0f, 1.0f, 1.0f};  // gain
    float master = 1.0f;
};

// A car's engine and exhaust, from afar and from close up, and its revs
// against the simulated ones.
struct EngineMake {
    EngineVoice voice;
    GasSpec gas;
    double gearing = 1.0;
};

class Mixer {
public:
    // Before anything plays.
    void prepare(double rate, const std::vector<EngineMake>& engines);

    void cue(MixCue next);                   // the game's thread
    void render(float* stereo, int frames);  // the sound thread; never waits for long

    // Loudest sample so far, before the limiter, and how far down that had to
    // turn things at most (gain).
    double peak() const { return peak_; }
    double most_limited() const { return least_gain_; }

private:
    static constexpr int kChunk = 256;

    struct Shelf {  // one pole
        float low = 0.0f;
        float treble = 1.0f;
        float step(float x, float k, float want, float glide) {
            treble += (want - treble) * glide;
            low += (x - low) * k;
            return low + (x - low) * treble;
        }
    };
    struct Voice {
        VoiceCue cue;
        bool used = false;
        bool wanted = false;
        bool over = false;  // played to its end, but still cued
        double at = 0.0;    // samples into the clip
        float left = 0.0f, right = 0.0f;
        Shelf shelf;
    };
    struct Engine {
        std::unique_ptr<EngineSynth> synth;
        std::unique_ptr<GasEngine> gas;
        float close = 0.0f;  // 0 = all synth, 1 = all gas
        EngineCue cue;
        float left = 0.0f, right = 0.0f, own = 0.0f;
        Shelf shelf;
    };
    struct Biquad {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1 = 0.0, z2 = 0.0;
        float process(float x);
    };
    static Biquad low_pass(double hz, double rate);
    static Biquad high_pass(double hz, double rate);

    void take_cue();
    void render_chunk(float* stereo, int frames);
    void play(Voice& voice, int frames);
    void run(Engine& engine, int frames);
    float* bus(Bus which) { return buses_[static_cast<std::size_t>(which)].data(); }

    double rate_ = 48000.0;
    std::vector<Engine> engines_;
    std::array<Voice, 160> voices_;
    std::array<std::array<float, kChunk * 2>, kBusCount> buses_{};
    std::array<float, kChunk> scratch_{}, gas_{};
    std::array<float, kBusCount> levels_{};
    std::array<float, kBusCount> levels_wanted_{};
    float master_ = 0.0f, master_wanted_ = 0.0f;
    float glide_ = 0.01f;

    // The rest of the pack loses its rasp, which is what piles up into a buzz,
    // and leaves the lowest octave to your own car.
    std::array<Biquad, 2> soften_, thin_;
    // Engines and crowd duck under a crash.
    double duck_db_ = 0.0, duck_attack_ = 0.0, duck_release_ = 0.0;
    // Looks a moment ahead, so nothing ever clips.
    std::vector<float> ahead_;
    std::size_t ahead_at_ = 0;
    float limit_ = 1.0f, limit_attack_ = 0.0f, limit_release_ = 0.0f;
    std::atomic<double> peak_{0.0}, least_gain_{1.0};

    std::mutex lock_;  // of the next two
    MixCue next_;
    bool fresh_ = false;
    MixCue now_;  // swapped with next_, so nothing is freed on the sound thread
};

}  // namespace dh::port
