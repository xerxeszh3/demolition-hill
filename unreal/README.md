# Demolition Hill in Unreal

The port of the game to Unreal Engine 5.9. The Godot game in `game/` stays as it is and is what this one is
measured against.

## What's here

| Folder | What it is | State |
| --- | --- | --- |
| `Source/DemolitionHill/Core` | Track shape, car specs, chassis, driving aids, a test driver, the racers' traffic sense, crashes, a race's rules, arcade races with their crates and items, a derby's with its arena and bots, the truck and trailer with the hill's rules and bots, the weather and what it does to the grip, the landscape round each layout, career mode's book-keeping, what tyres throw up and leave behind, everything you hear, and what goes over the network, in plain C++, on top of `native/core` | Drives like the Godot game but for the tyres and springs, and crashes its own way (see below) |
| `Source/DemolitionHill/DH*` | The Unreal side: cars, the truck and its trailer, track, the county fair round it and the land round that, flying dirt and tyre tracks, falling snow and rain, sky and light, headlights, camera, menus, sound output, self-test | King of the hill, a race, a figure 8, a demo derby or an arcade race against seven others, at any time of day and in any weather, or a career of them |
| `Source/DHPicture`, `Shaders` | AMD's FSR in the place of Unreal's upscaler, and Anti-Lag 2 | Works; without `Scripts/get_fsr.py` it's left out |
| `Art` | The cars and their textures (from `Scripts/fit_car.py`), the eleven drivers (from `Scripts/fit_drivers.py`), the twelve fans in the stands and how they move (from `Scripts/fit_fans.py`), a wheel and noise from the Godot game, a lump of mud, and a cloudy sky | |
| `Scripts/fit_car.py` | Turns a downloaded car model into one of ours: size, wheels, panels that come off. All six cars and the truck are ([ASSETS.md](../ASSETS.md)) | Works |
| `Scripts/fit_drivers.py` | Makes the people who drive out of MakeHuman's, seated and with their hands on the wheel | Works |
| `Scripts/fit_fans.py` | Makes the fans out of the same people, lighter, and the ten things they do: watch, chat, clap, wave, jump... `--look FILE.png` draws them | Works |
| `Scripts/paint_boards.py` | Paints the advertisements on the track's walls, `Art/boards.jpg` | Works |
| `Scripts/grow_plants.py` | Grows the landscapes' trees, shrubs, cacti, corn, grass and boulders into `Art/land`; `--look FILE.png` draws them | Works |
| `Scripts/build_items.py` | Builds the crates of arcade races, what's in them and its pictures into `Art/arcade` | Works |
| `Scripts/wear_textures.py` | Makes the pictures of chipped paint, scratches, grime, mud, dents and smoke in `Art/wear` | Works |
| `Scripts/fit_trailer.py` | The same for the trailer and its ramp | Works |
| `Scripts/get_fsr.py` | Fetches AMD's libraries for it into `build/fsr`, at one fixed version and checked | Works |
| `Scripts/release.py`, `Scripts/installer.iss` | Make what `Scripts/package.bat` has built into a zip and an installer to hand out | Works |
| `Scripts/import_art.py` | Makes Unreal materials and meshes out of `Art` and `game/assets`, and brings the recordings over | Works |
| `Tests` | Recordings of the Godot game and the test that holds `Core` against them | Runs without either engine |

## Landscapes

Each layout has a landscape of its own, in every weather, at every time of day and in the snow:

| Layout | Where it is |
| --- | --- |
| Oval (king of the hill and race) | A county fair among farm fields: barns, silos, corn, hedgerows, a water tower |
| County loop (arcade race) | The same fair and fields, with the track winding through them |
| Figure 8 | A scrapyard in the red desert: stacked wrecks, cacti, mesas |
| Road course | A valley of spruces with a lake, cabins and snowy peaks |
| Arena | A harbour town: warehouses, containers, cranes, ships, and a skyline that lights up at night |

`Core/src/land.cpp` decides how high the ground is, what grows on it and what stands where; `DHLand.cpp` builds it. All of it is
scenery: nobody can drive there. On a Steam Deck the trees are simpler, end sooner, and the street lamps light nothing.

## Career

*Career* in the menu: you start with $1,200, buy a used car and take it to one event after another. Whatever happens to it
stays that way, dents, lost panels, broken windows and all, until you pay to have the engine, the radiator, the body or the
wheels mended. An engine under 15 % can't enter; if nothing you own runs and you can't afford anything that does, somebody
gives you an old hatch.

There are five leagues, from the backyard (3 others, $500 for the winner, nothing to enter) over the county fair, regional and state
to the national final (15 others, $4,000, and $400 to enter). Enough wins move you up: 2, 3, 3, 4, and one national win makes
you champion. The second gets half the purse and the third a quarter, but for the trailer, where only two are paid. The further
up, the quicker and rougher the others, the better their cars and the worse the weather. After each event there's a new
week, with one of every kind of event, always a free one among them, and five other cars for sale. There's no second try: Enter twice, *Leave* or closing the
game in the middle of an event ends it without a prize, and the car stays as it is then.

It's saved after everything you do, in `Saved/Career/career.txt`. A file that can't be read is kept beside it as
`career-broken-...txt`, and a new career begins. The rules are `Core/src/career.cpp`, the pages `DHCareer.cpp`. Rules, prices
and leagues follow the career mode of Jim Smith's [Demolition Hill](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later).
You start with a set of all-terrains; the other five cost $180 to $350, last for ever and fit every car you'll own. The page of events
says whether you're on the right ones. Accessories, which his has too, aren't in this one.

## Tyres

Six sets, in the menu (*Tyres*, for free) or bought in the garage of a career. Mean laps of the oval and of the road course, in
seconds, as `Tests/test_tyres.cpp` drives them:

