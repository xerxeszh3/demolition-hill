# Mods for Demolition Hill in Unreal

Cars, paint jobs, accessories and tracks of your own: text files that say what a thing is made of. No tools, no Unreal, no programming, and nothing
in them can run, so there's no harm in trying somebody else's.

The idea and the files are those of the mods in Jim Smith's [Demolition Hill](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later). A mod made
for his game works here as far as this one can, and the other way round; [what doesn't](#not-here) is at the end.

## Where they go

*Mods* in the menu, then *Files*, opens the folder: `%LOCALAPPDATA%\DemolitionHill\Saved\Mods` for the game as you download it, `unreal/Saved/Mods` from the source. Put a mod there as it came: a
folder, a `.zip`, or a single `.json`. *Look again* reads them once more, *Add an example* puts a small one there to take apart, and each can be switched off.
What's wrong with a file is said on that page.

```
my-mod/
    mod.json
    cars/whippy.json
    paint/ninety-nine.json
    accessories/last-cone.json
    tracks/horseshoe.json
```

`mod.json` may be left out: `{"name": "My mod", "version": "1", "author": "Me", "about": "What's in it."}`.

Your cars come after ours at *Car*, the rest is in the *Body shop*. Bots use them as well. A `"comment"` may stand in anything and is left alone.
The tracks are what the track editor saves, see the [README](README.md#track-editor).

In *Play together* the others get your car, paint job and accessories from you as they see them, and don't need the files. Pictures in a paint job aren't sent: whoever hasn't got the mod sees
the job without them. What the host's game can't read is left off for everybody. In a career there are no mods.

## Cars

```json
{
    "name": "Whippy",
    "base": "van",
    "about": "Still plays the tune when it's hit.",
    "engine": "worn_four",
    "size": {"length": 5.1, "width": 1.9, "wheel_radius": 0.32},
    "shape": {"cabin": {"height": 1.25}},
    "drive": {"mass": 2050, "power": 0.8, "body": 0.9}
}
```

Only `name` has to be there. The car is made from `base`, stretched to its size: `sedan` (if you don't say), `coupe`, `wagon`, `hatch`, `van`, `muscle`, or one that
drives like his `fleet`, `wedge`, `econobox`, `cruiser`, `compact`, `minivan`, `midsize`, `suv` and looks like the nearest of ours.

| `size`, m | from | to | |
| --- | --- | --- | --- |
| `length`, `width` | 2.6, 1.2 | 14, 3.6 | more than 6.0 by 2.2 is made that here: the grid has no room for it |
| `wheelbase`, `track` | 1.0, 0.8 | 6.0, 3.0 | between the axles, and between the wheels of one |
| `wheel_radius`, `wheel_width` | 0.2, 0.1 | 1.0, 0.8 | From 0.5 on they climb over other cars and flatten them. `lift` helps, a high `height` tips it over |
| `lift` | -0.2 | 1.2 | how much higher it stands |

`shape.cabin.height` (0.2 to 4) is how high the cabin is above the doors; a sedan's is 0.53.

| `drive` | from | to | |
| --- | --- | --- | --- |
| `mass` | 200 | 30000 | kg |
| `power`, `brakes`, `body` | 0, 0, 0.1 | 50, 40, 10 | 1 is a sedan's engine, brakes, and how much it takes to break it |
| `firm`, `lean` | 0.2, 0 | 6, 10 | 1 is the base's springs, and how hard its bars hold it level in a bend |
| `height`, `balance` | -1, -2 | 1, 2 | m that its weight is higher than a sedan's, and behind the middle |
| `tires` | 1 | 60 | how sharply they answer the wheel; 10 is ours |
| `drag`, `final`, `gears` | 0, 0.5, 3 | 10, 20, 4 | the air's hold on it, the axle's gearing, three speeds or four |
| `locked` | 0 | 1 | both back wheels turn as one |

`physics` sets single figures of the simulation: `grip_scale`, `max_steer_deg`, `sliding_grip`, `peak_slip_ratio`, `peak_slip_angle_deg`, `relaxation_length`, `drag_area`,
`converter_multiplier`, `engine_brake_torque`, `handbrake_torque`, `axle_offset`, `locked_differential`.

`engine` is what you hear: `buzzy_four`, `worn_four`, `straight_six`, `holed_six`, `stock_v8`, `glasspack_v8`, `cammed_v8`, `open_header_v8`.

## Paint jobs

```json
{
    "name": "Ninety-nine",
    "about": "One flake or two?",
    "parts": [
        {"is": "shape", "points": [[0, 0.62], [5.4, 0.62], [5.4, 1.8], [0, 1.8]], "color": "#f6e9d2"},
        {"is": "text", "say": "ICES", "at": [3.2, 0.9], "height": 0.32, "color": "#d1477a", "edge": "white"},
        {"is": "number", "on": "top", "at": [0, 3.0], "height": 0.7, "color": "#d1477a"}
    ]
}
```

Parts are painted one over the other, on a car 5.4 m long, 1.7 high and 2 wide that is stretched to any other. `on` says where: `sides` (if you don't say), `left`, `right`, `top`.
On the sides x goes back from the nose and y up from the lowest edge, on top x is right of the middle and y back from the nose. What isn't painted keeps the car's own
colour. Up to 200 parts, everything within 12 m.

| `is` | needs | may have |
| --- | --- | --- |
| `shape` | `points`, 3 to 64 | |
| `line` | `points`, 2 to 64, `width` | |
| `disc` | `at`, `radius` | |
| `checks` | `from`, `to`, `step` | |
| `text` | `say`, up to 24 letters, `at`, `height` | `turn` in degrees, `edge`, `font`: `slab` or `narrow` |
| `number` | `at`, `height` | the same; it's the one chosen in the Body shop |
| `picture` | `file`, `at`, `size` | `turn`; a `.png` or `.jpg` beside the recipe |

All may have a `color` (`"#d1477a"`, `"#d1477a80"` to let half of what's below through, or a name such as `"orange"`) and `"mirror": true` for a second one on the other
side of the middle. `{number}` in a text is the number too.

## Accessories

```json
{
    "name": "Last cone",
    "mount": "roof",
    "about": "It isn't melting. It's fibreglass.",
    "effect": {"weight": 18, "drag": 0.1},
    "loosens": 50,
    "parts": [
        {"is": "cylinder", "at": [0, 0.37, 0], "radius": 0.05, "top": 0.19, "height": 0.7, "color": "#c98a3d"},
        {"is": "ball", "at": [0, 0.82, 0], "size": [0.44, 0.24, 0.44], "color": "#fff7e6"},
        {"is": "pipe", "points": [[0.5, 0, 0.5], [0.08, 0.3, 0.08]], "radius": 0.012, "look": "chrome", "mirror": true}
    ]
}
```

A car has room for one on each `mount`: `roof`, `hood`, `trunk`, `front`, `rear` and `sides`. Everything is in metres from there, x to the right, y up and z to the back.

| `mount` | Where 0, 0, 0 is | Room | Comes off |
| --- | --- | --- | --- |
| `roof` | the middle of it | 1.45 wide, 1.5 long | by itself |
| `hood` | the middle of the lid, tilted with it | 1.6 wide, 1.3 long | with the hood |
| `trunk` | the same; the back of the roof if there's no flat lid | 1.6 wide, 0.8 long | with the trunk, or by itself |
| `front`, `rear` | the middle of the bumper | 1.9 wide | with the bumper |
| `sides` | the right one, 0.3 above the sill, between the wheels; the left one is the same in a mirror | 2.1 long | by itself |

Where a car has less room the thing comes smaller. With `"stretch": true` it's made as wide as there is (as long, on the sides).

| `is` | needs | may have |
| --- | --- | --- |
| `box`, `ball` | `size`, all three ways | `at`, `turn` |
| `cylinder` | `radius`, `height` | `top`, its radius up there, 0 for a cone; `at`, `turn` |
| `pipe` | `points`, 2 to 64, `radius` | |
| `plate` | `points`, 3 to 64, flat | `thick`, 0.01 if you don't say |
| `text` | `say`, `height` | `at`, `turn`; it faces the back, and `{number}` is the car's |

`turn` is in degrees about x, y and z. All may have a `look` (`matte` if you don't say, `chrome`, `paint`, `lamp`), a `color`, `"mirror": true`, and lamps a `glow` from 0 to 1. A white
part with the look `paint` has the colour of the car.

`effect` says what it does, all of it if you like: `weight` in kg, `power`, `grip` and `body` as times what the car has (`1.05` is 5% more), `drag` in m². More power and grip are gone when
the thing is; its weight and drag stay until the car's repaired. A car carries no more than it weighs itself.

`loosens` (45) and `drops` (18) are how much of that side's health is left, in percent, when something that comes off by itself starts to hang and when it falls. The hood, trunk
and bumpers have their own.

## Not here

- Models: a `.glb` of a car or an accessory isn't shown. A car then looks like its base, an accessory needs `parts` as well.
- Of a car's `shape` only the cabin's height, of its `wheels` nothing: it has those of the car it's made from.
- `front_drive`, `slip`, `give` and the roll centres and roll steer of `physics` are read and do nothing.
- `price` is read, but the career here sells only its own cars.
