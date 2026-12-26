# Vehicle Physics

How cars work in Demo Hill, and which settings to change when tuning.

## Layers

| Layer | Where | What it does |
| --- | --- | --- |
| `dh::vehicle` | `native/core/…/vehicle/` | Pure C++, engine-independent, unit tested. Tires, suspension, engine, gearbox, steering, wheel spin. |
| `DHVehicle` | `native/extension/src/vehicle_body.*` | A Jolt `RigidBody3D`. It casts the wheel rays, builds the contact frames, calls the sim and applies forces. |
| `Car` | `game/scripts/vehicle/car.gd` | Visuals only: wheel meshes, paint, respawn. |
| Drivers | `game/scripts/vehicle/*_driver.gd` | Player input or bots call `set_driver_input()`. |

## Each physics tick (120 Hz)

1. **Wheel shape casts:** a cylinder the size of the tire is swept from each
   suspension mount down the car's up axis, so tires ride up lips, curbs and
   the trailer ramp toe instead of snagging. Near-vertical contacts
   (`normal·up < 0.35`) are ignored; walls are the body's job.
2. **Contact velocity:** measured *relative to the ground body*. If a wheel is
   on another car or the trailer, that body's point velocity is subtracted.
   This is what lets a car ride the moving trailer.
3. **The sim:**
   - suspension force (spring + bump/rebound damping + bump stop);
   - anti-roll transfer;
   - engine through a torque converter and 3-speed auto;
   - wheel spin integration with 2 substeps (240 Hz) per tick;
   - combined-slip tire forces.
4. **Forces:** applied at each contact point. **Equal and opposite** forces
   go to dynamic ground bodies. Aero drag is applied at the center of mass.

### Notes on the tire and wheel model

- **Combined slip:** longitudinal and lateral slip are normalized by their
  peak values and combined into one slip magnitude. That magnitude goes
  through one grip curve: a rise to the peak, then a falloff to
  `sliding_grip`. This gives a friction circle, so braking in a corner costs
  you lateral grip.
- **Low-speed handling:** below 1 m/s, slip is measured against 1 m/s. That
  turns tire forces into damping and avoids divide-by-zero.
- **Static lateral friction (bristle model):** damping alone lets a parked car
  creep sideways under a steady load (a slope, or a trailer going round a
  turn). When a wheel is nearly stationary over its ground (< 1.5 m/s travel,
  fully on below 0.3 m/s) its contact patch deflects like a stiff spring
  (`static_stiffness`, `static_damping`), capped at the friction limit. A
  rolling tire lays down fresh rubber, so it fades out with travel speed and
  never changes cornering at speed.
- **Shift governor:** the automatic shifts on *road speed* (ground-relative
  forward speed through the gearing), not engine rpm. The converter holds the
  engine near stall under load, so rpm alone never downshifted while climbing
  onto the trailer, and wheel rpm made wheelspin hunt between gears.
- **Manual:** with a gear in `DriverInput::gear` the gearbox only goes where the
  driver says, refuses what would over-rev the engine or swap direction at
  speed, and the pedals keep their jobs. `GearboxParams::manual_ratios` gives it
  gears of its own, with a clutch that slips up to `clutch_rpm` and doesn't
  multiply torque; without them it's the automatic with a driver on the lever.
  The Unreal version uses it; the Godot game always asks for `kAutomatic`.
- **Wheel spin:** uses a *linearized implicit* step for tire torque, so it's
  stable at any speed. Explicit integration explodes below about 10 m/s.
  Brakes act as Coulomb friction, so they hold a wheel at exactly zero
  instead of chattering.
- **Tire lag:** side force builds over about half a metre of travel
  (`relaxation_length`) instead of instantly, which softens turn-in.
- **No engine damping:** Godot slows every body by 10% of its speed a second
  by default. `DHVehicle` turns that off; it was a hidden 0.1 g brake.

### Surfaces

Set by collider metadata `dh_surface` (see `surface.hpp`), or by a
`DHOvalGround` in `dh_ground_map` when grip varies from place to place.