| | All-terrains | The best | |
|---|---|---|---|
| Dry clay | 23.5 / 31.0 | 22.6 / 29.8 | Dirt tyres |
| Wet clay | 25.8 / 34.6 | 24.8 / 33.1 | Mud tyres |
| Dry asphalt | 21.4 / 27.4 | 19.9 / 25.6 | Slicks |
| Wet asphalt | 24.3 / 31.7 | 22.1 / 29.2 | Rain tyres |
| Snow | 31.0 / 40.5 | 28.5 / 37.2 | Snow tyres |

The wrong ones cost more than the right ones win: slicks take 31.9 / 42.4 on wet asphalt and 40.1 / 53.0 on snow. The
deeper the water and the faster you go, the more it floats a tyre without channels. All-terrains are what the rest of the game was
tuned on, so nothing has changed for them. Tyres don't wear, and all stand alike on the trailer's deck. Half of the bots
fit the best set for the track and weather; in a career it's the more of them the higher the league. The rules are
`Core/src/tyres.cpp`; the figures and the treads follow Jim Smith's
[Demolition Hill](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later).

## Ruts

On clay and snow the ground gives way. Every tyre, everybody's, presses it in by the load it carries, more when it slides or spins, and
heaps half of what it pushes out beside its line. A second wheel in the same line goes less far in than the first: after n of them it's
as deep as the first one times the cube root of n, up to

| | First tyre | Deepest |
|---|---|---|
| Packed clay, packed snow | 4 mm | 4.5 cm, 4 cm |
| Loose clay by the wall | 15 mm | 10 cm |
| Mud | 28 mm | 12 cm |
| Deep snow | 45 mm | 13 cm |

What's drawn is what's driven on:

- Each wheel has a weight of its own between two springs, the tyre and the car's. In a groove the car leans that way; holes at speed
  throw the wheels about and spare the body; holes that come 1.4 times a second, as fast as the springs bounce, have it wallow. A tyre
  holds by what it presses on the ground with, so it lets go behind a bump: braking from 45 mph over holes takes 6 % further.
- The side of a groove pushes a tyre back into it, and has to be climbed to get out. With the wheel hardly turned the car stays in;
  turned far it gets out, but goes half as far aside as on flat ground.
- Untouched ground holds a wheel back by what it sinks in; in a line that's been driven it rolls easily. Loose clay in a line gets
  firmer (12 % more grip), packed snow gets icier (13 % less), and heaps are loose.
- Mud never packs. Worked through by wheels it has up to 15 % less grip and stays as heavy to roll through. A rut's sides are too steep
  for it and slide in: in the wettest spots one of 9 cm is 7 cm deep three minutes later. Rain stands in it and holds a tyre back by the square of
  its speed, as in NASA's and the FAA's formula for standing water.
- A locked wheel pushes a wedge of loose clay, mud or deep snow ahead of it and stops sooner than one that rolls: in
  [NHTSA's tests](https://saemobilus.sae.org/content/1999-01-1287) cars whose anti-lock brakes keep them from it took 27 % further on loose gravel. On
  packed clay and snow there's nothing to push.

In a derby, a bot that has dug itself in straightens its wheels and rocks to and fro until it's out. Deep snow and mud make for slower hits, so there
every knock costs more than on dry clay.

A track begins with a little left from earlier rounds, and what's dug stays from round to round until the next track is loaded. Playing
together, the host's ground counts: it sends what has changed, worst first, up to 30 pieces of 4 m a second, and once told a guest's is within 2 mm of it. The ground is
flat for the eight's crossing, where two pieces of the lap meet. The rules are `Core/src/ruts.cpp`. How deep, how much is heaped up
and how firm it gets are our estimates; the shape of it follows Bekker's work on wheels in soil.

## Gamepads

Xbox gamepads, and whatever Windows takes for one, work through Unreal. PlayStation's DualShock 4 and DualSense are read directly
(`DHGamepad.cpp`, `Core/src/gamepads.cpp`), by cable or Bluetooth, without Steam or DS4Windows; if either of those is already
translating for one, it's left to them. The menus and hints use the names on the gamepad that you're holding. Crashes, sliding tyres, rough
ground and the rev limiter shake it; *Gamepad's rumble* in the settings says how much. The right stick looks around.

## Steering and sliding

How much of it is done for you is up to *Driving help*, under *Controls*:

| | Spinning wheels, locked brakes | Steering |
|---|---|---|
| None | Yours | Yours |
| Pedals, to begin with | Eased | Yours |
| Everything | Eased | Slides are caught and held for you, as described further down |

With the steering yours, the wheel at speed turns the front wheels as far as they can use in a steady bend. Steer into a skid and they go as far as the slide
does and 8 degrees more; let go and caster turns them towards where the car is going. Nothing countersteers for you: floored in a bend the tail comes out by 25
to 90 degrees, by car and by ground, and who keeps the wheel turned in goes round. Somebody who sees it 0.18 s late and has only keys can hold a slide in every
car on every surface (`Tests/test_handling.cpp`). The rules are those of Jim Smith's Demolition Hill.

The cars have most of their roll stiffness at the front, and front tyres with 3 % less grip than the back ones: turned in and left alone they push wide instead
of spinning. Bots still drive with everything, and online each player's own choice counts.

With *Everything*, the driving aids (`Core/src/driving_aids.cpp`) turn the front wheels as far as the tyres can use at that speed, and no further: the muscle
car gets 90% of its grip out of a turn at speed, where it used to get about 80%. Pull the handbrake in a turn and the
tail comes out to some 26 degrees, not round. Keep your foot down and it stays there: the rear tyres spin and push the car on
round the bend, steering out of the slide takes it wider and steering in brings it tighter. Lift, or steer straight, and it comes back into line.
Let go of the wheel in a slide and the front wheels turn towards where the car is going, as caster has them do: on snow it's
straight again in under 2 seconds instead of 3 to 5.

The brakes work in a turn as well. The front tyres are left half of their best slip angle and brake with the rest, so a car with the
wheel hard over and a foot on the brake loses some 0.45 g on clay and asphalt, where it used to lose 0.25, and still turns. The share
of the front brakes follows each car's weight.

A gamepad's stick is no key: at speed most of its way is for the few degrees the tyres can use (`DrivingAids::stick`). All the way
over is the same as a key. A bent front wheel pulls as hard as it does in the Godot game, and no longer nearly three times that.

The Godot game steers as it always did.

## King of the hill, broken down

A car whose engine dies isn't out: R puts it back on the track 40 m ahead of the truck, repaired (in a career only patched up, and it
costs what it costs). It has to go all the way round to reach the ramp; to wait for the trailer to come by counts as being lapped. Bots
are back after six seconds. The trailer's deck holds tyres better than it did, in the rain above all, the truck takes its turns a little
slower in the rain, and leaning on somebody up there no longer makes them slide.

