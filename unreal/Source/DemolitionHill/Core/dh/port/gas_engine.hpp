// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Adapted from "Firing Order", https://github.com/Meenic/firing-order
// Copyright (c) 2026 Meenic, MIT licence: see gas_engine.cpp for its text.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace dh::port {

// An engine heard close up: the gas itself, twice per output sample. Every
// cylinder has a pressure, a temperature and a charge that burns; valves let
// it out into headers, collector, muffler and tailpipe, where the waves run
// both ways and steepen into rasp. Costs some fifteen times what EngineSynth
// does, so only the engines next to you run like this.
//
// Firing Order drives its own gearbox and car. Here the revs come from the
// game; the torque only makes them ripple.

struct GasPipe {
    double length = 1.0;    // m
    double bore = 0.06;     // m
    double loss_hz = 7000;  // the walls eat what's above
    double gain = 0.97;
};

struct GasSpec {
    int cylinders = 8;  // 4, 6 or 8 (a cross-plane V8, each bank with its own exhaust)
    bool diesel = false;
    double litres = 5.7, bore_stroke = 1.1, compression = 8.5;
    double idle = 700.0, redline = 5000.0, inertia = 0.38;
    // Valve timing, degrees after firing. More overlap, lumpier idle.
    double exhaust_opens = 118.0, exhaust_shuts = 384.0, intake_opens = 338.0, intake_shuts = 598.0;
    double burn_varies = 0.05;
    double burn_degrees = 52.0;

    std::vector<double> headers{0.62, 0.78, 0.55, 0.85, 0.70, 0.60, 0.90, 0.66};  // m, in firing order
    double header_bore = 0.046;
    std::vector<GasPipe> exhaust{{1.3, 0.070, 8000, 0.97}, {0.5, 0.150, 2600, 0.93}, {0.75, 0.066, 7000, 0.97}};
    double crossover = 0.0;  // 0..1: how much the banks share after the first pipe
    double steep = 1.0;      // rasp
    double hiss = 1.0;
    double crackle = 0.3;    // pops when you lift off

    double boost = 0.0;  // bar
    double spool = 1.0, whistle = 1.0;

    double intake_level = 0.3, clatter = 0.18;  // against the exhaust's 1
    double idle_level = 1.0;
    std::array<double, 3> block{850.0, 1900.0, 3600.0};  // Hz, what the metal rings at
    std::uint32_t seed = 1;

    // What brings exhaust, intake and block to the same loudness; from
    // GasEngine::measure().
    std::array<double, 3> trim{1.0, 1.0, 1.0};
};

class GasEngine {
public:
    GasEngine(const GasSpec& spec, double sample_rate);

    // As EngineSynth.
    void set_rpm(double rpm) { target_rpm_ = rpm; }
    void set_throttle(double throttle) { target_throttle_ = throttle; }
    void set_roughness(double roughness) { roughness_ = roughness; }
    void render(float* out, int frames);
    // Straight to where it's been told to be, after not having been heard.
    void wake();

    // Flat out at 70% revs for a moment: the trim that suits an engine.
    static std::array<double, 3> measure(GasSpec spec, double sample_rate);

private:
    struct OnePole {
        double a = 1.0, z = 0.0;
        double low(double x) { return z += a * (x - z); }
        double high(double x) { return x - low(x); }
    };
    struct Biquad {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
        double run(double x);
    };
    struct Delay {
        std::vector<float> samples;
        std::size_t mask = 0, at = 0;
        void size(double most);
        void write(double x) { samples[at++ & mask] = static_cast<float>(x); }
        double read(double ago) const;
    };
    // Waves away from the engine and back to it.
    struct Pipe {
        Delay away, back;
        OnePole away_loss, back_loss;
        double travel = 10.0;                // samples
        double impedance = 1.0, admittance = 1.0;
        double gain = 1.0, steep = 0.0, front = 0.0;
        double at_end = 0.0, at_start = 0.0;  // what arrives there now
        void arrive(double speed);
        void send(double from_start, double from_end) { away.write(from_start), back.write(from_end); }
    };
    struct Cylinder {
        double fires_at = 0.0;  // degrees
        int bank = 0;
        double volume = 0.0, pressure = 0.0, heat = 400.0, mass = 0.0, fresh = 0.0;
        double breathed_back = 0.0;
        double charge = 0.0, burnt = 0.0, burn_from = 0.0, burn_for = 50.0;
        bool burning = false;
        double phase = 0.0;
        double flow = 0.0;  // into its header
        double strength = 1.0;
        Pipe header, runner;
    };
    struct Bank {
        std::vector<Pipe> pipes;
        OnePole tip, hiss_low, hiss_high, air;
        double unburnt = 0.0, pop = 0.0, pop_tail = 0.0, pop_size = 0.0, pop_rise = 0.0, pop_for = 0.002;
        double joint = 0.0, enters = 0.0;
    };
    struct Heard {
        double exhaust = 0.0, intake = 0.0, block = 0.0;
    };

    OnePole pole(double hz) const;
    Biquad band(double hz, double q) const;
    Pipe pipe(double length, double area, double sound, double density, double loss_hz, double gain, double steep) const;
    double any() { return next() * (1.0 / 4294967296.0); }  // 0..1
    double either() { return any() * 2.0 - 1.0; }
    double normal() { return (any() + any() + any() + any() - 2.0) * 1.732; }
    std::uint32_t next();

    double volume(double degrees) const;
    static double opening(double at, double opens, double shuts);
    double through(double pressure, double heat, double volume, double port, double port_heat, double impedance, double area, double& into_pipe) const;
    void controls();
    void light(Cylinder& c);
    double burn(Cylinder& c, double phase) const;
    void move(Cylinder& c, double flow, double heat, double fresh);
    double stroke(Cylinder& c, double turned, double& torque, double& knock);
    double inlet(double flow);
    double tailpipes();
    double afterfire(Bank& bank);
    double block(double knock);
    double turbo();
    Heard step();

    GasSpec spec_;
    double dt_, rate_;  // of the simulation
    std::uint32_t dice_;
    std::vector<Cylinder> cylinders_;
    std::vector<Bank> banks_;
    Pipe duct_;
    OnePole duct_tip_, inlet_hiss_;

    double swept_ = 0.0, clearance_ = 0.0, crank_ = 0.0, rod_ = 0.0, piston_ = 0.0;
    double exhaust_area_ = 0.0, intake_area_ = 0.0, throttle_area_ = 0.0, plenum_ = 0.0;

    double target_rpm_ = 0.0, target_throttle_ = 0.0, roughness_ = 0.0;
    double turning_ = 0.0, omega_ = 0.0, ripple_ = 0.0, torque_mean_ = 0.0, angle_ = 0.0;
    double throttle_ = 0.0, idle_air_ = 0.02, idle_spark_ = 1.0;
    double plenum_pressure_, boost_ = 0.0, turbo_ = 0.0, turbo_phase_ = 0.0, wobble_ = 0.0;
    double gas_flow_ = 0.0, full_flow_ = 1.0, hot_ = 0.4;
    double fuel_cut_ = 0.0;
    bool overrun_ = false;

    std::array<Biquad, 3> rings_;
    OnePole tick_low_, knock_low_, block_low_, rush_low_;
    double tick_ = 0.0;

    // Down to the output rate, a ground reflection, and a hand on the level.
    static constexpr int kTaps = 47;
    std::array<double, kTaps> taps_{}, recent_{};
    int recent_at_ = 0;
    Delay ground_;
    OnePole no_dc_, no_rumble_;
    double loud_ = 0.0, level_ = 0.3;
};

}  // namespace dh::port