| Surface | Peak μ | Kept when sliding | Peak slip | Plowing | Rolling |
| --- | --- | --- | --- | --- | --- |
| Asphalt (paved track) | 0.85 | 88% | ×1.0 | – | 0.012 |
| Concrete | 0.85 | 86% | ×1.0 | – | 0.013 |
| Packed clay | 0.72 | 92% | ×1.5 | 0.04 | 0.022 |
| Wood | 0.65 | 85% | ×1.1 | – | 0.015 |
| Loose dirt, gravel | 0.60 | 95% | ×2.0 | 0.12 | 0.045 |
| Steel deck (greasy) | 0.50 | 80% | ×1.0 | – | 0.012 |
| Grass | 0.50 | 82% | ×1.6 | 0.06 | 0.050 |
| Packed snow (studded tyres) | 0.46 | 94% | ×2.1 | 0.05 | 0.030 |
| Mud | 0.45 | 88% | ×2.4 | 0.15 | 0.090 |
| Deep snow | 0.40 | 96% | ×2.6 | 0.18 | 0.055 |
| Ice (polished snow goes 60% of the way) | 0.16 | 75% | ×0.8 | – | 0.010 |

The dry pavement, earth and gravel rows follow a
[published table](https://hpwizard.com/tire-friction-coefficient.html) of peak
and sliding friction. The other rows, and the slip, plowing and rolling
columns, are estimates. *Plowing* is extra side force from shoving loose
ground aside, so a car sliding broadside through the cushion slows down more
than friction alone would manage.

On the oval, `TrackGround` builds the map from the same numbers and noise as
`track_dirt.gdshader`: a packed groove, loose dirt toward both walls and
slick damp patches (part-way to mud), with grass inside and gravel outside.
The paved track (`OvalTrack.paving`) is asphalt from wall to wall, which makes
it the cleaner place to test handling and bots: run with `--track=paved`.
The snow track (`--track=snow`) swaps in packed snow, deep snow and ice for
the groove, the cushion and the damp patches (`track_snow.gdshader`).
**If you change the look in the shader, change `track_ground.gd` too.**

Drivers can ask what a tyre stands on with `get_wheel_grip(wheel)`: peak
grip, and the slip ratio and slip angle (rad) where the tyre reaches it.

### Banked turns

`OvalTrack.bank_angle` tips the turns up toward the outer wall (10°; 6° on
snow). Track coordinates are measured on the plan view, so lap progress, the
grip map and tyre wear don't care about the slope; for a point standing on the
ground use `point_at`, `transform_at` or `raised` instead of assuming y = 0.

Two things limit how steep it can be. A rear-wheel-drive car that has nosed
into the inner wall has to back up the slope on less than half its weight. And
the rig is 17 m long in what is really a shallow bowl, which is why the
trailer's ramp is hinged (`trailer.gd`).

## Tuning knobs (Inspector on any `DHVehicle`)

| Group | Property | Feel |
| --- | --- | --- |
| Tires | `grip_scale` | Overall grip on every surface. Turn it up first if the car feels like it's on ice. |
| Tires | `peak_slip_angle_deg` | Larger = lazier, more progressive turn-in. |
| Tires | `sliding_grip` | Multiplies what each surface keeps when sliding. Lower = snappier breakaway and harder to catch slides. |
| Drivetrain | `engine_torque_scale` | Straight-line punch. |
| Drivetrain | `locked_differential` | Welded diff (derby classic): more push mid-corner, both rear tires always drive. |
| Drivetrain | `handbrake_torque` | How hard the handbrake rotates the car. |
| Suspension | `spring_rate`, dampers | Body float vs. twitchiness. Soft 70s springs are about 1.5 Hz. |
| Suspension | `front_anti_roll` / `rear_anti_roll` | More rear = more oversteer. |
| Geometry | `mount_height`, center of mass (on the body) | Lower center of mass = harder to roll over. |

## Body styles (`car_specs.gd`)

`Car` applies a style's specs before it enters the round, on the host and on
every client. Springs, dampers, anti-roll bars and brakes scale with the
weight, so all of them ride level at the same height.

| Style | Weight | Engine | Tyres | 0–20 m/s on clay | Steady cornering on clay |
| --- | --- | --- | --- | --- | --- |
| Hatch | 1350 kg | 80% | 103% | 5.8 s | 0.64 g |
| Coupe | 1700 kg | 98% | 101% | 5.9 s | 0.62 g |
| Muscle | 1780 kg | 135% | 104% | 5.9 s (4.9 s on tarmac) | 0.64 g |
| Sedan | 1900 kg | 100% | 100% | 6.2 s | 0.61 g |
| Wagon | 2150 kg | 95% | 98% | 7.0 s | 0.59 g |
| Van | 2400 kg | 102% | 95% | 7.3 s | 0.54 g |

`fragility` multiplies a hit before it becomes damage: 1.4 for the hatch, 0.8
for the van.

## Controls

- **Pedals:** hold the brake at a standstill to engage reverse. In reverse,
  the brake pedal drives backward and the throttle brakes.
- **Keyboard throttle:** ramps open over about 0.3 s, so tapping isn't
  required to avoid wheelspin.

### Driving aids (`driving_aids.gd`)

First gear runs to about 24 m/s and makes more torque than the rear tires can
hold, so a floored car is at the limit of grip nearly everywhere on the oval.
With raw inputs a held key plus full throttle ended in a spin within a few
seconds. `DrivingAids` shapes the inputs of players (keyboard and gamepad) and
bots alike. Its limits are shares of what the ground under each tyre can give,
so they fit tarmac, clay and snow without a table per surface:

- **Pedal curve:** the throttle opens gently first, more so the less grip
  there is. The keyboard's ramp slows down with grip too.
- **Throttle** settles where the driven tyres pull hardest, with less
  wheelspin allowed the harder the car corners.
- **Brakes** ease off before a wheel locks; the rears get less in a turn,
  because a locked rear tyre has no side grip.
- **Lock** is held where the front tyres still grip (75% of their best slip
  angle), and a key turns the wheel over at a human pace. Steering into a
  slide always gets all of it.
- **Slides** are judged by where they'll be 0.2 s later and met with
  countersteer. Without the look-ahead the car swung from side to side.
- **Handbrake** turns the throttle and slide help off until 0.6 s after it's
  released: a flick starts a slide you can hold, a long pull spins the car.

It only shapes inputs, before they're applied and sent to the host. Turn it
off with `aids_enabled` on the player driver. Raise `FREE_SLIDE` for bigger
slides, `FRONT_SLIP` for sharper (and looser) turn-in.

Measured with a simulated keyboard driver (on/off keys, 0.17 s reactions,
full throttle), alone on the banked track, all six styles, two runs each:

| Track | Lap | Spins | Front minus rear slip angle, floored turn |
| --- | --- | --- | --- |
| Dirt | 25.6–28.2 s | 0 | +0.3° to +0.6° |
| Paved | 22.3–24.7 s | 0 | +0.3° to +0.5° |
| Snow | 35.3–38.3 s | 0 | −0.8° to −0.3° |

Positive is understeer. `test_car_specs.gd` keeps every style on every
surface within 3°.

## Known gaps (next)

- **Determinism:** the same round seed doesn't replay identically (Jolt
  threading / frame timing). Needed before networking (M4); tests avoid
  relying on exact replays.