## Arcade races

*Arcade race* under *Game* in the menu, on a circuit of your choice: the county loop, 1.5 km and 22 m wide, made for it, or the oval,
the figure 8 or the road course. Rows of crates stand across the track. Drive through one, and once it has come open you have something to use:
F, or the right one of the four buttons (B, Circle). With Ctrl held, or the left stick pulled back, a throw goes over your shoulder.

| Item | What it does |
| --- | --- |
| Nitro | Two or three seconds of blue fire out of the back |
| Oil slick | Lies behind you for half a minute; whoever drives over it spins, you too |
| Wrench | Flies straight ahead and spins whoever it hits |
| Toolbox | Three wrenches |
| Cherry bomb | Bounces along, and throws everybody near about when it goes off |
| Spare tire | Rolls on and bounces off the walls |
| Tow hook | A strap to the car ahead: it pulls you up and holds them back |
| Mud bucket | On the windshield of everybody ahead |
| Scrap armor | Plates all round that stop the next hit |
| Duct tape | Mends your car |

The further back you are the better what you find. The cars have more power and grip than otherwise, and take less harm; a wreck is towed back
onto the track, repaired. The others smash crates and use what's in them as well, and everything works online: the host decides, and everybody sees the same.
It follows the arcade mode of Jim Smith's [Demolition Hill](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later), which had the idea, the items and
their rules; the track, the models, the pictures and the sounds here are our own, the sounds after his recipes. `Core/src/arcade.cpp` has the rules, `DHArcade.cpp` shows them.

## Track editor

*Track editor* in the menu has the tracks you've drawn and three that come with the game: Lucky Horseshoe, Rattlesnake and Timberline.
*New track* puts four corners on an empty field. Drag them about, and the road follows; click for another corner, and drag the
chequered line to where the race should start. A track has 3 to 40 corners, is 16 to 26 m wide and 300 to 2,600 m round, leans up to 10 degrees
in its bends and lies in farmland, a desert or the mountains. Red rings show where it can't be built yet, and say why.

| On the map | Mouse and keyboard | Gamepad |
| --- | --- | --- |
| Move a corner or the start line | Drag it | Left stick, A or Cross to pick up and put down |
| Add a corner | Click where there's none | A or Cross where there's none |
| Take one away | Right click, or Delete | Y or Triangle |
| A tighter or wider bend | Q and E, or Shift and the wheel | Shoulder buttons |
| Move the map, zoom | Drag with the right button, wheel | Right stick, triggers |
| Undo, redo | Ctrl+Z, Ctrl+Y | D-pad left, right |
| See all of it | F | D-pad down |
| Test drive | F5 | X or Square |
| Save | Ctrl+S | Start |

T, or pressing the left stick in, goes over from the road to what stands beside it: tyres, hay bales, food booths, trees, parked cars, bushes, boulders,
lamp posts, containers, wrecks, barns, houses and water towers, up to 400 of them.

| Scenery | Mouse and keyboard | Gamepad |
| --- | --- | --- |
| The next sort of thing | N, or *Put down* in the menu | Press the right stick in |
| Put one down | Click where there's none | A or Cross |
| Move one | Drag it, with Ctrl in steps of 5 m | A or Cross to pick up and put down |
| Turn it | Q and E, or Shift and the wheel | Shoulder buttons |
| Take it away | Right click, or Delete | Y or Triangle |
| Back to the road | T | Press the left stick in |

A new one looks at the road by itself. Nobody can run into them, so they have to stand clear of the walls: one in red is too near. Trees and houses are the landscape's own:
a cactus and a shack in the desert, a spruce and a cabin in the mountains. The thin outlines are what the fair puts there; it makes way for whatever you put down, and
a stand with something in its place isn't built.

It can all be done without a mouse too: Tab goes from corner to corner, the arrows move the cursor, Space picks up and puts down, and L puts the
start line there. The test drive is on the ground and in the weather that the menu has, with some others; F5 brings you back to the drawing board.

A saved track is one more *Circuit* for races and arcade races, by yourself or with others. The host's track goes over to everybody
who joins, and *Keep the track* in the lobby puts it on their own list, with all that's beside it. Each track is a file of its own in `Saved/Tracks`, to give to somebody else. What
isn't saved is kept as well if the game closes.

The idea, and the files, follow the track editor of Jim Smith's [Demolition Hill](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later). Tracks
are meant to go from one game to the other: tyres, hay, booths, trees and parked cars are his and stand in the same places, the landscape and the other eight sorts of things go into the
file's comment, which his game leaves alone, and what only his knows stays in the file. `Core/src/own_track.cpp` makes a road of the corners and says
what's wrong with them, `DHTrackMap.cpp` is the map, `DHTracks.cpp` the files.

## Mods

