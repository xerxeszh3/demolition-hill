// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
//
// The physics here is adapted from "Firing Order" by Meenic,
// https://github.com/Meenic/firing-order, under this licence:
//
//   MIT License
//
//   Copyright (c) 2026 Meenic
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy
//   of this software and associated documentation files (the "Software"), to deal
//   in the Software without restriction, including without limitation the rights
//   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
//   copies of the Software, and to permit persons to whom the Software is
//   furnished to do so, subject to the following conditions:
//
//   The above copyright notice and this permission notice shall be included in all
//   copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
//   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
//   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
//   SOFTWARE.
#include "dh/port/gas_engine.hpp"

#include <algorithm>
#include <cmath>

#include "dh/port/vec.hpp"

namespace dh::port {

namespace {

constexpr double kAir = 101325.0;  // Pa
constexpr double kGas = 287.0;     // J/(kg K)
constexpr double kGamma = 1.33;
constexpr double kExhaustSound = 575.0, kExhaustDensity = 0.40;
constexpr double kIntakeSound = 345.0, kIntakeDensity = 1.19;
constexpr double kExhaustHeat = 850.0;  // K
constexpr double kIdlePressure = 0.38;  // of the air's, in the manifold
// As loud as EngineSynth, flat out and at idle.
constexpr double kOutput = 0.24;
constexpr double kSquash = 0.65;  // so idle can be heard and full throttle doesn't clip
// The cylinders suck and pop nearly as loud as they burn. Off the throttle
// you should hear that you're off it.
constexpr double kLifted = 0.72;

double smooth(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

}  // namespace

// --- Small parts ----------------------------------------------------------------

std::uint32_t GasEngine::next() {
    dice_ ^= dice_ << 13;
    dice_ ^= dice_ >> 17;
    dice_ ^= dice_ << 5;
    return dice_;
}

double GasEngine::Biquad::run(double x) {
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
}

GasEngine::OnePole GasEngine::pole(double hz) const {
    return {1.0 - std::exp(-2.0 * kPi * hz * dt_), 0.0};
}

GasEngine::Biquad GasEngine::band(double hz, double q) const {
    const double w = 2.0 * kPi * hz * dt_, alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
    return {alpha / a0, 0.0, -alpha / a0, -2.0 * std::cos(w) / a0, (1.0 - alpha) / a0};
}

void GasEngine::Delay::size(double most) {
    std::size_t n = 16;
    while (n < static_cast<std::size_t>(most) + 8) {
        n <<= 1;
    }
    samples.assign(n, 0.0f);
    mask = n - 1;
}

double GasEngine::Delay::read(double ago) const {
    const auto whole = static_cast<std::size_t>(ago);
    const double part = ago - static_cast<double>(whole);
    return samples[(at - whole) & mask] * (1.0 - part) + samples[(at - whole - 1) & mask] * part;
}

GasEngine::Pipe GasEngine::pipe(double length, double area, double sound, double density, double loss_hz, double gain, double steep) const {
    Pipe out;
    out.impedance = density * sound / area;
    out.admittance = 1.0 / out.impedance;
    out.travel = std::max(3.0, length / sound * rate_);
    out.away.size(out.travel * 1.5 + 8.0);
    out.back.size(out.travel * 1.5 + 8.0);
    out.away_loss = out.back_loss = pole(loss_hz);
    out.gain = gain;
    out.steep = steep;
    return out;
}

void GasEngine::Pipe::arrive(double speed) {
    const double takes = travel / speed;  // hot gas is faster
    // Crests catch up with troughs and form shock fronts.
    front += 0.25 * (std::clamp(at_end * 8.9e-6 * steep, -0.14, 0.14) - front);
    at_end = away_loss.low(away.read(std::max(1.0, takes * (1.0 - front)))) * gain;
    at_start = back_loss.low(back.read(std::max(1.0, takes))) * gain;
}

// --- Building it ------------------------------------------------------------------

GasEngine::GasEngine(const GasSpec& spec, double sample_rate)
    : spec_(spec), dt_(0.5 / sample_rate), rate_(sample_rate * 2.0), dice_(spec.seed | 1u), plenum_pressure_(kAir) {
    const int n = spec_.cylinders;
    swept_ = spec_.litres * 1e-3 / n;
    clearance_ = swept_ / (spec_.compression - 1.0);
    const double bore = std::cbrt(4.0 * swept_ * spec_.bore_stroke / kPi);
    piston_ = kPi * bore * bore / 4.0;
    crank_ = swept_ / piston_ / 2.0;
    rod_ = crank_ * 2.0 * 1.7;
    exhaust_area_ = 0.120 * piston_;
    intake_area_ = 0.155 * piston_;
    throttle_area_ = 0.085 * piston_ * n;
    plenum_ = (spec_.diesel ? 6.0 : 3.0) * 1e-3;
    full_flow_ = spec_.litres * 1e-3 * 1.1 * spec_.redline / 120.0 * 0.42;

    // 1-8-4-3-6-5-7-2: each bank fires unevenly, and that is the burble.
    static constexpr int kV8Banks[] = {0, 1, 1, 0, 1, 0, 0, 1};
    banks_.resize(n == 8 ? 2 : 1);
    const double header_area = kPi * spec_.header_bore * spec_.header_bore / 4.0;
    cylinders_.resize(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        Cylinder& c = cylinders_[static_cast<std::size_t>(i)];
        c.fires_at = i * 720.0 / n;
        c.bank = n == 8 ? kV8Banks[i] : 0;
        c.strength = 1.0 + 0.012 * either();
        c.volume = volume(0.0);
        c.pressure = kAir;
        c.mass = kAir * c.volume / (kGas * c.heat);
        const double length = spec_.headers[static_cast<std::size_t>(i) % spec_.headers.size()] * (1.0 + 0.004 * either());
        c.header = pipe(length, header_area, kExhaustSound * 1.06, kExhaustDensity, 14000.0, 0.985, spec_.steep);
        c.runner = pipe(0.32 * (1.0 + 0.008 * either()), 0.28 * piston_, kIntakeSound, kIntakeDensity, 6500.0, 1.0, 0.0);
    }
    for (std::size_t b = 0; b < banks_.size(); ++b) {
        Bank& bank = banks_[b];
        for (const GasPipe& each : spec_.exhaust) {
            // A little longer on one side, so the two tips aren't clones.
            bank.pipes.push_back(pipe(each.length * (1.0 + 0.035 * static_cast<double>(b) / static_cast<double>(banks_.size())),
                                      kPi * each.bore * each.bore / 4.0, kExhaustSound * 0.95, kExhaustDensity, each.loss_hz, each.gain, spec_.steep));
        }
        bank.tip = pole(std::clamp(0.18 * kExhaustSound / (spec_.exhaust.back().bore / 2.0), 800.0, 9000.0));
        bank.hiss_low = pole(3200.0);
        bank.hiss_high = pole(260.0);
        bank.air = pole(11000.0);
    }
    const double duct_area = throttle_area_ * 1.7;
    duct_ = pipe(0.45, duct_area, kIntakeSound, kIntakeDensity, 7000.0, 0.97, 0.0);
    duct_tip_ = pole(std::clamp(0.18 * kIntakeSound / std::sqrt(duct_area / kPi), 500.0, 6000.0));
    inlet_hiss_ = pole(3500.0);
    for (std::size_t i = 0; i < rings_.size(); ++i) {
        rings_[i] = band(spec_.block[i], i == 0 ? 2.2 : 3.0);
    }
    tick_low_ = pole(5500.0);
    knock_low_ = pole(700.0);
    block_low_ = pole(9000.0);
    rush_low_ = pole(9000.0);

    double sum = 0.0;
    for (int i = 0; i < kTaps; ++i) {
        const double x = i - (kTaps - 1) / 2.0;
        double h = x == 0.0 ? 0.46 : std::sin(kPi * 0.46 * x) / (kPi * x);
        h *= 0.42 - 0.5 * std::cos(2.0 * kPi * i / (kTaps - 1)) + 0.08 * std::cos(4.0 * kPi * i / (kTaps - 1));
        taps_[static_cast<std::size_t>(i)] = h;
        sum += h;
    }
    for (double& tap : taps_) {
        tap /= sum;
    }
    ground_.size(0.004 * sample_rate);
    // Below what anyone can hear, a slow engine is mostly that. At the output
    // rate, so 45 Hz.
    no_dc_ = no_rumble_ = pole(22.5);
}

std::array<double, 3> GasEngine::measure(GasSpec spec, double sample_rate) {
    spec.trim = {1.0, 1.0, 1.0};
    GasEngine engine(spec, sample_rate);
    engine.set_rpm(spec.redline * 0.7);
    engine.set_throttle(1.0);
    engine.wake();
    engine.hot_ = engine.turbo_ = 1.0;
    OnePole exhaust = engine.pole(35.0), intake = engine.pole(35.0);
    std::array<double, 3> sum{};
    const int warm = static_cast<int>(engine.rate_ * 0.45), all = static_cast<int>(engine.rate_ * 0.85);
    for (int i = 0; i < all; ++i) {
        const Heard heard = engine.step();
        const double e = exhaust.high(heard.exhaust), in = intake.high(heard.intake);
        if (i >= warm) {
            sum[0] += e * e, sum[1] += in * in, sum[2] += heard.block * heard.block;
        }
    }
    for (double& each : sum) {
        each = 1.0 / std::sqrt(each / (all - warm) + 1e-12);
    }
    return sum;
}

// --- Cylinders ----------------------------------------------------------------------

double GasEngine::volume(double degrees) const {
    const double a = degrees * kPi / 180.0, s = crank_ * std::sin(a);
    return clearance_ + piston_ * (crank_ + rod_ - crank_ * std::cos(a) - std::sqrt(rod_ * rod_ - s * s));
}

double GasEngine::opening(double at, double opens, double shuts) {
    const double u = (at - opens) / (shuts - opens);
    if (u <= 0.0 || u >= 1.0) {
        return 0.0;
    }
    const double s = std::sin(kPi * u);
    return s * s * (1.35 - 0.35 * s * s);
}

// Through a valve between a cylinder and the end of a pipe, solved implicitly
// so that no opening is too wide. Returns kg/s out of the cylinder; into_pipe
// is the volume the pipe takes.
double GasEngine::through(double pressure, double heat, double volume, double port, double port_heat, double impedance, double area, double& into_pipe) const {
    port = std::max(port, 0.1 * kAir);
    const double drop = pressure - port;
    const bool out = drop >= 0.0;
    const double from = out ? pressure : port, to = out ? port : pressure, from_heat = out ? heat : port_heat;
    const double density = from / (kGas * from_heat);
    const double grows = std::min(6.0, from / to) * (out ? port_heat / heat : 1.0);
    const double gives = kGamma * pressure * dt_ / volume;
    const double resists = out ? impedance * grows + gives : impedance + gives * grows;
    const double k = 2.0 * area * area / density;
    double flow = 0.5 * (-k * resists + std::sqrt(k * k * resists * resists + 4.0 * k * std::fabs(drop)));
    flow = std::min(flow, 0.67 * area * std::sqrt(kGas * from_heat));  // no faster than sound
    if (!out) {
        into_pipe = -flow;
        return -flow * std::max(0.1 * kAir, port - impedance * flow) / (kGas * port_heat);
    }
    into_pipe = flow * grows;
    return flow * density;
}

// Once a cycle: how much this charge gives, and when.
void GasEngine::light(Cylinder& c) {
    const double revs = std::clamp(omega_ * 30.0 / kPi / spec_.redline, 0.0, 1.0);
    const double left_over = 1.0 - std::clamp(c.fresh / std::max(c.mass, 1e-9), 0.0, 1.0);
    c.burning = false;
    // A battered engine drops cylinders.
    const bool misses = any() < 0.10 * roughness_ * roughness_ + 0.03 * roughness_;
    if (spec_.diesel) {
        const double most = c.fresh * 1.75e6;
        c.charge = misses ? 0.0 : most * std::min(1.0, throttle_) * (1.0 + spec_.burn_varies * normal()) * c.strength;
        c.burn_from = -9.0 - 7.0 * revs;
        c.burn_for = 62.0;
        c.burning = c.charge > 0.0;
        c.burnt = 0.0;
        c.fresh *= 1.0 - 0.9 * std::clamp(c.charge / std::max(most, 1e-9), 0.0, 1.0);
        return;
    }
    // Exhaust left in the cylinder slows the burn and sometimes kills it:
    // that's a lumpy idle. It's steadier under load.
    Bank& bank = banks_[static_cast<std::size_t>(c.bank)];
    const double diluted = std::clamp((left_over - 0.16) / 0.40, 0.0, 1.0);
    const double filled = std::clamp(plenum_pressure_ / kAir, 0.0, 1.0);
    const double varies = (spec_.burn_varies + 0.12 * roughness_) * (1.0 - 0.65 * filled);
    double gives = 1.0 - 0.45 * diluted + (varies * 1.4 + 0.16 * diluted) * normal();
    double late = 0.0;
    if (misses || any() < (diluted - 0.62) * 0.9) {
        bank.unburnt += c.fresh * (0.25 + spec_.crackle);
        return;
    }
    if (fuel_cut_ > 0.0) {
        // Off the throttle a few go off very late, straight into the exhaust.
        if (any() < spec_.crackle * 0.45 * fuel_cut_) {
            late = 48.0 + 25.0 * any();
            gives *= 0.95;
        } else if (any() < fuel_cut_) {
            bank.unburnt += c.fresh * spec_.crackle * 0.6;
            return;
        }
    }
    c.charge = c.fresh * 2.55e6 * std::clamp(gives, 0.1, 1.25) * c.strength * idle_spark_;
    c.burn_from = late - (9.0 + 17.0 * revs + 6.0 * (1.0 - filled) - 6.0 * diluted);
    c.burn_for = spec_.burn_degrees * (1.0 + 0.55 * diluted) * (1.0 + 0.4 * varies * normal());
    c.burning = true;
    c.burnt = 0.0;
    c.fresh *= 0.02;
}

double GasEngine::burn(Cylinder& c, double phase) const {
    if (!c.burning || phase < c.burn_from) {
        return 0.0;
    }
    const double u = (phase - c.burn_from) / c.burn_for;
    double done = 1.0;
    if (u >= 1.0) {
        c.burning = false;
    } else if (spec_.diesel) {
        // The clack of what had mixed already, then the slow burn.
        const double share = 0.34 - 0.20 * throttle_;
        done = share * smooth(u / 0.085) + (1.0 - share) * (1.0 - std::exp(-4.6 * u));
    } else {
        done = 1.0 - std::exp(-6.0 * u * u * u);
    }
    const double heat = c.charge * std::max(0.0, done - c.burnt);
    c.burnt = std::max(c.burnt, done);
    return heat;
}

// `flow` kg/s out of the cylinder; `fresh` is how much of what comes in can burn.
void GasEngine::move(Cylinder& c, double flow, double heat, double fresh) {
    const double moved = flow * dt_;
    if (moved >= 0.0) {
        const double share = std::min(0.5, moved / c.mass);
        c.pressure -= kGamma * kGas * c.heat * moved / c.volume;
        c.mass *= 1.0 - share;
        c.fresh = std::min(c.fresh * (1.0 - share), c.mass * 0.97);
    } else {
        c.pressure -= kGamma * kGas * heat * moved / c.volume;
        c.mass -= moved;
        c.fresh -= moved * fresh;
    }
    c.pressure = std::max(c.pressure, 3000.0);
    c.heat = c.pressure * c.volume / (c.mass * kGas);
}

// One step of one cylinder. Returns what its runner takes from the plenum.
double GasEngine::stroke(Cylinder& c, double turned, double& torque, double& knock) {
    double at = angle_ - c.fires_at;  // 0..720, 0 = firing
    at += at < 0.0 ? 720.0 : 0.0;
    const double phase = at > 360.0 ? at - 720.0 : at;
    if (c.phase < -75.0 && phase >= -75.0) {
        light(c);
    }
    // Valves drop shut.
    const double before = c.phase < 0.0 ? c.phase + 720.0 : c.phase;
    const double hard = 0.25 + omega_ * 30.0 / kPi / spec_.redline;
    if (before < spec_.intake_shuts && at >= spec_.intake_shuts) {
        tick_ += hard * hard * (0.7 + 0.5 * any());
    }
    if (before < spec_.exhaust_shuts && at >= spec_.exhaust_shuts && before > 90.0) {
        tick_ += hard * hard * (0.5 + 0.5 * any());
    }
    c.phase = phase;

    // Squeezed, burning, losing heat to the walls, and pushing the crank.
    const double was = c.pressure, now = volume(at), r = (now - c.volume) / now;
    c.pressure *= 1.0 - kGamma * r + 0.5 * kGamma * (kGamma - 1.0) * r * r;
    double heat = burn(c, phase);
    c.heat = c.pressure * now / (c.mass * kGas);
    heat -= 1500.0 * piston_ * (0.25 + c.pressure * 4e-7) * (0.4 + omega_ * 2.2e-3) * (c.heat - 460.0) * dt_ * 2.2;
    c.pressure = std::max(3000.0, c.pressure + (kGamma - 1.0) * heat / now);
    if (turned > 1e-7) {
        torque += (0.5 * (was + c.pressure) - kAir) * (now - c.volume) / turned;
    }
    knock += c.pressure - was;
    c.volume = now;

    double into = 0.0;
    const double out_valve = exhaust_area_ * opening(at, spec_.exhaust_opens, spec_.exhaust_shuts);
    if (out_valve > 1e-9) {
        const double flow = through(c.pressure, c.heat, c.volume, kAir + 2.0 * c.header.at_start, kExhaustHeat, c.header.impedance, out_valve, into);
        move(c, flow, kExhaustHeat, 0.0);
        into *= 1.0 + 0.04 * spec_.hiss * either();
        gas_flow_ += std::max(0.0, flow) * dt_ * 6.0;
    }
    c.flow = into;

    c.runner.arrive(1.0);
    into = 0.0;
    const double in_valve = intake_area_ * opening(at, spec_.intake_opens, spec_.intake_shuts);
    if (in_valve > 1e-9) {
        const double flow = through(c.pressure, c.heat, c.volume, kAir + 2.0 * c.runner.at_start, 315.0, c.runner.impedance, in_valve, into);
        if (flow >= 0.0) {
            c.breathed_back += flow * dt_ * (1.0 - c.fresh / c.mass);
            move(c, flow, 315.0, 1.0);
        } else {  // its own exhaust first
            const double burnt = std::min(c.breathed_back, -flow * dt_), share = burnt / std::max(1e-12, -flow * dt_);
            c.breathed_back -= burnt;
            move(c, flow, 315.0 + 250.0 * share, 1.0 - share);
        }
    }
    const double from_plenum = plenum_pressure_ - kAir - c.runner.at_end;
    const double taken = (c.runner.at_end - from_plenum) * c.runner.admittance;
    c.runner.send(c.runner.at_start + c.runner.impedance * into, from_plenum);
    return taken;
}

// --- Around them ----------------------------------------------------------------------

void GasEngine::controls() {
    const double rpm = omega_ * 30.0 / kPi;
    const double want = std::clamp(target_throttle_, 0.0, 1.0);
    throttle_ += (want - throttle_) * dt_ * (want > throttle_ ? 25.0 : 11.0) * 2.0 * kPi;
    const double low = (spec_.idle * 1.05 - rpm) / spec_.idle;
    if (spec_.diesel) {
        throttle_ = std::max(throttle_, std::clamp(0.10 + 0.9 * low, 0.0, 0.3));
        idle_spark_ = 1.0;
    } else {
        // Just enough air past the throttle to keep it going.
        if (rpm < spec_.idle * 2.2 && throttle_ < 0.03) {
            idle_air_ = std::clamp(idle_air_ + (kIdlePressure - plenum_pressure_ / kAir) * dt_ * 0.12, 0.0005, 0.08);
        }
        idle_spark_ = rpm < spec_.idle * 1.5 && throttle_ < 0.05 ? std::clamp(1.0 + 1.5 * low, 0.45, 1.25) : 1.0;
    }
    overrun_ = want < 0.02 && throttle_ < 0.08 && !spec_.diesel && rpm > spec_.idle * (overrun_ ? 1.5 : 2.0);
    fuel_cut_ = std::clamp(fuel_cut_ + dt_ * (overrun_ ? 7.0 : want > 0.02 ? -40.0 : -4.0), 0.0, 1.0);

    const double load = std::clamp(gas_flow_ / full_flow_, 0.0, 1.6);
    hot_ += (std::min(load, 1.0) - hot_) * dt_ * 1.2;
    if (spec_.boost > 0.0) {
        const double target = std::min(1.0, std::pow(load, 0.8) * (0.25 + 0.75 * throttle_));
        turbo_ += (target - turbo_) * dt_ / ((target > turbo_ ? 0.55 : 0.85) * spec_.spool);
        boost_ = spec_.boost * 1e5 * turbo_ * turbo_;
    }
}

// Manifold, throttle and air inlet.
double GasEngine::inlet(double taken) {
    duct_.arrive(1.0);
    const double open = spec_.diesel ? 1.0 : std::min(1.0, 0.0004 + idle_air_ + std::pow(throttle_, 1.7));
    const double outside = kAir + boost_ + 2.0 * duct_.at_start;
    double into = 0.0;
    const double flow = through(plenum_pressure_, 320.0, plenum_, outside, 310.0, duct_.impedance, throttle_area_ * open, into);
    plenum_pressure_ += 1.4 * dt_ / plenum_ * (taken * plenum_pressure_ - flow * kGas * 312.0);
    plenum_pressure_ = std::clamp(plenum_pressure_, 0.12 * kAir, 6.0 * kAir);
    const double hiss = inlet_hiss_.low(either()) * std::fabs(into) * duct_.impedance * 0.05;
    const double back = -duct_tip_.low(duct_.at_end) * 0.96;
    const double heard = duct_.at_end + back + hiss;
    duct_.send(duct_.at_start + duct_.impedance * into, back);
    return heard;
}

// Unburnt charge lighting up in the hot exhaust: a crack, not a thud.
double GasEngine::afterfire(Bank& bank) {
    bank.unburnt -= bank.unburnt * dt_ * 1.6;
    if (bank.pop < 0.02) {
        const double unit = swept_ * 1.2, fuel = bank.unburnt / unit;
        if (fuel > 0.15 && hot_ > 0.12 && any() < dt_ * std::min(fuel, 6.0) * 7.0 * (0.15 + spec_.crackle)) {
            bank.pop_size = std::min(fuel, 4.0) * (0.25 + any()) * unit * 55000.0;
            bank.pop = bank.pop_tail = 1.0;
            bank.pop_rise = 0.0;
            bank.pop_for = 0.0010 + 0.0022 * any();
            bank.unburnt *= 0.35;
        }
    }
    if (bank.pop_tail <= 1e-4) {
        return 0.0;
    }
    bank.pop -= bank.pop * dt_ / bank.pop_for;
    bank.pop_tail -= bank.pop_tail * dt_ / (bank.pop_for * 4.0);
    bank.pop_rise += (1.0 - bank.pop_rise) * dt_ / 0.00012;
    return std::clamp(bank.pop_size * 1.25 * (bank.pop - 0.25 * bank.pop_tail) * bank.pop_rise, -0.25, 0.60) * (1.0 + 0.5 * either());
}

double GasEngine::tailpipes() {
    gas_flow_ -= gas_flow_ * dt_ * 6.0;
    // Headers meet at the collector...
    for (Bank& bank : banks_) {
        bank.joint = bank.pipes[0].admittance * bank.pipes[0].at_start * 2.0 + afterfire(bank);
        bank.enters = bank.pipes[0].admittance;
    }
    for (const Cylinder& c : cylinders_) {
        Bank& bank = banks_[static_cast<std::size_t>(c.bank)];
        bank.joint += 2.0 * c.header.admittance * c.header.at_end;
        bank.enters += c.header.admittance;
    }
    for (Bank& bank : banks_) {
        bank.joint /= bank.enters;
        bank.enters = bank.joint - bank.pipes[0].at_start;
    }
    for (Cylinder& c : cylinders_) {
        c.header.send(c.header.at_start + c.header.impedance * c.flow, banks_[static_cast<std::size_t>(c.bank)].joint - c.header.at_end);
    }
    // ...then pipe by pipe to the tip.
    const std::size_t last = spec_.exhaust.size() - 1;
    for (std::size_t k = 0; k < last; ++k) {
        double both = 0.0;
        for (Bank& bank : banks_) {
            const Pipe &here = bank.pipes[k], &after = bank.pipes[k + 1];
            bank.joint = 2.0 * (here.admittance * here.at_end + after.admittance * after.at_start) / (here.admittance + after.admittance);
            both += bank.joint / static_cast<double>(banks_.size());
        }
        for (Bank& bank : banks_) {
            const double joint = bank.joint + (k == 0 ? spec_.crossover : 0.0) * (both - bank.joint);
            const double onward = joint - bank.pipes[k + 1].at_start;
            bank.pipes[k].send(bank.enters, joint - bank.pipes[k].at_end);
            bank.enters = onward;
        }
    }
    double heard = 0.0;
    for (Bank& bank : banks_) {
        Pipe& tail = bank.pipes[last];
        const double back = -bank.tip.low(tail.at_end) * 0.88;
        double noise = bank.hiss_low.low(either());
        noise -= bank.hiss_high.low(noise);
        heard += bank.air.low(tail.at_end + back + noise * std::fabs(tail.at_end - back) * 0.022 * spec_.hiss);
        tail.send(bank.enters, back);
    }
    return heard;
}

double GasEngine::block(double knock) {
    const double hit = knock_low_.high(knock) * 2.2e-4 + tick_low_.low(tick_ * (0.6 + either())) * 2.0;
    tick_ -= tick_ * dt_ * 2600.0;
    return block_low_.low(rings_[0].run(hit) * 1.2 + rings_[1].run(hit) + rings_[2].run(hit) * 0.8);
}

double GasEngine::turbo() {
    wobble_ += 0.0006 * (either() - wobble_);
    turbo_phase_ += (250.0 + 2150.0 * turbo_) / std::sqrt(spec_.spool) * (1.0 + 0.05 * wobble_) * dt_;
    turbo_phase_ -= std::floor(turbo_phase_);
    const double loud = std::pow(turbo_, 1.6) * (0.35 + 0.65 * throttle_) * spec_.whistle, p = 2.0 * kPi * turbo_phase_;
    return (std::sin(p) * 0.55 + std::sin(2.0 * p) * 0.30) * loud * 0.075 + rush_low_.low(either()) * loud * turbo_ * 0.045;
}

GasEngine::Heard GasEngine::step() {
    controls();
    const double turned = omega_ * dt_;
    angle_ += turned * 180.0 / kPi;
    angle_ -= angle_ >= 720.0 ? 720.0 : 0.0;
    const double sound = 0.86 + 0.18 * hot_;
    for (Cylinder& c : cylinders_) {
        c.header.arrive(sound);
    }
    for (Bank& bank : banks_) {
        for (Pipe& each : bank.pipes) {
            each.arrive(sound);
        }
    }
    double torque = 0.0, knock = 0.0, taken = 0.0;
    for (Cylinder& c : cylinders_) {
        taken += stroke(c, turned, torque, knock);
    }
    Heard out;
    out.intake = inlet(taken) * spec_.trim[1];
    out.exhaust = tailpipes() * spec_.trim[0];
    out.block = block(knock) * spec_.trim[2];
    // Every firing gives the crank a shove, which you hear when it's slow.
    torque_mean_ += (torque - torque_mean_) * dt_ * 14.0;
    ripple_ += ((torque - torque_mean_) / spec_.inertia - ripple_ * 12.0) * dt_;
    ripple_ = std::clamp(ripple_, -0.15 * turning_, 0.15 * turning_);
    omega_ = turning_ + ripple_;
    return out;
}

void GasEngine::wake() {
    turning_ = omega_ = std::max(target_rpm_, 0.0) * kPi / 30.0;
    throttle_ = std::clamp(target_throttle_, 0.0, 1.0);
    ripple_ = 0.0;
}

void GasEngine::render(float* out, int frames) {
    const double most = spec_.redline * 1.15 * kPi / 30.0;
    const double glide = 1.0 - std::exp(-2.0 * dt_ / 0.035);
    // 23 ms up, 0.2 s down, whatever the rate.
    const double up = 1.0 - std::exp(-2.0 * dt_ / 0.023), down = 1.0 - std::exp(-2.0 * dt_ / 0.2), settle = 1.0 - std::exp(-2.0 * dt_ / 0.010);
    const double bounce = 0.0036 * rate_ * 0.5;
    for (int n = 0; n < frames; ++n) {
        turning_ += (std::clamp(target_rpm_ * kPi / 30.0, 0.0, most) - turning_) * glide;
        if (turning_ < 6.0) {  // stopped
            out[n] = 0.0f;
            continue;
        }
        for (int k = 0; k < 2; ++k) {
            const Heard heard = step();
            recent_[static_cast<std::size_t>(recent_at_)] = heard.exhaust + 0.55 * (heard.intake * spec_.intake_level + (spec_.boost > 0.0 ? turbo() : 0.0)) + 0.8 * heard.block * spec_.clatter;
            recent_at_ = (recent_at_ + 1) % kTaps;
        }
        double x = 0.0;
        for (int i = 0; i < kTaps; ++i) {
            x += taps_[static_cast<std::size_t>(i)] * recent_[static_cast<std::size_t>((recent_at_ + i) % kTaps)];
        }
        ground_.write(x);
        x = no_rumble_.high(no_dc_.high(x + 0.30 * ground_.read(bounce)));
        const double power = x * x;
        loud_ += (power - loud_) * (power > loud_ ? up : down);
        level_ += (std::min(std::pow((std::sqrt(loud_) + 1e-4) / 0.9, -kSquash) * kOutput, 2.0) - level_) * settle;
        x *= level_;
        const double revs = std::clamp(turning_ * 30.0 / kPi / spec_.idle - 1.3, 0.0, 1.0);
        x *= 1.0 - (1.0 - (kLifted * revs + spec_.idle_level * (1.0 - revs))) * (1.0 - smooth(throttle_ / 0.2));
        const double size = std::fabs(x);  // clean to 0.6, then rounds off
        out[n] = static_cast<float>(size <= 0.6 ? x : std::copysign(0.6 + 0.38 * std::tanh((size - 0.6) / 0.38), x));
    }
}

}  // namespace dh::port
