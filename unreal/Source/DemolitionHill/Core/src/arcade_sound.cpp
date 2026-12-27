// SPDX-License-Identifier: GPL-3.0-or-later
// What the arcade items sound like, made from tones, noise and envelopes. After
// scripts/build-arcade-sounds.py of Jim Smith's Demolition Hill (github.com/benzmac16v/demolition-hill,
// GPL-3.0-or-later).
#include <algorithm>
#include <cmath>
#include <functional>

#include "dh/port/car_specs.hpp"
#include "dh/port/sound.hpp"

namespace dh::port {
namespace {

using Samples = std::vector<double>;
using Curve = std::function<double(double)>;  // of the seconds since it began

const double kRate = Clip().rate;

std::size_t length(double seconds) { return static_cast<std::size_t>(seconds * kRate); }

Samples make(double seconds, const Curve& f) {
    Samples out(length(seconds));
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = f(static_cast<double>(i) / kRate);
    }
    return out;
}

// White noise between two frequencies.
Samples noise(Dice& dice, double seconds, const Curve& low, const Curve& high) {
    double a = 0.0, b = 0.0;
    return make(seconds, [&](double t) {
        a += (dice.roll(-1.0, 1.0) - a) * (1.0 - std::exp(-2.0 * kPi * high(t) / kRate));
        b += (a - b) * (1.0 - std::exp(-2.0 * kPi * low(t) / kRate));
        return a - b;
    });
}
Samples noise(Dice& dice, double seconds, double low, double high) {
    return noise(dice, seconds, [low](double) { return low; }, [high](double) { return high; });
}

Samples shaped(Samples x, const Curve& envelope) {
    for (std::size_t i = 0; i < x.size(); ++i) {
        x[i] *= envelope(static_cast<double>(i) / kRate);
    }
    return x;
}

Samples level(Samples x, double to) {
    double top = 1e-9;
    for (const double v : x) {
        top = std::max(top, std::abs(v));
    }
    for (double& v : x) {
        v *= to / top;
    }
    return x;
}

void add(Samples& to, const Samples& x, double after = 0.0) {
    const std::size_t from = length(after);
    to.resize(std::max(to.size(), from + x.size()));
    for (std::size_t i = 0; i < x.size(); ++i) {
        to[from + i] += x[i];
    }
}

Curve hit(double decay, double attack = 600.0) {
    return [=](double t) { return std::exp(-t * decay) * (1.0 - std::exp(-t * attack)); };
}

// A sine whose pitch follows hz.
Samples sweep(double seconds, const Curve& hz) {
    double phase = 0.0;
    return make(seconds, [&](double t) {
        phase += 2.0 * kPi * hz(t) / kRate;
        return std::sin(phase);
    });
}

Samples bell(double hz, double seconds, double decay) {
    return make(seconds, [=](double t) {
        return hit(decay)(t) * (std::sin(2.0 * kPi * hz * t) + 0.35 * std::sin(2.0 * kPi * hz * 2.76 * t) * std::exp(-t * 9.0));
    });
}

Samples crate(Dice& dice) {
    struct Crack {
        double after, low, high, decay;
    };
    Samples out;
    for (const Crack& it : {Crack{0.0, 300, 3500, 22}, {0.035, 500, 5200, 30}, {0.08, 250, 2600, 24}, {0.15, 700, 4200, 40}}) {
        add(out, level(shaped(noise(dice, 0.35, it.low, it.high), hit(it.decay)), 0.8), it.after);
    }
    return out;
}

Samples thrown(Dice& dice) {
    const auto swing = [](double t) { return std::sin(std::min(t / 0.35, 1.0) * kPi); };
    return shaped(noise(dice, 0.35, [=](double t) { return 300.0 + 900.0 * swing(t); }, [=](double t) { return 700.0 + 2600.0 * swing(t); }), [=](double t) { return swing(t) * swing(t); });
}

Samples clang(Dice& dice) {
    constexpr double kModes[][2] = {{410, 7}, {873, 9}, {1390, 11}, {2210, 14}, {3170, 20}, {4530, 30}};
    Samples out = level(make(0.8, [&](double t) {
        double all = 0.0;
        for (int k = 0; k < 6; ++k) {
            all += std::sin(2.0 * kPi * kModes[k][0] * t + k) * std::exp(-t * kModes[k][1]) / (1.0 + k * 0.4);
        }
        return all;
    }), 0.8);
    add(out, level(shaped(noise(dice, 0.08, 900, 9000), hit(60)), 0.7));
    return out;
}

Samples bang(Dice& dice) {
    Samples out = level(shaped(sweep(1.6, [](double t) { return 38.0 + 90.0 * std::exp(-t * 16.0); }), hit(4.0)), 0.8);
    add(out, level(shaped(noise(dice, 1.6, [](double) { return 60.0; }, [](double t) { return 300.0 + 7000.0 * std::exp(-t * 9.0); }), hit(4.5)), 0.9));
    for (double& v : out) {
        v = std::tanh(2.2 * v);
    }
    return out;
}

Samples nitro(Dice& dice) {
    const Curve burn = [](double t) { return (1.0 - std::exp(-t * 14.0)) * std::exp(-std::max(t - 1.3, 0.0) * 4.5); };
    Samples out = level(shaped(noise(dice, 2.2, [](double t) { return 250.0 + 500.0 * std::min(t, 1.0); }, [](double t) { return 1800.0 + 3500.0 * std::min(t * 1.6, 1.0); }), burn), 0.7);
    add(out, level(shaped(noise(dice, 2.2, 40, 260), burn), 0.6));
    return out;
}

Samples spill(Dice& dice) {
    Samples gulps;
    for (int k = 0; k < 7; ++k) {
        const double after = 0.02 + k * 0.075 + dice.roll(0.0, 0.02), base = dice.roll(170.0, 330.0);
        add(gulps, shaped(sweep(0.12, [base](double t) { return base * (1.0 + 5.0 * t); }), hit(30, 200)), after);
    }
    Samples out = level(gulps, 0.6);
    add(out, level(shaped(noise(dice, 0.6, 200, 1700), hit(9, 80)), 0.55));
    return out;
}

Samples hook(Dice& dice) {
    Samples out = level(shaped(noise(dice, 0.25, 500, 3000), hit(18)), 0.6);
    for (int k = 0; k < 13; ++k) {
        add(out, level(shaped(noise(dice, 0.02, 1500, 7000), hit(220)), 0.5), 0.12 + k * 0.045);
    }
    return out;
}

}  // namespace

