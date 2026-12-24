// SPDX-License-Identifier: GPL-3.0-or-later
#include "dh/port/mixer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dh::port {

namespace {

constexpr double kPanning = 0.5;  // Godot's default strength
constexpr double kGlideSeconds = 0.008;
constexpr double kPackLowPass = 1600.0;
constexpr double kPackHighPass = 90.0;
constexpr double kDuckThresholdDb = -12.0;
constexpr double kDuckRatio = 2.0;
constexpr double kDuckSlope = 2.08136898;  // Godot's compressor counts a dB over double
constexpr double kDuckMostDb = 12.0;
constexpr double kDuckAttack = 0.002;
constexpr double kDuckRelease = 0.22;
constexpr double kCeiling = 0.891;  // -1 dB
constexpr double kLookAhead = 0.004;
constexpr double kLimitRelease = 0.12;

float glide_for(double seconds, double rate) {
    return static_cast<float>(1.0 - std::exp(-1.0 / (seconds * rate)));
}

std::uint32_t u32(const std::uint8_t* at) {
    return at[0] | (at[1] << 8) | (at[2] << 16) | (static_cast<std::uint32_t>(at[3]) << 24);
}
std::uint16_t u16(const std::uint8_t* at) {
    return static_cast<std::uint16_t>(at[0] | (at[1] << 8));
}

}  // namespace

bool read_wav(const std::uint8_t* data, std::size_t size, Clip& out) {
    if (size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) {
        return false;
    }
    int channels = 0;
    for (std::size_t at = 12; at + 8 <= size;) {
        const std::size_t length = std::min<std::size_t>(u32(data + at + 4), size - at - 8);
        const std::uint8_t* body = data + at + 8;
        if (std::memcmp(data + at, "fmt ", 4) == 0 && length >= 16) {
            channels = u16(body + 2);
            out.rate = u32(body + 4);
            const int format = u16(body);
            if ((format != 1 && format != 0xfffe) || u16(body + 14) != 16) {
                return false;
            }
        } else if (std::memcmp(data + at, "data", 4) == 0 && channels > 0 && out.rate > 0.0) {
            const std::size_t frames = length / (2 * static_cast<std::size_t>(channels));
            out.samples.assign(frames, 0.0f);
            for (std::size_t i = 0; i < frames; ++i) {
                for (int c = 0; c < channels; ++c) {
                    const auto value = static_cast<std::int16_t>(u16(body + 2 * (i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c))));
                    out.samples[i] += value / 32768.0f / static_cast<float>(channels);
                }
            }
            return frames > 0;
        }
        at += 8 + length + (length & 1);
    }
    return false;
}

double db_to_gain(double db) {
    return std::pow(10.0, db / 20.0);
}

Heard hear(const Ear& ear, const Vec3& source, double db, const Reach& reach) {
    const Vec3 to = source - ear.at;
    const double distance = to.length();
    const double near_db = 20.0 * std::log10(1.0 / (distance / reach.unit + 1e-5)) + db;
    double gain = db_to_gain(std::min(near_db, reach.loudest_db));
    gain *= std::max(0.0, 1.0 - distance / reach.farthest);
    // Equal power, and never all the way to one side.
    const double weak = (1.0 - kPanning) * (1.0 - kPanning);
    const double flat = std::hypot(to.x, to.z);
    const double side = flat > 0.01 ? std::clamp(to.dot(ear.right) / flat, -1.0, 1.0) * (1.0 - weak) / (1.0 + weak) : 0.0;
    Heard out;
    out.left = static_cast<float>(gain * std::sqrt((1.0 - side) * 0.5));
    out.right = static_cast<float>(gain * std::sqrt((1.0 + side) * 0.5));
    out.treble = static_cast<float>(db_to_gain((1.0 - std::min(1.0, gain)) * reach.dull_db));
    return out;
}

float Mixer::Biquad::process(float x) {
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return static_cast<float>(y);
}

Mixer::Biquad Mixer::low_pass(double hz, double rate) {
    const double w = 2.0 * kPi * hz / rate, c = std::cos(w), alpha = std::sin(w) / std::sqrt(2.0), a0 = 1.0 + alpha;
    return {(1.0 - c) * 0.5 / a0, (1.0 - c) / a0, (1.0 - c) * 0.5 / a0, -2.0 * c / a0, (1.0 - alpha) / a0};
}

Mixer::Biquad Mixer::high_pass(double hz, double rate) {
    const double w = 2.0 * kPi * hz / rate, c = std::cos(w), alpha = std::sin(w) / std::sqrt(2.0), a0 = 1.0 + alpha;
    return {(1.0 + c) * 0.5 / a0, -(1.0 + c) / a0, (1.0 + c) * 0.5 / a0, -2.0 * c / a0, (1.0 - alpha) / a0};
}

