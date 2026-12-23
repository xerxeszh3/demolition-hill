# Demolition Hill in Unreal

The port of the game to Unreal Engine 5.9. The Godot game in `game/` stays as it is and is what this one is
measured against.

## What's here

| Folder | What it is | State |
| --- | --- | --- |
| `Source/DemolitionHill/Core` | Track shape, car specs, chassis, driving aids and a test driver in plain C++, on top of `native/core` | Matches the Godot game (see below) |
| `Tests` | Recordings of the Godot game and the test that holds `Core` against them | Runs without either engine |

There is no Unreal project yet. First goal: one drivable car on the banked dirt oval.

## Checking it against the Godot game

`Tests/record_reference.gd` drives all six cars on clay, asphalt and snow with the same keys for 15 seconds and
writes down where they go. `Tests/test_port.cpp` does the same with the port and compares:

```sh
cmake -S unreal/Tests -B build/port-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build/port-tests && ctest --test-dir build/port-tests --output-on-failure
```

The cars may differ by at most 0.25 m/s, 2 degrees and 1.5 m. Measured: 0.09 m/s, 0.6 degrees and 0.82 m. The test
stands a plain rigid body in for the engine, so it says nothing about Unreal's own physics.

After changing the Godot game's handling or track, record again (the command is at the top of the script) and
bring `Core` in line.

## Axes

`Core` keeps the axes everything was tuned in: metres, x right, y up, -z ahead, right-handed. Unreal is
centimetres, x ahead, y right, z up, left-handed. So a position or force (x, y, z) becomes (-z, x, y), and a
rotation or torque becomes (z, -x, -y).

## Licence

The code is GPL-3.0-or-later like the rest, which can't be combined with Unreal in anything that's handed out.
Sharing a build needs the written permission of everyone whose code or art is in it, first.