const std::vector<std::string>& item_noises() {
    static const std::vector<std::string> all{"item_crate", "item_tick", "item_got_it", "item_throw", "item_clang", "item_bang", "item_nitro", "item_spill", "item_hook"};
    return all;
}

Clip item_noise(const std::string& name) {
    Dice dice{4u * 2654435761u | 1u};
    Samples made;
    if (name == "item_crate") {
        made = crate(dice);
    } else if (name == "item_tick") {
        made = bell(1180.0, 0.07, 70.0);
    } else if (name == "item_got_it") {
        made = bell(784.0, 0.55, 9.0);
        add(made, bell(1175.0, 0.47, 9.0), 0.08);
    } else if (name == "item_throw") {
        made = thrown(dice);
    } else if (name == "item_clang") {
        made = clang(dice);
    } else if (name == "item_bang") {
        made = bang(dice);
    } else if (name == "item_nitro") {
        made = nitro(dice);
    } else if (name == "item_spill") {
        made = spill(dice);
    } else if (name == "item_hook") {
        made = hook(dice);
    }
    made = level(std::move(made), 0.85);
    const std::size_t fade = std::min(length(0.03), made.size() / 3);
    for (std::size_t i = 0; i < fade; ++i) {
        made[made.size() - 1 - i] *= static_cast<double>(i) / static_cast<double>(fade);
    }
    const std::size_t rise = length(0.0015);
    for (std::size_t i = 0; i < rise; ++i) {
        made[i] *= static_cast<double>(i) / static_cast<double>(rise);
    }
    Clip out;
    out.samples.reserve(made.size());
    for (const double v : made) {
        out.samples.push_back(static_cast<float>(v));
    }
    return out;
}

}  // namespace dh::port
