// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "dh/vehicle/drivetrain.hpp"
#include "dh/vehicle/steering.hpp"
#include "dh/vehicle/surface.hpp"
#include "dh/vehicle/suspension.hpp"
#include "dh/vehicle/tire.hpp"

using namespace dh::vehicle;

TEST_SUITE("tire") {
    const TireParams tire;
    constexpr double kLoad = 4600.0;

    SurfaceGrip ground(double mu, double slip_scale) {
        return {mu, 0.8, slip_scale, 0.0, 0.0};
    }

    SurfaceGrip named(Surface s) {
        return surface_grip(static_cast<int>(s));
    }

    // Share of peak grip left with the wheel spinning far past the peak.
    double kept_when_spinning(Surface s) {
        const double load_share = kLoad * named(s).mu;
        return tire_forces(tire, kLoad, named(s), 3.0, 0.0).fx / load_share;
    }

    TEST_CASE("zero slip produces no force") {
        const TireForces f = tire_forces(tire, kLoad, ground(1.0, 1.0), 0.0, 0.0);

        CHECK(f.fx == 0.0);
        CHECK(f.fy == 0.0);
    }

    TEST_CASE("positive slip ratio pushes the car forward") {
        const TireForces f = tire_forces(tire, kLoad, ground(1.0, 1.0), 0.05, 0.0);

        CHECK(f.fx > 0.0);
    }

    TEST_CASE("lateral force opposes the slip angle") {
        const TireForces left = tire_forces(tire, kLoad, ground(1.0, 1.0), 0.0, 0.05);
        const TireForces right = tire_forces(tire, kLoad, ground(1.0, 1.0), 0.0, -0.05);

        CHECK(left.fy < 0.0);
        CHECK(right.fy > 0.0);
    }

    TEST_CASE("force peaks at the peak slip ratio at mu times load") {
        const double peak = tire_forces(tire, kLoad, ground(1.0, 1.0), tire.peak_slip_ratio, 0.0).fx;
        const double beyond = tire_forces(tire, kLoad, ground(1.0, 1.0), tire.peak_slip_ratio * 4.0, 0.0).fx;

        CHECK(peak == doctest::Approx(kLoad).epsilon(0.001));
        CHECK(beyond < peak);
        CHECK(beyond >= 0.8 * kLoad * 0.999);
    }

    TEST_CASE("combined slip never exceeds the friction circle") {
        const TireForces f = tire_forces(tire, kLoad, ground(0.8, 1.0), 0.3, 0.3);

        CHECK(std::hypot(f.fx, f.fy) <= 0.8 * kLoad + 1e-6);
    }

    TEST_CASE("hard braking reduces available lateral grip") {
        const double cornering_only = std::fabs(tire_forces(tire, kLoad, ground(1.0, 1.0), 0.0, 0.1).fy);
        const double while_braking = std::fabs(tire_forces(tire, kLoad, ground(1.0, 1.0), -0.5, 0.1).fy);

        CHECK(while_braking < cornering_only * 0.5);
    }

    TEST_CASE("no load or no friction gives no force") {
        CHECK(tire_forces(tire, 0.0, ground(1.0, 1.0), 0.1, 0.1).fx == 0.0);
        CHECK(tire_forces(tire, kLoad, ground(0.0, 1.0), 0.1, 0.1).fy == 0.0);
    }

    TEST_CASE("extra load gives less than proportional grip") {
        const double nominal = tire_forces(tire, kLoad, ground(1.0, 1.0), tire.peak_slip_ratio, 0.0).fx;
        const double doubled = tire_forces(tire, 2.0 * kLoad, ground(1.0, 1.0), tire.peak_slip_ratio, 0.0).fx;

        CHECK(doubled > nominal);
        CHECK(doubled < 2.0 * nominal);
    }

    TEST_CASE("loose surface slip scale moves the grip peak to larger slip") {
        const double at_tarmac_peak = tire_forces(tire, kLoad, ground(1.0, 1.6), tire.peak_slip_ratio, 0.0).fx;

        CHECK(at_tarmac_peak < kLoad * 0.99);
    }

    TEST_CASE("loose dirt keeps pulling when the wheel spins, pavement lets go") {
        CHECK(kept_when_spinning(Surface::LooseDirt) > 0.93);
        CHECK(kept_when_spinning(Surface::Concrete) < 0.90);
    }

    TEST_CASE("sliding sideways through loose dirt plows up more than friction alone") {
        const SurfaceGrip loose = named(Surface::LooseDirt);

        const double broadside = std::fabs(tire_forces(tire, kLoad, loose, 0.0, 1.5).fy);
        const double small_angle = std::fabs(tire_forces(tire, kLoad, loose, 0.0, 0.05).fy);

        CHECK(broadside > loose.mu * kLoad);
        CHECK(small_angle < 0.5 * loose.mu * kLoad);
    }
}

