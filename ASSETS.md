# Asset Provenance

Every non-code asset must be listed here with its author, source and license.
Default license for original contributions: CC-BY-SA 4.0.

| Path | Author | Source | License |
| --- | --- | --- | --- |
| `game/assets/sky/kloppenheim_02_4k.hdr` | Greg Zaal | [Poly Haven: Kloppenheim 02](https://polyhaven.com/a/kloppenheim_02) | CC0 1.0 |
| `unreal/Art/sky/farmland_overcast_2k.hdr` | Grzegorz Wronkowski | [Poly Haven: Farmland Overcast](https://polyhaven.com/a/farmland_overcast) | CC0 1.0 |
| `game/assets/textures/ground112/` | ambientCG | [Ground112](https://ambientcg.com/a/Ground112) | CC0 1.0 |
| `game/assets/textures/grass004/` | ambientCG | [Grass004](https://ambientcg.com/a/Grass004) | CC0 1.0 |
| `game/assets/textures/ground037/` | ambientCG | [Ground037](https://ambientcg.com/a/Ground037) | CC0 1.0 |
| `game/assets/textures/concrete034/` | ambientCG | [Concrete034](https://ambientcg.com/a/Concrete034) | CC0 1.0 |
| `game/assets/textures/rust009/` | ambientCG | [Rust009](https://ambientcg.com/a/Rust009) | CC0 1.0 |
| `game/assets/textures/gravel043/` | ambientCG | [Gravel043](https://ambientcg.com/a/Gravel043) | CC0 1.0 |
| `game/assets/textures/diamondplate008c/` | ambientCG | [DiamondPlate008C](https://ambientcg.com/a/DiamondPlate008C) | CC0 1.0 |
| `game/assets/textures/planks023a/` | ambientCG | [Planks023A](https://ambientcg.com/a/Planks023A) | CC0 1.0 |
| `game/assets/textures/muddytracks/` (`tread.jpg` aside) | Poly Haven | [Muddy Tracks](https://polyhaven.com/a/muddy_tracks) | CC0 1.0 |
| `game/assets/textures/muddytracks/tread.jpg` | Poly Haven | [Aerial Mud 1](https://polyhaven.com/a/aerial_mud_1) | CC0 1.0 |
| `game/assets/textures/numbers/digits.png` | Drawn from Noto Sans Condensed Black (The Noto Project Authors) | [Noto Fonts](https://github.com/notofonts/latin-greek-cyrillic) | Font: SIL OFL 1.1; image: CC-BY-SA 4.0 |
| `unreal/Source/DemolitionHill/Core/src/letters.inc`, letters of the Unreal port's paint jobs and accessories | Outlines of Alfa Slab One (The Alfa Slab One Project Authors) and Barlow Condensed Bold (The Barlow Project Authors) | [Alfa Slab One](https://fonts.google.com/specimen/Alfa+Slab+One), [Barlow](https://github.com/jpt/barlow) | SIL OFL 1.1 |
| `game/assets/textures/asphalt031/` | ambientCG | [Asphalt031](https://ambientcg.com/a/Asphalt031) | CC0 1.0 |

Each texture set was repacked from the source's colour, OpenGL normal,
ambient occlusion, roughness and displacement maps into `albedo.jpg`,
`normal.jpg` and `orh.jpg` (R = AO, G = roughness, B = height), at 2K for the
ground layers and 1K for the rest. Large binaries are stored with Git LFS.

## Car models

| Path | Author | Source | License |
| --- | --- | --- | --- |
| `unreal/Art/Sedan.glb` | Daniel Zhabotinsky | ["Chapman '73 - Low poly model"](https://sketchfab.com/3d-models/chapman-73-low-poly-model-f30b644b59b54e809355009dce463d47) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/Coupe.glb` | Daniel Zhabotinsky | ["Doutrive '78 - Low poly model"](https://sketchfab.com/3d-models/doutrive-78-low-poly-model-30700a84311c4bea9ef722f0773ce92a) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/Wagon.glb` | Daniel Zhabotinsky | ["Fairheaven SW '84 - Low poly model"](https://sketchfab.com/3d-models/fairheaven-sw-84-low-poly-model-aa0becb6e854422596cac6b21bf79787) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/Hatch.glb` | Daniel Zhabotinsky | ["Tiara GT '83 Tuned - Low poly model"](https://sketchfab.com/3d-models/tiara-gt-83-tuned-low-poly-model-59a0eaaa2af144b2956957e7032d0221) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/Van.glb` | Daniel Zhabotinsky | ["Shvan 92 Custom - Low poly model"](https://sketchfab.com/3d-models/shvan-92-custom-low-poly-model-46ebb084bed64843b8311d87fb0459d4) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/Muscle.glb` | Daniel Zhabotinsky | ["Phoenix 455 '71 - Low poly model"](https://sketchfab.com/3d-models/phoenix-455-71-low-poly-model-955edc733c6d44fabc0ad7c246a15896) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/Truck.glb` | Daniel Zhabotinsky | ["Lightbody '90 MD Pickup - Low poly model"](https://sketchfab.com/3d-models/lightbody-90-md-pickup-low-poly-model-3b3ac59245c44872b06ad85673be9643) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/Trailer.glb`, `unreal/Art/trailer/` | [jimbogies](https://sketchfab.com/jimbogies) | ["Trailer"](https://sketchfab.com/3d-models/trailer-b2dd63b6c34d4a3a934abcafa6924b98) | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `unreal/Art/zhabotinsky/` | Daniel Zhabotinsky | The textures of their models above | [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/) |

The cars and the truck, changed from the originals by `unreal/Scripts/fit_car.py`: resized to the
game's wheelbase, wheel arches opened up, bigger wheels, window glass left
out, panels cut apart along their gaps, large triangles split, textures
recompressed, the steering wheel moved to the driver's hands. The makes on their badges are
the author's inventions. The truck also got a hitch bar and beacons.

The trailer, changed from the original by `unreal/Scripts/fit_trailer.py`:
resized to the game's deck and ramp, the ramp cut loose, its tyres and rims
left out, textures recompressed.

## Drivers and fans

| Path | Author | Source | License |
| --- | --- | --- | --- |
| Bodies, faces, eyes, clothes, shoes and most of the hair in `unreal/Art/drivers/` and `unreal/Art/fans/` | Data Collection AB, Joel Palmius, Jonas Hauquier and the MakeHuman community | [MakeHuman](http://www.makehumancommunity.org), as packed in [ara3d-data 1.4.0](https://registry.npmjs.org/ara3d-data/-/ara3d-data-1.4.0.tgz) (sha256 `31493adf286a733f5c066eef152b1ce3c6e616f2e6a99041e69ab7a33caabb1e`) | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |

The fans are shaped, dressed, painted and moved by `unreal/Scripts/fit_fans.py`.
The drivers are shaped, seated, dressed and painted by `unreal/Scripts/fit_drivers.py`, which
also makes their beards, mullets, hats, glasses, tattoos, belts, cigarettes and
cigars from scratch. None of them is a real person, and the names on their caps
and cans are made up. A cast of fairground regulars who smoke at the wheel is
Jim Smith's idea, in [his version of the game](https://github.com/benzmac16v/demolition-hill)
(GPL-3.0-or-later); no model or texture of his is used.

## Sounds

Engines are computed while you play, not recorded. In the Unreal version the
ones close to you are a simulation of the gas in every cylinder and pipe,
adapted from [Firing Order](https://github.com/Meenic/firing-order) by Meenic
(MIT licence, kept in `unreal/Source/DemolitionHill/Core/src/gas_engine.cpp`).

Everything in `game/assets/audio/` (crashes, tyres, scrapes, glass, crowd,
horn) was cut, levelled and looped by `scripts/build-sounds.py` from these
Freesound recordings, using the site's high-quality Ogg previews. The licence
was checked on each sound's page on 2026-12-22.

| Recording | Author | License |
| --- | --- | --- |
| [Crowd Cheer](https://freesound.org/s/397434/) | FoolBoyMedia | CC0 1.0 |
| [crowd roar.WAV](https://freesound.org/s/449915/) | jonsept | CC0 1.0 |
| [R08-54-Large Crowd Cheering at Event.wav](https://freesound.org/s/480765/) | craigsmith | CC0 1.0 |
| [Generic Exterior Walla](https://freesound.org/s/634880/) | brunoboselli | CC0 1.0 |
| [Crowd.Yay.Applause.25ppl.Short.wav](https://freesound.org/s/139972/) | jessepash | CC0 1.0 |
| [Short Crowd Cheer.flac](https://freesound.org/s/182571/) | qubodup | CC0 1.0 |
| [Crowd shock.wav](https://freesound.org/s/324898/) | deleted_user_2104797 | CC0 1.0 |
| [Crowd gasp.wav](https://freesound.org/s/635110/) | RadioCounseling | CC0 1.0 |
| [Car Crash](https://freesound.org/s/237375/) | squareal | CC0 1.0 |
| [Car Crash (with Glass)](https://freesound.org/s/592388/) | magnuswaker | CC0 1.0 |
| [Crash.wav](https://freesound.org/s/420356/) | CogFireStudios | CC0 1.0 |
| [crash](https://freesound.org/s/545692/) | Feed_ | CC0 1.0 |
| [car crash long 1](https://freesound.org/s/807437/) | Logicogonist | CC0 1.0 |
| [Metallic_Slamming_Heavy_Many.wav](https://freesound.org/s/340598/) | mickyman5000 | CC0 1.0 |
| [Loud Bang Crashing Metal Chunk Dropped in Metal Dumpster](https://freesound.org/s/859154/) | qubodup | CC0 1.0 |
| [Big falling debris (crash)](https://freesound.org/s/703247/) | xkeril | CC0 1.0 |
| [Fall debris (crash)](https://freesound.org/s/703248/) | xkeril | CC0 1.0 |
| [Heavy metal clatter.wav](https://freesound.org/s/626811/) | EntoClash | CC0 1.0 |
| [Metal Sheet Hit](https://freesound.org/s/262516/) | Stereo Surgeon | CC0 1.0 |
| [Steel_Sheet_Banging.wav](https://freesound.org/s/340495/) | mickyman5000 | CC0 1.0 |
| [Hard metal impact](https://freesound.org/s/488589/) | ronnyver | CC0 1.0 |
| [metal thud](https://freesound.org/s/263620/) | zaneclampett | CC0 1.0 |
| [door metal big heavy close kinda slam thud echo offmic.wav](https://freesound.org/s/406197/) | kyles | CC0 1.0 |
| [metal-thud.wav](https://freesound.org/s/638613/) | CaptainYulef | CC0 1.0 |
| [Kicking_Dumpster.wav](https://freesound.org/s/344592/) | kmyers1316 | CC0 1.0 |
| [Car_hood-Slam-hollow-metallic.aif](https://freesound.org/s/86236/) | nmscher | CC0 1.0 |
| [metal heavy drag concrete oil drum.wav](https://freesound.org/s/452647/) | kyles | CC0 1.0 |
| [Sheet metal shake and drag.wav](https://freesound.org/s/62332/) | bsumusictech | CC0 1.0 |
| [Tires on Gravel Road 2](https://freesound.org/s/251662/) | OBXJohn | CC0 1.0 |
| [auto car or van stop brake skid gravel short.flac](https://freesound.org/s/637161/) | kyles | CC0 1.0 |
| [Gravel.ogg](https://freesound.org/s/536760/) | egomassive | CC0 1.0 |
| [Bricks/Stones/Rocks/Gravel Falling](https://freesound.org/s/567249/) | iwanPlays | CC0 1.0 |
| [BROKEN CAR WINDOW.wav](https://freesound.org/s/587928/) | thecommondanger | CC0 1.0 |
| [window breaking](https://freesound.org/s/613879/) | RangoAnimations | CC0 1.0 |
| [Glass Shattering and Falling](https://freesound.org/s/336425/) | 221Beimesche | CC0 1.0 |
| [Industrial Air Horn](https://freesound.org/s/131930/) | mcpable | CC0 1.0 |
| [AE0090 Volvo 740 GLE handbrake turn 01.flac](https://freesound.org/s/76804/) | audible-edge | CC0 1.0 |
| [CansFalling_Impacts_13](https://freesound.org/s/874532/) | BenParamoreAudio | CC0 1.0 |

## Generated content

`game/assets/signs/signs.png` (made-up sponsors) is painted by
`scripts/build-signs.py`; CC-BY-SA 4.0 like other original art. Lettering is
set in the URW base35 fonts, which aren't shipped.

Everything else is generated at runtime by GPL-3.0 code in this repository:

| What | Generated by |
| --- | --- |
| Car bodies, cabins, bumpers, grilles, lamps, trim, numbers | `game/scripts/vehicle/car_body_builder.gd`, `car_shape.gd`, `car_parts.gd` |
| Night fair (towers, catch fence, grandstand, crowd, parked cars, booths, Ferris wheel, tyres) | `game/scripts/track/fair_dressing.gd` |
| Berms, clods, sign placement, start gantry, hay bales | `game/scripts/track/track_details.gd` |
| Track, walls, infield geometry; tyre-wear map | `game/scripts/track/oval_track.gd`, `game/scripts/track/track_wear.gd` |
| Surface, car paint and tyre shaders | `game/shaders/` |
| Dust, sparks, smoke puffs, chain-link fence pattern | `game/scripts/vehicle/car_effects.gd`, `game/scripts/track/fair_dressing.gd` |
| Lump of mud for the Unreal port (`unreal/Art/Clod.obj`), its snow and flying dirt | A ball with its corners pushed about at random; `unreal/Scripts/import_art.py`, `unreal/Source/DemolitionHill/DHSpray.cpp` |
| What the Unreal port's cars wear with: chips, scratches, grime, mud, dents and smoke (`unreal/Art/wear/`) | `unreal/Scripts/wear_textures.py` |
| Landscapes of the Unreal port: trees, shrubs, cacti, corn, grass, boulders (`unreal/Art/land/`), the ground, water and buildings | `unreal/Scripts/grow_plants.py`, `unreal/Scripts/import_art.py`, `unreal/Source/DemolitionHill/Core/src/land.cpp`, `unreal/Source/DemolitionHill/DHLand.cpp` |
| Arcade races of the Unreal port: crates, items, plates, flames and their pictures (`unreal/Art/arcade/`) | `unreal/Scripts/build_items.py`, `unreal/Scripts/import_art.py` |
| Boards painted on the Unreal port's walls (`unreal/Art/boards.jpg`; firms that don't exist) | `unreal/Scripts/paint_boards.py`, with the letters above (SIL OFL 1.1) |
| Paint jobs and accessories of the Unreal port | `unreal/Scripts/paint_jobs.py`, `unreal/Scripts/gear.py`, `unreal/Source/DemolitionHill/Core/src/paint_sheet.cpp`, `gear.cpp` |
| Noises of the arcade items (synthesized) | `unreal/Source/DemolitionHill/Core/src/arcade_sound.cpp`, after `scripts/build-arcade-sounds.py` of [Jim Smith's version](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later) |
| Engine sounds (synthesized live) | `native/core/src/audio/engine_synth.cpp` |
| Font | Godot's built-in default font (MIT, part of the engine) |