*Body shop* in the menu has paint jobs, a number for them, and things to bolt on the roof, the hood, the trunk, the bumpers and the sides: ten and fourteen come with the game. They bend with the
car, leave with the panel that they're on, and some change how it drives. *Mods* lists what players have made: cars, paint jobs, accessories and tracks, each a text file
in `Saved/Mods`. [MODDING.md](MODDING.md) says how to make them. A third of the bots have been to the body shop, and a quarter bring a mod's car if you have any.
Playing together everybody sees what everybody else has, whether they have the mod or not, and the bots pick from the host's. In a career there are none.

The idea, the files, how a paint job goes round a car and how accessories come loose follow the mods of Jim Smith's [Demolition Hill](https://github.com/benzmac16v/demolition-hill)
(GPL-3.0-or-later). `Core/src/outfit.cpp` passes them round, `Core/src/mods.cpp` reads the files and makes cars of them, `paint_sheet.cpp` paints, `gear.cpp` builds accessories, `DHMods.cpp` finds it all, and
`Scripts/paint_jobs.py` and `Scripts/gear.py` have what comes with the game.

## Horn and view

H, or the left one of the four buttons (X, Square), is the horn: a meep in the hatch, two tones in the sedan, coupe and van,
deeper ones in the wagon and the muscle car. Everybody hears it, online too. V, or pressing the right stick in, takes you to the driver's seat and back.
In there you hear your own engine through the bulkhead and the others through the glass. C, or pressing the left stick in,
looks back for as long as you hold it: from behind the car you see what's chasing you, and from the seat you lean over to see out of the
back window, if the car has one.

Whoever honks with their side window broken also puts an arm out and a middle finger up. Everybody sees that as well.

## Graphics

*Settings*, *Graphics*. Everything takes effect at once, so you can look at the car while you change it.

* *Upscaling* fills in what isn't drawn: Unreal's TSR, TAA, which is quicker and softer, or AMD's FSR. With a Radeon RX 7000 or 9000 that's
  FSR 4, which has learnt how; on other cards AMD's library takes FSR 3.1. It needs DirectX 12 and shader model 6.
* *Resolution* says how much is drawn, by FSR's names: native, quality (67 % each way), balanced (59 %), performance (50 %) and ultra
  performance (33 %). They go for TSR and TAA as well.
* *Less delay* is Anti-Lag 2 on a Radeon and Reflex, with or without boost, on a GeForce.
* *Advanced* has ray tracing, motion blur and each quality by itself. *Count them* shows the frames a second.

FSR isn't AMD's plug-in, which there isn't for Unreal 5.9 yet, but their library in Unreal's own place for one (`DHPicture.cpp`). It's in the
game once `python unreal/Scripts/get_fsr.py` has fetched it, before you build. There's no DLSS: NVIDIA's licence doesn't let it go together with code
under a licence like ours. There's no frame generation either.

## Made for Linux

```sh
unreal/Scripts/package.sh /path/to/UE_5.9
python3 unreal/Scripts/release.py VERSION --linux
```

make the game as a folder that runs on Linux without Proton, `build/package/Linux`, and a zip of it. Unreal can't build the Windows version there. This one
doesn't update itself.

## On a Steam Deck, or without Unreal

```bat
unreal\Scripts\package.bat "C:\path\to\UE_5.9"
```

makes a folder of about 700 MB, `build\package\Windows`, that runs by itself on any PC with Windows and DirectX 12, and on a Steam Deck through
Proton. The first time takes a while, later ones a few minutes. On the Deck:

1. Hold the power button, *Switch to Desktop*, and copy the whole `Windows` folder over: from a USB stick or an SD card, or over the network.
2. In Steam there: *Games*, *Add a Non-Steam Game*, *Browse*, and pick `DemolitionHill.exe` in that folder.
3. Its *Properties*, *Compatibility*: tick *Force the use of a specific Steam Play compatibility tool* and take the latest Proton.
4. Back to Gaming Mode; it's in the library under *Non-Steam*. The first start takes longer.

Steam tells the game that it's on a Deck, and the first time it sets itself up for one: the *Low* quality, 60 frames a second at most, and a
picture that gets a little softer rather than slower when there's much going on (*Resolution* on *Automatic*, 60 to 100% each way; any other choice
stays put). There's no ray tracing unless you turn it on, and whatever the quality no Nanite, and at night only the two nearest light towers throw shadows. Names and
codes are typed with the buttons: A on the row brings up the letters; a finger on the screen works as well. All of it's in the settings to change. Your career and
settings are in Proton's folder for the game, so they stay when you copy a newer version over the old one at the same place.

To hand it out:

```bat
python unreal\Scripts\release.py 0.2.0 "C:\path\to\Inno Setup\ISCC.exe"
```