TEST_SUITE("suspension") {
    const SuspensionParams p;

    TEST_CASE("fully extended suspension produces no force") {
        CHECK(suspension_force(p, 0.0, 0.0) == 0.0);
        CHECK(suspension_force(p, -0.1, 1.0) == 0.0);
    }

    TEST_CASE("static compression supports a quarter of the car") {
        const double compression = 4600.0 / p.spring_rate;

        CHECK(suspension_force(p, compression, 0.0) == doctest::Approx(4600.0));
    }

    TEST_CASE("damping resists compression and extension asymmetrically") {
        const double base = suspension_force(p, 0.1, 0.0);
        const double bump = suspension_force(p, 0.1, 0.5) - base;
        const double rebound = base - suspension_force(p, 0.1, -0.5);

        CHECK(bump == doctest::Approx(p.bump_damping * 0.5));
        CHECK(rebound == doctest::Approx(p.rebound_damping * 0.5));
    }

    TEST_CASE("bump stop stiffens past full travel") {
        const double at_travel = suspension_force(p, p.travel, 0.0);
        const double past = suspension_force(p, p.travel + 0.01, 0.0);

        CHECK(past - at_travel > p.spring_rate * 0.01 * 5.0);
    }

    TEST_CASE("fast rebound never pulls the car down") {
        CHECK(suspension_force(p, 0.01, -10.0) == 0.0);
    }

    TEST_CASE("anti-roll bar moves load to the more compressed side") {
        CHECK(anti_roll_transfer(10000.0, 0.15, 0.05) == doctest::Approx(1000.0));
        CHECK(anti_roll_transfer(10000.0, 0.05, 0.15) == doctest::Approx(-1000.0));
    }
}

TEST_SUITE("engine") {
    const EngineParams engine;

    TEST_CASE("torque interpolates between curve points") {
        CHECK(engine_torque(engine, 1950.0) == doctest::Approx(425.0));
    }

    TEST_CASE("torque clamps outside the curve") {
        CHECK(engine_torque(engine, 100.0) == doctest::Approx(300.0));
        CHECK(engine_torque(engine, 9000.0) == doctest::Approx(280.0));
    }

    TEST_CASE("converter multiplies torque at stall and not when coupled") {
        CHECK(converter_multiplier(engine, 0.0) == doctest::Approx(engine.converter_multiplier));
        CHECK(converter_multiplier(engine, engine.stall_rpm * 1.5) == doctest::Approx(1.0));
    }
}