void Mixer::prepare(double rate, const std::vector<EngineMake>& engines) {
    rate_ = rate;
    engines_.clear();
    for (const EngineMake& make : engines) {
        Engine& engine = engines_.emplace_back();
        engine.synth = std::make_unique<EngineSynth>(make.voice, rate);
        engine.gas = std::make_unique<GasEngine>(make.gas, rate);
    }
    glide_ = glide_for(kGlideSeconds, rate);
    soften_.fill(low_pass(kPackLowPass, rate));
    thin_.fill(high_pass(kPackHighPass, rate));
    duck_attack_ = std::exp(-1.0 / (kDuckAttack * rate));
    duck_release_ = std::exp(-1.0 / (kDuckRelease * rate));
    ahead_.assign(static_cast<std::size_t>(kLookAhead * rate) * 2, 0.0f);
    limit_attack_ = glide_for(kLookAhead / 5.0, rate);
    limit_release_ = glide_for(kLimitRelease, rate);
}

void Mixer::cue(MixCue next) {
    std::lock_guard<std::mutex> hold(lock_);
    std::swap(next_, next);
    fresh_ = true;
}  // what was there before goes here, on the game's thread

void Mixer::take_cue() {
    {
        std::unique_lock<std::mutex> hold(lock_, std::try_to_lock);
        if (!hold.owns_lock() || !fresh_) {
            return;
        }
        std::swap(now_, next_);
        fresh_ = false;
    }
    for (Voice& voice : voices_) {
        voice.wanted = false;
    }
    for (VoiceCue& cue : now_.voices) {
        Voice* mine = nullptr;
        Voice* empty = nullptr;
        for (Voice& voice : voices_) {
            if (voice.used && voice.cue.id == cue.id) {
                mine = &voice;
                break;
            }
            if (!voice.used && !empty) {
                empty = &voice;
            }
        }
        if (!mine) {
            if (!empty || !cue.clip || cue.clip->samples.empty()) {
                continue;
            }
            mine = empty;
            mine->used = true;
            mine->over = false;
            mine->at = cue.start * static_cast<double>(cue.clip->samples.size() - 1);
            // A bang starts at full strength; a loop slides in.
            mine->left = cue.loop ? 0.0f : cue.heard.left;
            mine->right = cue.loop ? 0.0f : cue.heard.right;
            mine->shelf = {0.0f, cue.heard.treble};
        }
        mine->wanted = true;
        std::swap(mine->cue, cue);  // the old clip goes back with the cue
    }
    for (std::size_t i = 0; i < engines_.size() && i < now_.engines.size(); ++i) {
        engines_[i].cue = now_.engines[i];
    }
    levels_wanted_ = now_.levels;
    master_wanted_ = now_.master;
}

void Mixer::play(Voice& voice, int frames) {
    float* out = bus(voice.cue.bus);
    const std::vector<float>& from = voice.cue.clip->samples;
    const double length = static_cast<double>(from.size());
    const double step = voice.cue.pitch * voice.cue.clip->rate / rate_;
    const float want_left = voice.wanted ? voice.cue.heard.left : 0.0f;
    const float want_right = voice.wanted ? voice.cue.heard.right : 0.0f;
    const float k = glide_for(1.0 / (2.0 * kPi * voice.cue.dull_hz), rate_);
    for (int i = 0; i < frames && !voice.over; ++i) {
        const auto whole = static_cast<std::size_t>(voice.at);
        const std::size_t after = whole + 1 < from.size() ? whole + 1 : (voice.cue.loop ? 0 : whole);
        const float part = static_cast<float>(voice.at - static_cast<double>(whole));
        const float x = voice.shelf.step(from[whole] + (from[after] - from[whole]) * part, k, voice.cue.heard.treble, glide_);
        voice.left += (want_left - voice.left) * glide_;
        voice.right += (want_right - voice.right) * glide_;
        out[i * 2] += x * voice.left;
        out[i * 2 + 1] += x * voice.right;
        voice.at += step;
        if (voice.at >= length) {
            if (voice.cue.loop) {
                voice.at = std::fmod(voice.at, length);
            } else {
                voice.over = true;
            }
        }
    }
    if (!voice.wanted && (voice.over || std::max(voice.left, voice.right) < 0.0005f)) {
        voice.used = false;
    }
}