puts a zip for all of these, an installer for Windows and their checksums into `build\release\0.2.0`, with the name of whoever built it taken out. The
installer is made by [Inno Setup](https://jrsoftware.org/isinfo.php); without its `ISCC.exe` there's only the zip. It's for one user, so it asks for no administrator, and
updating or uninstalling leaves careers, settings, tracks and mods where they are. Neither is signed, so Windows warns about both.

So far this has only run on a PC that pretended to be a Deck. If you try it on one, the *Performance Overlay* (the button with the three dots) shows the
frame rate.

## Playing together

*Play together* in the menu: one of you hosts, the others join, up to 16 cars with the bots. The host's
lobby shows a code such as `BCDFG-23456`: type it, or copy and paste it, and you're in, wherever you are, without a VPN, an open
port or an account. Games on the same network appear by themselves, and the host's addresses still work on one network or VPN.
Everybody needs the same version.

The code is the key: both sides work out the host's address and the encryption from it, so there's no list of games
anywhere, and every lobby has a new one. Whoever has it can join. A small library (`Link/`, in Rust, on
[iroh](https://github.com/n0-computer/iroh)) then finds a way straight through both routers, or goes by a relay if there's none;
your ping says so. To find each other, and for the relay, it uses n0's free public servers. They see both internet
addresses and how much is sent, not what, and nobody promises that they're always up. Hosting asks them for a code at once; without
internet you host all the same, by address. The library and the idea are Jim Smith's
([Demolition Hill](https://github.com/benzmac16v/demolition-hill), GPL-3.0-or-later); codes of his game don't work in this one.

The round runs on the host's PC. Guests send what they do with the wheel and pedals and get everybody's place 30 times
a second; their own car drives at once and is put right gently (`Core/src/snapshot.cpp`). Damage, holds, laps and
winners are the host's. Nobody's menu stops the round, whoever comes in the middle of one is in the next, and the
first two get 2 points and 1. When the host leaves, the game is over.

A mod's car, a paint job or an accessory goes round as a number worked out from its file. Whoever doesn't know the number asks for the file, once, checks
that it's the one that belongs to it, and reads it as carefully as one of their own: they're lists of sizes and colours, and nothing in them runs. The
host asks its guests and the guests ask the host. A round begins for you once you have all of it, or have waited 20 seconds for one that doesn't come; that one is
then the car of ours that it's made from.

`DHNet` is the socket, `DHOnline` the round, `Core/src/session.cpp` who's there, `Core/src/link.cpp` what has to
arrive. Measured with two copies on one PC, on a line of 90 ms each way with up to 40 ms of jitter and 3 % lost: your
own car is 0.03 to 0.05 m from where the host has it on average, the others about 0.1 m. When somebody is stopped dead by
a crash you see it a quarter of a second late, and up to 3 m off.

## Crashes

In the Godot game cars are stiff boxes that bounce off each other. Here what sticks out beyond a rigid core folds
(`Core/src/crumple.cpp`, `Core/src/crash.cpp`): a wall at 31 mph takes a car about 75 ms and half a metre of its nose, at
38 g. A hit from another car, off to one side, swings you round and costs up to 60 % of the grip at that end for most
of a second. Walls don't shake you, and leaning on somebody leaves no dent. The truck and the trailer don't fold. The
dents you see come in over the same 75 ms (`UDHBodywork::Fold`).

Two cars only stop each other if their cores are in each other's way. When it's no more than a corner, that corner folds
as far as it can and tears loose, and they get past: 10 cm of one, head on at 20 mph each, costs a third of the speed and
hardly any health. Pieces that lie about fly off when somebody drives into them (`Core/src/debris.cpp`); the car doesn't
feel it, and everybody in a game over the network sees them fly their own way.

A part gets more corners before it's first bent (`dh::port::refine`; not on a Steam Deck or at the *Low* quality), and once the hit has moved them the metal is
pulled back until hardly any of it is more than a tenth longer than it was (`Sheet::hold_together`): it folds, where it used to break into shards.
Where it's bent, folded sharply or rubbed, the paint cracks and goes down to the primer and then to the steel, and an engine that burns blackens
what's round it. All that is one block of HLSL, `PAINT` in `Scripts/import_art.py`. It lays its pictures on from the side a surface faces, not by the
mesh's coordinates, so they don't stretch, and gives the normal in the world's axes, so nothing needs tangents. The *Low* quality leaves the finest of it out.

A mod's car on wheels of half a metre or more goes over the others (`Core/src/climb.cpp`): a wheel that meets a car rolls up
its hood, windscreen and roof and flattens them, and the car underneath carries the weight. Metal gives way before it throws
anybody into the air. A van's side is too tall to climb at speed, so there it's a crash. The wheels of our own cars are too
small for any of it.

This follows Jim Smith's work on [his version of the Godot game](https://github.com/benzmac16v/demolition-hill)
(GPL-3.0-or-later), and so does this: tyres push at the middle of their tread, not at the outer edge, which used to hold
cars up in turns. The springs are softer and the rear roll bar is stiffer to go with it, so cars lean about 4 degrees per
g instead of less than one, and slide as they did before.

## Engines, gears and the throttle

`Core/src/car_specs.cpp` has the engines and gears, `Core/src/driving_aids.cpp` the throttle. The figures are published ones:

| What | From |
| --- | --- |
| The big cars' V8: 364 lb-ft at 3000/min, 246 hp at 4500 | [a two-barrel 355 with a stock cam on a dyno](https://www.speedmaster79.com/blog/three-ways-to-pick-up-power-with-your-350-chevy-engine) |
| The muscle car's: 410 lb-ft at 3200/min, 325 hp at 4800 | [a 396's factory rating](https://www.chevellestuff.net/1967/engine_id_specs.htm) |
| The hatch's: the shape of 120 lb-ft at 3000/min, 89 hp at 4800 | [a 2.3 l four](https://www.ultimatespecs.com/car-specs/Ford/M13754/Pinto-2-Door-Sedan-1977), scaled up so that it can keep up |
| Automatic: 2.52, 1.52, 1.00, reverse 2.07 | [TH350](https://gearstar.com/blog/an-overview-of-the-gm-turbo-350-performance-transmission), its converter's 2.10 [from here](https://www.curbsideclassic.com/blog/tech/1969-buick-skylark-custom-with-th350-transmission-gm-finally-shifts-into-third-gear/) |
| Manual: 3.50, 2.46, 1.65, 1.00 | [the widest Saginaw four-speed](https://www.chevyhardcore.com/tech-stories/identify-four-speed-transmissions/) |
| How much air a throttle lets past | [Hendricks's model, constants as in Jiang et al. 2023](https://journals.sagepub.com/doi/full/10.1177/16878132231153234) |

Only the two rated points of an engine are published; the parabola through them is ours, and so are the 3.73 axle and the size of
the carburettor. The same pedal gives the same share of the engine's torque in both gearboxes.
With the foot to the floor the automatic kicks down a gear when that gives less than 60 % of the redline, so it leaves a turn about as
fast as somebody who shifts.

A damaged engine keeps its power until half its health is gone and still has 60 % just before it dies, and a bent wheel keeps at
least 80 % of its grip. The Godot game is harsher: there a battered car takes half a minute to get up to speed. A lamp by the rev counter says
when the engine is hurt, and you can hear it cut out.

## Updates

The packaged game asks GitHub for the list of releases when it starts, and says on the main menu if there's a newer version. "Updates" there
downloads it when you say so, checks it against the SHA-256 that GitHub lists, and installs it when you say so: the game closes, the
installer waits for that, puts the new version where the old one is and starts it. That works for a copy out of the zip as well as an installed one; one that can't be
written to only gets the link to the downloads page. Nothing about you is sent along.

There are two channels, "Release" and "Beta". Until you choose, you stay on the one that your version is from. Beta gets the newest there is, finished or
not; going back to Release offers the last finished version even though it's older. What counts is decided in `Core/src/updates.cpp` and tested
in `Tests/test_updates.cpp`; `DHUpdates.cpp` does the rest.

To publish one, set `ProjectVersion` in `Config/DefaultGame.ini`, run `package.bat`, and then `release.py` with the same version:

| Version | Goes to |
| --- | --- |
| `0.4.0` | everybody |
| `0.4.0-beta.1` | those on Beta |

With `--publish` it also puts them on GitHub, marked as what they are. By hand, a release needs the tag `unreal-v` and the version, and the `-Windows-Setup.exe`; without
that file nobody is offered it. Ticking "pre-release" makes any version a beta. So far all are (0.1.0 to 0.3.0), and they can't
update themselves yet: whoever has one gets the next by hand.

To try it from the uncooked game, `-updates=0.2.0` makes it take itself for that version, `-badsum` spoils the checksum, and `-menutest=updates` goes through it all. It
stops short of starting the installer, which is only for the packaged game on Windows.

## Time of day and weather

Night, late afternoon, sunset or early morning, each with a clear sky, rain or fog; on the snow track light snow, heavy
snow or fog. Rain takes about a quarter of the grip on asphalt and less than a tenth on clay, and asphalt gets puddles
that are slicker still (`Core/src/conditions.cpp`, `Core/src/oval_track.cpp`); the bots brake for it. Fog only costs you
the view. Headlights come on by themselves whenever it's dark or thick. They break with the car's nose, the left one
first, and go out with the engine. The tail lights are on whenever the headlights are, and the brake lights with the brakes, day and night; they go
with the car's tail. The trailer's are on the truck's wires.

## Sound

`Core/src/mixer.cpp` mixes everything into one stereo stream, which Unreal only plays; levels, distances and
ducking are the Godot game's. Your own engine and the two nearest are computed from the gas in their cylinders and
pipes (`gas_engine.cpp`, adapted from [Firing Order](https://github.com/Meenic/firing-order)), about a tenth of a
processor core each; the others run on the Godot game's lighter synthesiser and cross over as they come near.

## Building and running

Needs Unreal 5.9 and Visual Studio's C++ build tools, and [Rust](https://rustup.rs) 1.91 or later for joining by code and Python for FSR, both of which the game does
without. With `UE` standing for the engine's folder, and in `unreal\Link` for the first two lines:

```bat
python ..\Scripts\get_fsr.py
cargo build --release --locked --target-dir ..\..\build\link
UE\Engine\Build\BatchFiles\Build.bat DemolitionHillEditor Win64 Development -Project=C:\full\path\unreal\DemolitionHill.uproject
UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe C:\full\path\unreal\DemolitionHill.uproject -run=pythonscript -script=C:\full\path\unreal\Scripts\import_art.py -unattended -nosplash -AllowCommandletRendering
UE\Engine\Binaries\Win64\UnrealEditor.exe C:\full\path\unreal\DemolitionHill.uproject -game -windowed -resx=1920 -resy=1080
```

It starts in the menu: arrow keys, mouse or gamepad. W, S, A, D or the arrow keys drive, space is the handbrake and R puts you back on the track; a gamepad works too.
*Settings*, *Controls* gives any of them another key or button; whoever had it gets the old one in return.
The gearbox is an automatic or a manual: choose in the menu, or press G (up on the D-pad) while you drive. With the manual
E shifts up and Q down (RB and LB); below first are neutral and reverse, and the brake only brakes. The gear in the middle
of the rev counter turns red when it's time for the next. A gear that would over-rev the engine is refused, so brake first and
then shift down. Forward gears always go in while you roll backwards; reverse blinks and waits until you're slow enough. The manual has four gears of its own, and a clutch instead of a torque converter: first is good for
32 to 34 mph, second for 46 to 49 and third for 68 to 73, depending on the car. Shifted well it's about as quick round a lap as the automatic; left in first it's
seconds slower. The way it shifts, the keys and the rev counter follow Jim Smith's
[Demolition Hill](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later).
*Driver* in the menu picks who you are, out of eleven, and takes a closer look; everybody else in the round is somebody
different as long as there are enough of them, and online the others see your pick. Heads lean with the bends, the knocks and the
steering, and smoke trails off with the wind. A cast like that is Jim Smith's idea too, the people are MakeHuman's ([ASSETS.md](../ASSETS.md)).
The fans in the stands follow your car with their eyes. When something happens, by the same measure that makes them loud, more
of them get up to clap, wave and jump, the keen ones first. The graphics card moves them, all 550. On snow only those with long sleeves come.
Get up the ramp onto the trailer and stay there for one lap of the truck to win. Up there the brake holds you; press it again
once you've stopped and you back up. To get somebody else off, put your nose against their tail with your foot down and turn the
wheel: that sweeps them aside, the heavier your car the harder. With your own foot down you're harder to shift. Enter (Start on a gamepad) begins
another round; in the middle of one, press it twice.
In a race whoever has done the laps first wins, and the others are home when they next cross the line. The figure 8 is a
race too, on a track of the same length that crosses itself on the level: go straight on there, and look both ways. Turning
off onto the other road gains nothing, as laps stop counting until you're back where you left yours; R takes you there.
The road course is a race as well: 469 m with five bends to the left and two to the right, each leaning its own way. The
packed clay swings from side to side with the quickest line, which is also the grippiest: be wide before a bend, close to the
inside in the middle of it and wide again after, and do your braking before you turn in. The layout is that of Jim Smith's
road course in [Demolition Hill](https://github.com/benzmac16v/demolition-hill) (GPL-3.0-or-later), a little wider; the line is worked out from it in `Core/src/road.cpp`.
In the demo derby the last car running wins, in a walled arena of its own. Go for the others' engines and look after yours:
reversing into them is a good way. A hit only counts against a car that still runs, and after a minute without one you're out;
the screen warns you in time. Late in a derby you get less than a minute. A car on its roof is tipped back, but nothing is mended until the next one.
*They drive* in the menu sets how rough the others are. Polite ones keep their distance; rough ones lean on whoever is in the
way and now and then go after somebody; mean ones do it all the time, and don't give way where the eight crosses.
Side and rear windows burst when hit; a windscreen cracks first, and falls out if it keeps getting hit. A new round mends them.
Esc pauses, with the settings and the way out; so do Back and Start on a gamepad, but once it's over Start begins another. Add any of these:

| Option | What it does |
| --- | --- |
| `-car=0..5` | Sedan, coupe, wagon, hatch, van, muscle |
| `-paving=0..2` | Clay, asphalt, snow |
| `-bots=0..15` | How many others there are (7 without it) |
| `-race` | A plain race, without the truck |
| `-eight` | A race on the figure 8 |
| `-road` | A race on the road course |
| `-derby` | A demo derby: the last one running wins |
| `-arcade` | An arcade race, with crates and items |
| `-circuit=0..3` | With `-arcade`: on the county loop (without it), the oval, the figure 8 or the road course |
| `-drawn=NAME` | With `-race` or `-arcade`: on that track from the track editor, its name without spaces, such as `-drawn=LuckyHorseshoe` |
| `-tracks=FOLDER` | In a test: the tracks are there |
| `-things` | With `-drawn=`: looks at everything that was put beside that track, one by one |
| `-items` | With `-arcade -test`: finds and uses one item after another and takes pictures; with `-closeup` from close by |
| `-frail=N` | Every knock costs N times as much, for a quick derby |
| `-rough=0..2` | How the others drive: politely, rough (without it) or mean |
| `-laps=1..50` | How long the race is (5 without it, in an arcade race what the circuit takes) |
| `-time=0..3` | Night, late afternoon (`-day` does the same), sunset, early morning |
| `-weather=0..2` | Clear, rain, fog; on the snow light snow, heavy snow, fog |
| `-paint=0..10` | The colour of your car |
| `-driver=0..10` | Who you are: Earl, Dale, Tammy, Marcus, Ray, Kenji, Rosa, Bubba, Duke, Crystal, Jesse |
| `-tyres=0..5` | All-terrains, dirt tyres, mud tyres, slicks, rain tyres, snow tyres |
| `-help=1` | Driving help: 0 none, 1 the pedals, 2 everything |
| `-manual` | A manual gearbox. With `-test` or `-drive` it's shifted for you |
| `-play` | Straight to the track, past the menu |
| `-inside` | From the driver's seat |
| `-lookback` | Looking back all the time, for pictures |
| `-honk` | Your car sounds its horn every three seconds |
| `-smashed` | Every car starts with its windows broken |
| `-breakdown=N` | With `-test`: everybody's engine dies after N seconds on the hill or in an arcade race |
| `-playstation` | Calls a gamepad's buttons by PlayStation's names |
| `-slide` | Your car pulls the handbrake every three seconds, to look at skid marks and smoke |
| `-lineup` | With `-test`: takes a picture of everybody at the wheel, car by car, and counts them; with `-behind` from there, with `-honk` they honk |
| `-climb` | With `-test`: your car is driven at a parked one from every side; for mods with big wheels |
| `-crowd` | With `-test`: takes pictures of the stand, calm and cheering, near and far |
| `-land` | With `-test`: takes pictures of the landscape, all round from the start line and from above |
| `-crash` | With `-test`: your car drives into the wall, is hit until it falls apart, and is repaired |
| `-deck` | With `-test -bots=1`: your car is put on the trailer, drives to and fro there and shoves the other one off |
| `-drive` | Your car drives itself |
| `-test=2` | It drives itself for two rounds, two derbies with `-derby`, or a `-race`, `-eight`, `-road` or `-arcade` over two laps (alone unless `-bots` says so), leaves a report and pictures in `Saved/Test` and quits |
| `-name=X` | With `-test`: leaves them in `Saved/Test/X` |
| `-seed=N` | With `-test`: other bots |
| `-record=N` | With `-test`: also leaves the first N seconds of sound there |
| `-menutest` | Goes through every menu by itself, with keys, gamepad and mouse, and leaves a report and pictures |
| `-player=X` | Your name |
| `-host` | Straight to the lobby of a game of your own. With `-test` it starts by itself |
| `-seats=N` | With `-host -test`: once N are there (2 without it) |
| `-code=CODE` | With `-host`: this code, not a new one; in tests there's none without it |
| `-join=ADDRESS`, `-join=CODE` | Joins that game. With `-test` it drives itself and reports how well it kept up |
| `-netlag=MS`, `-netjitter=MS`, `-netloss=PERCENT` | A bad line, each way |
| `-netlocal` | Nobody outside this PC can join; so it is in tests |
| `-menutest=host`, `-menutest=guest` | Started together: find, join and leave each other through the menus |
| `-menutest=hostmods`, `-menutest=guestmods` | The same for a guest with mods and a host without |
| `-career=0..4` | With `-test`: one event of a made-up career: king of the hill, race, figure 8, demo derby, road course |
| `-league=0..4` | With `-career`: in which league (the backyard without it) |
| `-leave` | With `-career`: closes the game in the middle of the event |
| `-menutest=career` | Only the career part of `-menutest` |
| `-menutest=mods` | Only the body shop and mods: the example, every paint job, accessories, cars as odd as they get, files that are no good |
| `-modcar=ID`, `-job=ID`, `-number=N`, `-gear=ID,ID` | What you drive: a mod's `mod/file`, or the name of one that comes with the game |
| `-mods=FOLDER` | Where the mods are, in a test |
| `-jobs=N`, `-gears=N` | Every bot has a paint job, or accessories everywhere, from the Nth on. With `-lineup -outside`, and `-after=SECONDS` if you like, a picture of each |
| `-menutest=editor` | Only the track editor: draws a track with mouse, keys and gamepad, drives it, saves it, races it and deletes it |
| `-menutest=code -code=CODE` | Codes that are none, that nobody hosts, and one's own. Needs the internet |
| `-steamdeck` | Pretends to be on a Steam Deck: its settings, its buttons' names, larger writing |
| `-quality=0..4` | In a test: the quality, low to cinematic |
| `-upscaler=0..2`, `-resolution=33..100`, `-sharpness=0..1` | In a test: TSR, FSR or TAA, and how |
| `-lessdelay=0..2`, `-norays`, `-count` | In a test: Anti-Lag 2 or Reflex, no ray tracing, frames a second in the corner |
| `-menutest=deck -steamdeck` | The menus by gamepad alone, letters and all |
| `-menutest=people` | Takes a picture of every driver, and of the tallest hat in every car |

## Checking it against the Godot game

`Tests/record_reference.gd` drives all six cars on clay, asphalt and snow with the same keys for 15 seconds and
writes down where they go. `Tests/test_port.cpp` does the same with the port and compares:

```sh
cmake -S unreal/Tests -B build/port-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build/port-tests && ctest --test-dir build/port-tests --output-on-failure
```

It also compares laps with the manual to laps with the automatic and to laps in first alone.
It sends eight cars round together on every surface, on the oval, the figure 8 and the road course, politely and roughly, dry and in the rain, and checks that they pass, keep off the walls and get
home, that the right one wins, and that wheels throw up mud that lands and dirties the car behind, and that glass cracks and breaks where it's hit. `Tests/test_handling.cpp` steers every car on every surface at every speed, pulls the handbrake, and checks how much of the grip it gets, that it slides for as long as
it's meant to and doesn't spin. `Tests/test_hill.cpp` parks and tows the
trailer and has bots play whole rounds on every surface. `Tests/test_derby.cpp` has them fight
whole derbies on every surface, and checks that each has a winner, that nobody leaves the arena and that few get stuck
or hide. `Tests/test_crash.cpp` drives them into
walls, the rig and each other, and checks how long that takes, how hard it is and what's left. `Tests/test_climb.cpp` drives
cars on big wheels over a sedan and a van from every side; `climb_tests talk` says how each went. `Tests/test_sound.cpp` checks what is heard when and how
loud it comes out; `sound_tests out.wav` also writes half a minute to listen to. `Tests/test_net.cpp` has a host and
guests play over lines with lag, jitter and loss, feeds them garbage, and has them get each other's mods, from liars too. `Tests/test_career.cpp` plays 40 careers of 400
events each and checks that nobody gets stuck or into debt, that mending wrecks to sell them never pays, that a worn car
comes back the same, and that a broken save file does no harm. `Tests/test_pads.cpp` reads what PlayStation gamepads send, broken packets too, and checks what's sent back to shake them. `Tests/test_tyres.cpp` laps and stops on every set on every
surface, wet and dry, and checks that the right one wins, that nobody crashes on the wrong one, and that the bots know what they're on.
`Tests/test_arcade.cpp` has bots race with crates on every circuit and surface, and checks each item, that whoever wins has to work for it, that
nobody gets stuck, and that guests see what the host sees. `Tests/test_ruts.cpp` presses tyres into every kind of ground, checks what the springs make of grooves and holes, that no car digs itself in for good, that eight cars get round for seven minutes, and that guests end up with the host's ground. `Tests/test_land.cpp` checks that no landscape reaches onto the track, stands in the fair's way or hides the sun or the moon; `land_tests FOLDER` also draws a map of each. `Tests/test_mods.cpp` reads mods, good ones, bad ones and damaged ones, drives the cars, and checks that accessories are whole and sit on the car. `Tests/test_editor.cpp` draws tracks at random
and checks that whatever the editor lets you race can be built, that the others get round it on every surface, and that undo goes all the way back.

Every test in the game also checks that the road is solid where it's drawn. Unreal 5.9's editor caches the collision of large meshes made
while it runs under one and the same key, so a long track got that of another; `Config/DefaultEngine.ini` switches that cache off.

For the comparison the port drives on the Godot game's springs and tyres. The cars may differ by at most 0.25 m/s, 2 degrees and 1.5 m. Measured: 0.09 m/s, 0.6 degrees and 0.82 m. The test
stands a plain rigid body in for the engine, so it says nothing about Unreal's own physics.

After changing the Godot game's handling or track, record again (the command is at the top of the script) and
bring `Core` in line.

## Axes

`Core` keeps the axes everything was tuned in: metres, x right, y up, -z ahead, right-handed. Unreal is
centimetres, x ahead, y right, z up, left-handed. So a position or force (x, y, z) becomes (-z, x, y), and a
rotation or torque becomes (z, -x, -y).

## On the list

- A first run on a real Steam Deck, and tuning for it.
- The pictures in a mod's paint job while playing together.

## Licence

The code is GPL-3.0-or-later like the rest, which can't be combined with Unreal in anything that's handed out.
Sharing a build needs the written permission of everyone whose code or art is in it, first. AMD's two libraries may be handed out
with a game together with their licence, which `package.bat` puts beside it; they aren't in this repository.