TEST_SUITE("gearbox") {
    constexpr double kDt = 1.0 / 120.0;

    DriverInput pedals(double throttle, double brake) {
        DriverInput in;
        in.throttle = throttle;
        in.brake = brake;
        return in;
    }

    TEST_CASE("upshifts above the shift point at full throttle") {
        Gearbox box;

        box.update(kDt, pedals(1.0, 0.0), 10.0, 4500.0);

        CHECK(box.gear() == 2);
        CHECK(box.shifting());
    }

    TEST_CASE("light throttle upshifts earlier") {
        Gearbox box;

        box.update(kDt, pedals(0.0, 0.0), 10.0, 3000.0);

        CHECK(box.gear() == 2);
    }

    TEST_CASE("downshifts when revs drop") {
        Gearbox box;
        box.update(kDt, pedals(1.0, 0.0), 10.0, 4500.0);
        for (int i = 0; i < 60; ++i) box.update(kDt, pedals(1.0, 0.0), 10.0, 3000.0);

        box.update(kDt, pedals(1.0, 0.0), 5.0, 1200.0);

        CHECK(box.gear() == 1);
    }

    TEST_CASE("holding brake at a standstill engages reverse after a delay") {
        Gearbox box;
        PedalCommand cmd;

        for (int i = 0; i < 40; ++i) cmd = box.update(kDt, pedals(0.0, 1.0), 0.0, 700.0);

        CHECK(box.gear() == -1);
        CHECK(cmd.drive == doctest::Approx(1.0));
        CHECK(cmd.brake == doctest::Approx(0.0));
        CHECK(box.overall_ratio() < 0.0);
    }

    TEST_CASE("brake held while parked on a moving trailer does not engage reverse") {
        Gearbox box;

        for (int i = 0; i < 120; ++i) box.update(kDt, pedals(0.0, 1.0), 0.0, 700.0, false);

        CHECK(box.gear() == 1);
    }

    TEST_CASE("brake while moving does not engage reverse") {
        Gearbox box;

        for (int i = 0; i < 120; ++i) box.update(kDt, pedals(0.0, 1.0), 8.0, 1500.0);

        CHECK(box.gear() == 1);
    }

    TEST_CASE("throttle at a standstill in reverse returns to drive") {
        Gearbox box;
        for (int i = 0; i < 40; ++i) box.update(kDt, pedals(0.0, 1.0), 0.0, 700.0);

        const PedalCommand cmd = box.update(kDt, pedals(1.0, 0.0), 0.0, 700.0);

        CHECK(box.gear() == 1);
        CHECK(cmd.drive == doctest::Approx(1.0));
    }

    DriverInput in_gear(int gear, double throttle = 1.0) {
        DriverInput in = pedals(throttle, 0.0);
        in.gear = gear;
        return in;
    }

    TEST_CASE("a manual stays in the gear asked for, whatever the revs") {
        Gearbox box;

        for (int i = 0; i < 240; ++i) box.update_manual(kDt, in_gear(1), 20.0, 700.0, 5000.0);
        CHECK(box.gear() == 1);

        box.update_manual(kDt, in_gear(2), 20.0, 700.0, 5000.0);
        CHECK(box.gear() == 2);
        CHECK(box.shifting());
        CHECK_FALSE(box.clutch());
    }

    TEST_CASE("a manual won't over-rev the engine or swap direction at speed") {
        const Gearbox box;

        CHECK_FALSE(box.can_engage(1, 30.0, 800.0, 5000.0));
        CHECK(box.can_engage(2, 30.0, 800.0, 5000.0));
        CHECK_FALSE(box.can_engage(-1, 5.0, 130.0, 5000.0));
        CHECK(box.can_engage(-1, 1.0, 26.0, 5000.0));
        CHECK(box.can_engage(0, 30.0, 800.0, 5000.0));
        CHECK_FALSE(box.can_engage(4, 1.0, 26.0, 5000.0));
        CHECK_FALSE(box.can_engage(-2, 1.0, 26.0, 5000.0));
    }

    TEST_CASE("a manual with gears of its own, and back to the automatic") {
        GearboxParams params;
        params.manual_ratios = {3.0, 2.0, 1.5, 1.0};
        params.manual_final_drive = 4.0;
        Gearbox box(params);

        for (int i = 0; i < 60; ++i) box.update_manual(kDt, in_gear(4), 10.0, 265.0, 5000.0);
        CHECK(box.gear() == 4);
        CHECK(box.clutch());
        CHECK(box.overall_ratio() == doctest::Approx(4.0));

        box.update(kDt, pedals(0.5, 0.0), 10.0, 2000.0);
        CHECK(box.gear() == 3);
        CHECK_FALSE(box.clutch());
        CHECK(box.overall_ratio() == doctest::Approx(2.73));
    }

    TEST_CASE("neutral pulls nothing, and the automatic gets out of it") {
        Gearbox box;

        box.update_manual(kDt, in_gear(0), 0.0, 0.0, 5000.0);
        CHECK(box.gear() == 0);
        CHECK(box.overall_ratio() == 0.0);

        box.update(kDt, pedals(0.0, 0.0), 0.0, 700.0);
        CHECK(box.gear() == 1);
    }

    TEST_CASE("sanitize clamps controls and zeroes non-finite input") {
        DriverInput in;
        in.throttle = 3.0;
        in.brake = std::numeric_limits<double>::quiet_NaN();
        in.steer = -7.0;

        const DriverInput out = sanitize(in);

        CHECK(out.throttle == 1.0);
        CHECK(out.brake == 0.0);
        CHECK(out.steer == -1.0);
    }
}

