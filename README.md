# Demo Hill

> Working title.

A free, open source, online multiplayer party game based on the county-fair
"king of the hill" demolition derby: junk cars on a dirt oval chase a pickup
towing a trailer. Drive onto the trailer and stay on it for one full lap to
win. Everyone else is trying to knock you off.

**Status:** alpha. Every milestone through M6 is done; see
[the project plan](docs/PROJECT_PLAN.md) and the open
[assumptions](docs/ASSUMPTIONS.md).

**Platforms:** Linux and Windows, with Steam Deck as a first-class target.

## Playing

- **Play offline** against bots, or **Host game** and have friends **Join**
  by typing the address shown in your lobby. Everyone needs to be on the
  same network: at home that's automatic (games also show up in a list);
  over the internet, put everyone on one VPN such as Tailscale or ZeroTier.
  Up to 16 players; bots fill the empty slots.
- Pick your paint, body style and number in the menu. Styles differ in
  weight: a hatch darts about and gets shoved around, a van is slow to start
  and hard to move. The host picks the track: dirt, paved or snow (dressed
  for Christmas).
- **Settings** has quality presets (a Steam Deck preset is chosen
  automatically on a Deck), render scale, fullscreen, vsync and volume.
- **The rules:** a car counts as on the trailer when at least two wheels are
  on it and its middle is over the deck. Stay on for one full lap of the
  truck to win. A second car still aboard when the winner finishes takes
  2nd. A lapped car can't score until it gets back on the lead lap. Wrecked
  cars are out (you can then spectate). There's no time limit.

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Throttle / brake (reverse when stopped) | W / S | RT / LT |
| Steer | A / D | Left stick |
| Handbrake | Space | A |
| Reset car | R | Y |
| Camera | C | Back |
| Next round (host; twice to restart early) | Enter | X |
| Leave (press twice; the host takes everyone to the lobby) | Esc | Start |
| Spectate: switch car | A / D | Left stick |

**Updating:** the menu says when a new version is out; press **Update and
restart**. Everyone in a game needs the same version.

## Building

Requirements: CMake ≥ 3.25, Ninja, a C++17 compiler, Git LFS, and Godot 4.8.

```bash
git clone --recurse-submodules <repo-url>
cd demolition-hill

# Godot 4.8 (verified download); or install it yourself
scripts/install-godot.sh            # prints the path to the binary

# Native code (vehicle physics, rules) → game/bin/
cmake --preset linux-debug
cmake --build --preset linux-debug -j
ctest --preset linux-debug

# Run the game / tests
scripts/import-project.sh            # first time only (see script for why)
godot --path game
godot --headless --fixed-fps 120 --path game --script res://tests/run_tests.gd
```

Windows DLLs cross-compile from Linux with MinGW-w64:
`cmake --preset windows-cross-debug && cmake --build --preset windows-cross-debug`.

Release builds (`linux-release`) link libstdc++ statically so they run on
SteamOS and older distros. On Fedora this needs `libstdc++-static`.

### Releasing a new version

```bash
scripts/release.sh 0.2.1 "What changed, in a line or two"
```

This sets the version, builds Linux and Windows downloads in a container and
publishes them on the GitHub releases page. Players then see an **Update and
restart** button in the menu. `BUILD_ONLY=1` stops before publishing, leaving
the zips in `dist/`.

### Network test

```bash
scripts/net-smoke-test.sh godot 50 2   # host + client on localhost, 50 ms lag, 2% loss
```

### Benchmark

```bash
godot --path game res://scenes/benchmark/benchmark.tscn -- --cars=16 --seconds=20 --out=bench.json
```

## Layout

| Path | Contents |
| --- | --- |
| `game/` | Godot project (scenes, GDScript, assets) |
| `native/core/` | Engine-independent C++ (physics, rules), unit tested with doctest |
| `native/extension/` | Thin GDExtension bindings exposing the core to Godot |
| `thirdparty/godot-cpp/` | godot-cpp submodule (pinned) |
| `docs/` | Plan and design docs |

## License

Code: [GPL-3.0-or-later](LICENSE). Assets: CC-BY-SA 4.0 unless noted in
[ASSETS.md](ASSETS.md).