- **Heavy towing:** with two cars aboard the truck can bog down to ~5 m/s.
  Plausible for a junk pickup, but worth a look during M5 balancing.
- **Damage:** it doesn't affect handling yet (M3).
- **AI:** `bot_driver.gd` is the benchmark wanderer; `chaser_driver.gd` is the
  real bot (follows the racing line, lines up on straights, attacks the ramp,
  rides, gives way when ahead of the rig).

## Damage (M3)

- **Input:** every tick `DHVehicle` reads the body's contact impulses (Jolt).
  Impulses from one collider are summed over up to 0.1 s (a crash spans a few
  steps) and applied as one impact at the impulse-weighted contact point.
- **Model:** `dh::damage::DamageModel`. Damage = (impulse − 3000 N·s) / 300,
  capped at 60 per hit, applied to the face hit (front/rear/left/right),
  with a share to the engine (front 35%, side 15%, rear 4%), the radiator
  (front 70%) and any wheel within 1.3 m.
- **Effects** (`HandlingModifiers` on `VehicleSim`): engine power fades from
  100% at 60 health to 35% just before death; wheel grip down to 60%; a bent
  front wheel adds steering pull; dead = no drive.
- **Calibration:** a sedan into a wall at ~6 m/s takes ~40 front, ~15 engine.