TEST_SUITE("steering") {
    constexpr double kDt = 1.0 / 120.0;

    TEST_CASE("steering is rate limited") {
        Steering steering;

        const double angle = steering.update(kDt, 1.0, 0.0);

        CHECK(angle > 0.0);
        CHECK(angle < steering.max_angle_at(0.0) * 0.1);
    }

    TEST_CASE("full lock is reached after holding input") {
        Steering steering;
        double angle = 0.0;

        for (int i = 0; i < 120; ++i) angle = steering.update(kDt, 1.0, 0.0);

        CHECK(angle == doctest::Approx(steering.max_angle_at(0.0)));
    }

    TEST_CASE("max angle shrinks with speed") {
        Steering steering;

        CHECK(steering.max_angle_at(22.0) == doctest::Approx(steering.max_angle_at(0.0) * 0.5));
    }

    TEST_CASE("inner wheel turns more than the outer wheel") {
        const WheelAngles right = ackermann_angles(0.4, 3.0, 1.6, 1.0);
        const WheelAngles left = ackermann_angles(-0.4, 3.0, 1.6, 1.0);

        CHECK(right.right > right.left);
        CHECK(right.left > 0.0);
        CHECK(-left.left > -left.right);
    }

    TEST_CASE("zero ackermann gives parallel steer") {
        const WheelAngles a = ackermann_angles(0.3, 3.0, 1.6, 0.0);

        CHECK(a.left == doctest::Approx(0.3));
        CHECK(a.right == doctest::Approx(0.3));
    }
}

TEST_SUITE("surface") {
    TEST_CASE("concrete grips better than loose dirt, which grips better than mud") {
        CHECK(surface_grip(static_cast<int>(Surface::Concrete)).mu > surface_grip(static_cast<int>(Surface::LooseDirt)).mu);
        CHECK(surface_grip(static_cast<int>(Surface::LooseDirt)).mu > surface_grip(static_cast<int>(Surface::Mud)).mu);
    }

    TEST_CASE("blend moves every grip value from one surface to the other") {
        const SurfaceGrip a = surface_grip(static_cast<int>(Surface::PackedDirt));
        const SurfaceGrip b = surface_grip(static_cast<int>(Surface::Mud));

        const SurfaceGrip half = blend_grip(a, b, 0.5);

        CHECK(half.mu == doctest::Approx(0.5 * (a.mu + b.mu)));
        CHECK(half.rolling_resistance == doctest::Approx(0.5 * (a.rolling_resistance + b.rolling_resistance)));
        CHECK(blend_grip(a, b, 7.0).mu == doctest::Approx(b.mu));
    }

    TEST_CASE("unknown surface falls back to loose dirt") {
        CHECK(surface_grip(999).mu == doctest::Approx(surface_grip(0).mu));
        CHECK(surface_grip(-1).mu == doctest::Approx(surface_grip(0).mu));
    }
}