void Mixer::run(Engine& engine, int frames) {
    const bool heard = std::max({engine.left, engine.right, engine.cue.heard.left, engine.cue.heard.right}) > 0.0005f;
    if (!heard) {
        engine.close = 0.0f;
        return;
    }
    const float close = engine.cue.close ? 1.0f : 0.0f;
    const bool synth = close < 1.0f || engine.close < 0.999f, gas = close > 0.0f || engine.close > 0.001f;
    const auto tell = [&engine](auto& to) {
        to.set_rpm(engine.cue.rpm);
        to.set_throttle(engine.cue.throttle);
        to.set_roughness(engine.cue.roughness);
    };
    if (synth) {
        tell(*engine.synth);
        engine.synth->render(scratch_.data(), frames);
    }
    if (gas) {
        tell(*engine.gas);
        if (engine.close <= 0.001f) {
            engine.gas->wake();
        }
        engine.gas->render(gas_.data(), frames);
    }
    if (synth && gas) {
        for (int i = 0; i < frames; ++i) {
            engine.close += (close - engine.close) * glide_ * 0.1f;
            float& x = scratch_[static_cast<std::size_t>(i)];
            x += (gas_[static_cast<std::size_t>(i)] - x) * engine.close;
        }
    } else {
        engine.close = close;
        if (gas) {
            scratch_ = gas_;
        }
    }
    float* own = bus(Bus::Engines);
    float* pack = bus(Bus::Pack);
    const float k = glide_for(1.0 / (2.0 * kPi * 9000.0), rate_);
    for (int i = 0; i < frames; ++i) {
        engine.left += (engine.cue.heard.left - engine.left) * glide_;
        engine.right += (engine.cue.heard.right - engine.right) * glide_;
        engine.own += (engine.cue.own - engine.own) * glide_ * 0.1f;
        const float x = engine.shelf.step(scratch_[static_cast<std::size_t>(i)], k, engine.cue.heard.treble, glide_);
        own[i * 2] += x * engine.left * engine.own;
        own[i * 2 + 1] += x * engine.right * engine.own;
        pack[i * 2] += x * engine.left * (1.0f - engine.own);
        pack[i * 2 + 1] += x * engine.right * (1.0f - engine.own);
    }
}

void Mixer::render_chunk(float* stereo, int frames) {
    for (auto& each : buses_) {
        each.fill(0.0f);
    }
    for (Voice& voice : voices_) {
        if (voice.used) {
            play(voice, frames);
        }
    }
    for (Engine& engine : engines_) {
        run(engine, frames);
    }
    const auto level = [this](Bus which) -> float& { return levels_[static_cast<std::size_t>(which)]; };
    for (int i = 0; i < frames; ++i) {
        for (std::size_t b = 0; b < levels_.size(); ++b) {
            levels_[b] += (levels_wanted_[b] - levels_[b]) * glide_;
        }
        master_ += (master_wanted_ - master_) * glide_ * 0.2f;
        const float* hits = bus(Bus::Impacts) + i * 2;
        const double loud = std::max(std::abs(hits[0]), std::abs(hits[1])) * level(Bus::Impacts);
        const double over = std::clamp((20.0 * std::log10(loud + 1e-9) - kDuckThresholdDb) * kDuckSlope, 0.0, kDuckMostDb * 2.0);
        const double pace = over > duck_db_ ? duck_attack_ : duck_release_;
        duck_db_ = over + pace * (duck_db_ - over);
        const float duck = duck_db_ > 0.01 ? static_cast<float>(db_to_gain(-duck_db_ * (1.0 - 1.0 / kDuckRatio))) : 1.0f;
        float side[2];
        for (int c = 0; c < 2; ++c) {
            const std::size_t at = static_cast<std::size_t>(i * 2 + c);
            const auto channel = static_cast<std::size_t>(c);
            const float pack = thin_[channel].process(soften_[channel].process(bus(Bus::Pack)[at]));
            side[c] = (bus(Bus::Engines)[at] * level(Bus::Engines) + pack * level(Bus::Pack) + bus(Bus::Crowd)[at] * level(Bus::Crowd)) * duck +
                      bus(Bus::Effects)[at] * level(Bus::Effects) + bus(Bus::Impacts)[at] * level(Bus::Impacts);
            side[c] *= master_;
        }
        const float most = std::max(std::abs(side[0]), std::abs(side[1]));
        peak_ = std::max(peak_.load(), static_cast<double>(most));
        const float want = most > kCeiling ? static_cast<float>(kCeiling) / most : 1.0f;
        limit_ += (want - limit_) * (want < limit_ ? limit_attack_ : limit_release_);
        least_gain_ = std::min(least_gain_.load(), static_cast<double>(limit_));
        for (int c = 0; c < 2; ++c) {
            float& waiting = ahead_[ahead_at_ + static_cast<std::size_t>(c)];
            stereo[i * 2 + c] = std::clamp(waiting * limit_, -static_cast<float>(kCeiling), static_cast<float>(kCeiling));
            waiting = side[c];
        }
        ahead_at_ = (ahead_at_ + 2) % ahead_.size();
    }
}

void Mixer::render(float* stereo, int frames) {
    if (ahead_.empty()) {
        std::fill(stereo, stereo + frames * 2, 0.0f);
        return;
    }
    take_cue();
    for (int done = 0; done < frames; done += kChunk) {
        render_chunk(stereo + done * 2, std::min(kChunk, frames - done));
    }
}

}  // namespace dh::port