TEST_SUITE("oval ground") {
    int surface_at(const OvalGround& oval, double x, double z) {
        return oval.sample(x, z).surface;
    }

    TEST_CASE("packed groove runs between loose dirt, with grass inside and gravel outside") {
        const OvalGround oval;
        const double groove = oval.turn_radius + oval.groove_center;

        CHECK(surface_at(oval, groove, 0.0) == static_cast<int>(Surface::PackedDirt));
        CHECK(surface_at(oval, -groove, 10.0) == static_cast<int>(Surface::PackedDirt));
        CHECK(surface_at(oval, 0.0, 50.0 + groove) == static_cast<int>(Surface::PackedDirt));
        CHECK(surface_at(oval, 32.0 + 8.5, 0.0) == static_cast<int>(Surface::LooseDirt));
        CHECK(surface_at(oval, 0.0, 0.0) == static_cast<int>(Surface::Grass));
        CHECK(surface_at(oval, 60.0, 0.0) == static_cast<int>(Surface::LooseDirt));
    }

    TEST_CASE("snow lies packed in the groove, deep along the walls and icy in patches") {
        OvalGround oval;
        oval.paving = Paving::Snow;
        const double groove = 32.0 + oval.groove_center;

        CHECK(surface_at(oval, groove, 0.0) == static_cast<int>(Surface::Snow));
        CHECK(surface_at(oval, 32.0 + 8.5, 0.0) == static_cast<int>(Surface::DeepSnow));
        CHECK(surface_at(oval, 0.0, 0.0) == static_cast<int>(Surface::DeepSnow));
        CHECK(surface_at(oval, 60.0, 0.0) == static_cast<int>(Surface::DeepSnow));

        const double packed = oval.sample(groove, 0.0).grip.mu;
        oval.damp = {1.0f};
        oval.damp_columns = 1;
        oval.damp_rows = 1;
        const GroundSample icy = oval.sample(groove, 0.0);
        CHECK(icy.surface == static_cast<int>(Surface::Ice));
        CHECK(icy.grip.mu < packed * 0.75);
        CHECK(icy.grip.mu > surface_grip(static_cast<int>(Surface::Ice)).mu);  // not a rink
    }

    TEST_CASE("snow is slipperier than driven clay, and peaks at more slip") {
        const SurfaceGrip snow = surface_grip(static_cast<int>(Surface::Snow));
        const SurfaceGrip clay = surface_grip(static_cast<int>(Surface::PackedDirt));
        CHECK(snow.mu < clay.mu * 0.75);
        CHECK(snow.slip_scale > clay.slip_scale);
        CHECK(surface_grip(static_cast<int>(Surface::Ice)).mu < snow.mu * 0.5);
    }

    TEST_CASE("paved track is asphalt from wall to wall and grippier than clay") {
        OvalGround oval;
        const double clay = oval.sample(30.0, 0.0).grip.mu;
        oval.paving = Paving::Asphalt;

        CHECK(surface_at(oval, 24.0, 0.0) == static_cast<int>(Surface::Asphalt));
        CHECK(surface_at(oval, 40.0, 0.0) == static_cast<int>(Surface::Asphalt));
        CHECK(surface_at(oval, 0.0, 0.0) == static_cast<int>(Surface::Grass));
        CHECK(oval.sample(30.0, 0.0).grip.mu > clay + 0.1);
    }

    TEST_CASE("grip fades out of the groove without a step") {
        const OvalGround oval;
        double previous = oval.sample(30.0, 0.0).grip.mu;

        for (double x = 30.0; x <= 40.9; x += 0.05) {
            const double mu = oval.sample(x, 0.0).grip.mu;
            CHECK(std::fabs(mu - previous) < 0.01);
            previous = mu;
        }

        CHECK(previous < oval.sample(30.0, 0.0).grip.mu - 0.05);
    }

    TEST_CASE("lap distance matches at the joins and the start line") {
        const OvalGround oval;
        const double turn = 3.14159265358979 * oval.turn_radius;
        double along = 0.0;
        double lateral = 0.0;

        oval.track_coords(0.0, -50.0 - 32.0, along, lateral);
        CHECK(along == doctest::Approx(100.0 + 0.5 * turn));
        CHECK(lateral == doctest::Approx(0.0));
        oval.track_coords(-34.0, 50.0, along, lateral);
        CHECK(along == doctest::Approx(200.0 + turn));
        CHECK(lateral == doctest::Approx(2.0));
    }

    TEST_CASE("a damp patch is slicker and only where it's painted") {
        OvalGround oval;
        oval.damp_columns = 2;
        oval.damp_rows = 8;
        oval.damp.assign(16, 0.0f);
        oval.damp[2] = oval.damp[3] = 1.0f;  // second eighth of the lap: middle of it is z = -25.4
        const double groove = oval.turn_radius + oval.groove_center;

        const GroundSample wet = oval.sample(groove, 50.0 - 1.5 * 401.06 / 8.0);
        const GroundSample dry = oval.sample(-groove, 0.0);

        CHECK(wet.surface == static_cast<int>(Surface::Mud));
        CHECK(wet.grip.mu < dry.grip.mu - 0.1);
        CHECK(dry.surface == static_cast<int>(Surface::PackedDirt));
    }
}
