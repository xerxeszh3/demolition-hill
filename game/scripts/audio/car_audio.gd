# SPDX-License-Identifier: GPL-3.0-or-later
# Everything one vehicle sounds like.
#
#   * Engine: synthesized live (DHEngineSound) with this car's own cylinder
#     count, cam, exhaust and gearing, so a pack is made of distinct cars.
#   * Tyres: rolling on dirt, sliding, thrown gravel, and steel deck or
#     concrete underfoot, each a loop driven by speed and slip.
#   * Impacts: recorded crashes chosen by how hard the hit was, layered with
#     loose metal and glass, on several players so hits overlap. Contact that
#     keeps going becomes a scrape instead of a string of bangs.
#
# Works for simulated cars and for network clients' kinematic copies, which
# don't simulate wheels (their revs and slides are estimated from motion).
class_name CarAudio
extends Node3D

## Surface ids below this are soft ground; from here up, concrete and the
## trailer's steel and wood (dh::vehicle::Surface).
## Impulses (N s) where a hit starts to sound like a knock, a crash and a wreck.
const KNOCK := 1200.0
const CRASH := 3500.0
const WRECK := 9000.0
const IMPACT_VOICES := 6
## Beyond this a hit can't sound any bigger.
const BIGGEST := 22000.0
## A reported hit this soon after another, and no harder, is the same contact.
const RUB_SECONDS := 0.3
## The followed car's engine leads; the others sit behind it on their own,
## softer bus. Many engines at one level blur into a buzz, so past the
## nearest couple each is turned down further (dB by nearness rank).
const OWN_ENGINE_DB := 3.0
const PACK_RANK_DB: Array[float] = [0.0, -3.0, -8.0, -14.0]
const RANK_SECONDS := 0.2

## Exhaust set-ups, from the synth's point of view. Ranges are [low, high].
const VOICES := {
	"stock_v8": {"cylinders": 8, "muffler": [700, 900], "rasp": [0.1, 0.2], "pipe": [2.7, 3.1], "bright": [4000, 5000], "body": [110, 135], "lope": [0.1, 0.25], "clatter": [0.1, 0.3], "gearing": [0.9, 1.0]},
	"open_header_v8": {"cylinders": 8, "muffler": [2000, 2500], "rasp": [0.55, 0.75], "pipe": [1.5, 1.9], "bright": [7000, 8000], "body": [85, 105], "lope": [0.6, 0.9], "clatter": [0.1, 0.3], "gearing": [0.95, 1.08]},
	"cammed_v8": {"cylinders": 8, "muffler": [1250, 1550], "rasp": [0.4, 0.6], "pipe": [2.1, 2.5], "bright": [6000, 7000], "body": [140, 165], "lope": [0.85, 1.0], "clatter": [0.1, 0.3], "gearing": [0.82, 0.9]},
	"glasspack_v8": {"cylinders": 8, "muffler": [1000, 1200], "rasp": [0.25, 0.45], "pipe": [3.4, 3.8], "bright": [5000, 6000], "body": [220, 265], "lope": [0.25, 0.45], "clatter": [0.05, 0.15], "gearing": [1.05, 1.15]},
	"straight_six": {"cylinders": 6, "muffler": [900, 1100], "rasp": [0.15, 0.35], "pipe": [3.0, 3.4], "bright": [4500, 5500], "body": [185, 215], "lope": [0.0, 0.2], "clatter": [0.25, 0.45], "gearing": [1.02, 1.15]},
	"holed_six": {"cylinders": 6, "muffler": [1800, 2200], "rasp": [0.5, 0.7], "pipe": [2.0, 2.4], "bright": [6500, 7500], "body": [290, 330], "lope": [0.3, 0.5], "clatter": [0.3, 0.5], "gearing": [0.88, 1.0]},
	"buzzy_four": {"cylinders": 4, "muffler": [1600, 2000], "rasp": [0.5, 0.7], "pipe": [1.4, 1.7], "bright": [7500, 8500], "body": [310, 350], "lope": [0.05, 0.25], "clatter": [0.2, 0.4], "gearing": [1.18, 1.32]},
	"worn_four": {"cylinders": 4, "muffler": [900, 1100], "rasp": [0.2, 0.4], "pipe": [1.9, 2.3], "bright": [5000, 6000], "body": [240, 280], "lope": [0.4, 0.6], "clatter": [0.7, 0.9], "gearing": [1.0, 1.12]},
}

## Volume trim in dB.
@export var volume_db := 0.0

## Engine sound; set before _ready to choose the voice (see voice_for).
var engine_sound: DHEngineSound

var _vehicle: DHVehicle
var _engine: AudioStreamPlayer3D
var _roll: AudioStreamPlayer3D
var _slide: AudioStreamPlayer3D
var _gravel: AudioStreamPlayer3D
var _squeal: AudioStreamPlayer3D
var _deck: AudioStreamPlayer3D
var _scrape: AudioStreamPlayer3D
var _impacts: Array[AudioStreamPlayer3D] = []
var _next_impact := 0
var _scraping := 0.0
var _last_hit_msec := -10000
var _last_hit_impulse := 0.0
var _glass_left := 3
var _pack_db := 0.0

static var _all: Array[CarAudio] = []
static var _ranked_msec := -10000


## The set-ups a body style comes with, likeliest first.
static func voices_for_style(style: int) -> Array:
	match style:
		CarBodyBuilder.Style.HATCH:
			return ["buzzy_four", "worn_four"]
		CarBodyBuilder.Style.MUSCLE:
			return ["open_header_v8", "cammed_v8"]
		CarBodyBuilder.Style.VAN:
			return ["straight_six", "worn_four", "stock_v8"]
	return ["stock_v8", "glasspack_v8", "holed_six", "straight_six", "cammed_v8"]


## An engine for a body style. The same seed always gives the same engine.
static func voice_for(style: int, truck: bool, seed_value: int) -> DHEngineSound:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	var sound := DHEngineSound.new()
	sound.voice_seed = rng.randi() & 0x7fffffff
	if truck:
		# A big, slow-turning diesel-ish V8: deep, muffled, knocking.
		sound.cylinders = 8
		sound.muffler_hz = 620.0
		sound.rasp = 0.1
		sound.pipe_length = 3.4
		sound.brightness_hz = 4200.0
		sound.body_hz = 85.0
		sound.lope = 0.2
		sound.clatter = 1.0
		sound.gearing = 0.8
		return sound
	var choices := voices_for_style(style)
	var voice: Dictionary = VOICES[choices[rng.randi() % choices.size()]]
	sound.cylinders = voice.cylinders
	sound.muffler_hz = _pick(rng, voice.muffler)
	sound.rasp = _pick(rng, voice.rasp)
	sound.pipe_length = _pick(rng, voice.pipe)
	sound.bank_offset_ms = rng.randf_range(0.6, 1.5)
	sound.brightness_hz = _pick(rng, voice.bright)
	sound.body_hz = _pick(rng, voice.body)
	sound.lope = _pick(rng, voice.lope)
	sound.clatter = _pick(rng, voice.clatter)
	sound.gearing = _pick(rng, voice.gearing)
	sound.redline_rpm = 5000.0 * maxf(sound.gearing, 1.0)
	return sound


static func _pick(rng: RandomNumberGenerator, span: Array) -> float:
	return rng.randf_range(span[0], span[1])


## Which set of recordings a hit of this impulse calls for ("" = too soft).
static func impact_kind(impulse: float) -> String:
	if impulse >= WRECK:
		return "crash_heavy"
	if impulse >= CRASH:
		return "crash_medium"
	return "crash_light" if impulse >= KNOCK else ""


## How loud a hit is, dB. In step with the impulse (doubling it adds
## about 6 dB), so a nudge stays a nudge and a wreck is a shock.
static func impact_db(impulse: float) -> float:
	return clampf(19.0 * log(maxf(impulse, 1.0) / WRECK) / log(10.0) + 6.0, -14.0, 13.5)


## Bigger hits sound deeper: about 1.2 for a knock, 0.8 for the worst.
static func impact_pitch(impulse: float) -> float:
	return remap(clampf(log(impulse / KNOCK) / log(BIGGEST / KNOCK), 0.0, 1.0), 0.0, 1.0, 1.2, 0.8)


func _ready() -> void:
	_vehicle = get_parent() as DHVehicle
	if engine_sound == null:
		engine_sound = voice_for(CarBodyBuilder.Style.SEDAN, false, hash(get_parent().name))
	_engine = _player(engine_sound, &"Pack", 9.0, 200.0)
	# Passing cars rise and fall in pitch; the synth turns this into revs.
	_engine.doppler_tracking = AudioStreamPlayer3D.DOPPLER_TRACKING_PHYSICS_STEP
	_engine.play()
	_roll = _player(SoundBank.loop("roll_dirt"), &"Effects", 6.0, 80.0)
	_slide = _player(SoundBank.loop("slide_dirt"), &"Effects", 8.0, 110.0)
	_gravel = _player(SoundBank.loop("gravel_spray"), &"Effects", 6.0, 80.0)
	_squeal = _player(SoundBank.loop("squeal"), &"Effects", 8.0, 100.0)
	_deck = _player(SoundBank.loop("roll_steel"), &"Effects", 7.0, 90.0)
	_scrape = _player(SoundBank.loop("scrape_metal"), &"Effects", 9.0, 120.0)
	for i in IMPACT_VOICES:
		_impacts.append(_player(null, &"Impacts", 10.0, 260.0))
	_vehicle.impacted.connect(_on_impacted)


func _enter_tree() -> void:
	_all.append(self)


func _exit_tree() -> void:
	_all.erase(self)


## Turns the pack down by nearness to the listener, a few times a second for
## all cars at once.
static func _rank_pack(listener: Vector3) -> void:
	var now := Time.get_ticks_msec()
	if now - _ranked_msec < RANK_SECONDS * 1000.0:
		return
	_ranked_msec = now
	var others := _all.filter(func(audio: CarAudio) -> bool:
		return audio._vehicle != null and audio._vehicle.is_alive() and not audio._is_followed())
	others.sort_custom(func(a: CarAudio, b: CarAudio) -> bool:
		return a.global_position.distance_squared_to(listener) < b.global_position.distance_squared_to(listener))
	for i in others.size():
		others[i]._pack_db = PACK_RANK_DB[mini(i, PACK_RANK_DB.size() - 1)]


## The locally watched car sits a little above the rest.
func _is_followed() -> bool:
	var camera := get_viewport().get_camera_3d() if is_inside_tree() else null
	return camera != null and camera.get("target") == _vehicle


func _process(delta: float) -> void:
	_update_engine(delta)
	_update_tyres(delta)
	_scraping = move_toward(_scraping, 0.0, delta * 3.0)
	_drive(_scrape, _scraping, -5.0, delta)
	_scrape.pitch_scale = clampf(0.75 + _vehicle.linear_velocity.length() * 0.025, 0.75, 1.35)


func _update_engine(delta: float) -> void:
	if not _vehicle.is_alive():
		engine_sound.set_rpm(0.0)
		_engine.volume_db = move_toward(_engine.volume_db, -80.0, 30.0 * delta)
		return
	var followed := _is_followed()
	var camera := get_viewport().get_camera_3d()
	if camera != null:
		_rank_pack(camera.global_position)
	var bus := &"Engines" if followed else &"Pack"
	if _engine.bus != bus:
		_engine.bus = bus
	var trim := volume_db + (OWN_ENGINE_DB if followed else _pack_db)
	_engine.volume_db = move_toward(_engine.volume_db, trim, 40.0 * delta)
	var rpm := _vehicle.get_engine_rpm()
	var throttle: float = _vehicle.get_driver_input()[0]
	if _vehicle.freeze:
		rpm = 800.0 + absf(_vehicle.get_forward_speed()) * 140.0
		throttle = 0.5
	engine_sound.set_rpm(rpm)
	engine_sound.set_throttle(throttle)
	# A battered engine misfires and runs lumpy.
	engine_sound.set_roughness(1.0 - clampf(_vehicle.get_zone_health(4) / 100.0, 0.0, 1.0))


func _update_tyres(delta: float) -> void:
	var speed := _vehicle.linear_velocity.length()
	var dirt := 0.0
	var hard := 0.0
	var asphalt := 0.0
	var skid := 0.0
	var spin := 0.0
	if _vehicle.freeze:
		# A network copy: no wheel data, but sideways motion is a slide.
		if _vehicle.get_wheel_surface(0) == GroundSurface.ASPHALT:
			asphalt = 1.0
			hard = 1.0
		else:
			dirt = 1.0
		skid = absf(_vehicle.global_basis.x.dot(_vehicle.linear_velocity)) / 6.0
	else:
		for wheel in 4:
			if not _vehicle.is_wheel_in_contact(wheel):
				continue
			if GroundSurface.is_soft(_vehicle.get_wheel_surface(wheel)):
				dirt += 0.25
			else:
				hard += 0.25
				if _vehicle.get_wheel_surface(wheel) == GroundSurface.ASPHALT:
					asphalt += 0.25
			var slip := _vehicle.get_wheel_slip(wheel)
			spin = maxf(spin, absf(slip.x))
			# Slip angle is meaningless at a crawl.
			skid = maxf(skid, absf(slip.y) * 2.2 * clampf(speed / 5.0, 0.0, 1.0))
	var slide := clampf(maxf(skid, spin * 0.8) - 0.15, 0.0, 1.0)
	var rolling := clampf(speed / 20.0, 0.0, 1.0)
	_drive(_roll, (dirt + asphalt * 0.45) * rolling, -8.0, delta)
	_roll.pitch_scale = 0.75 + 0.5 * rolling
	_drive(_slide, dirt * slide, -5.0, delta)
	_slide.pitch_scale = 0.8 + 0.4 * rolling
	_drive(_gravel, dirt * clampf(spin * 0.8 + slide * rolling - 0.2, 0.0, 1.0), -7.0, delta)
	_drive(_squeal, hard * slide, -8.0, delta)
	_drive(_deck, (hard - asphalt) * clampf(speed / 8.0, 0.0, 1.0), -3.0, delta)


## Eases a loop towards `level` (0..1 amplitude) and stops it when silent, so
## a parked car costs nothing to mix.
func _drive(player: AudioStreamPlayer3D, level: float, trim_db: float, delta: float) -> void:
	var target := linear_to_db(maxf(level, 0.0001)) + trim_db + volume_db
	if level < 0.02:
		target = -60.0
	# Quick to start, slower to die away.
	var rate := 260.0 if target > player.volume_db else 90.0
	player.volume_db = move_toward(player.volume_db, target, rate * delta)
	if player.volume_db > -50.0:
		if not player.playing:
			player.play(randf() * player.stream.get_length())
	elif player.playing:
		player.stop()


func _on_impacted(point: Vector3, _normal: Vector3, impulse: float, damage: float) -> void:
	var now := Time.get_ticks_msec()
	var same_contact := now - _last_hit_msec < RUB_SECONDS * 1000.0 and impulse < _last_hit_impulse * 1.3
	_last_hit_msec = now
	_last_hit_impulse = maxf(impulse, _last_hit_impulse * 0.7) if same_contact else impulse
	# Grinding along a wall or another car.
	if _vehicle.linear_velocity.length() > 2.0:
		_scraping = maxf(_scraping, clampf(impulse / 5000.0, 0.15, 1.0))
	if same_contact:
		return
	var kind := impact_kind(impulse)
	if kind == "":
		return
	var db := impact_db(impulse)
	var pitch := impact_pitch(impulse)
	_hit(kind, point, db, pitch)
	# Harder hits are made of more: panels crumpling under the bang, then
	# loose metal coming down.
	if impulse >= WRECK:
		_hit("crash_medium", point, db - 5.0, pitch)
	if impulse >= WRECK * 1.6:
		_hit("debris", point, db - 7.0, pitch)
	if damage > 8.0 and _glass_left > 0 and impulse > CRASH and randf() < 0.6:
		_glass_left -= 1
		_hit("glass", point, db - 3.0, 1.0)


## A panel or bumper just came off.
func piece_lost() -> void:
	_hit("debris", Vector3.ZERO, 0.0, 1.0)


## Something hanging is dragging on the ground.
func drag() -> void:
	_scraping = maxf(_scraping, 0.4)


func _hit(kind: String, local_point: Vector3, db: float, pitch: float) -> void:
	var player := _impacts[_next_impact]
	_next_impact = (_next_impact + 1) % _impacts.size()
	player.stream = SoundBank.any(kind)
	player.position = local_point
	player.volume_db = db + volume_db
	player.pitch_scale = pitch * randf_range(0.94, 1.06)
	player.play()


func _player(stream: AudioStream, bus: StringName, reach: float, max_distance: float) -> AudioStreamPlayer3D:
	var player := AudioStreamPlayer3D.new()
	player.stream = stream
	player.bus = bus
	player.volume_db = volume_db if stream == engine_sound else -60.0
	player.unit_size = reach
	player.max_distance = max_distance
	# Above the loudest hit at chase distance, or the cap would flatten the
	# difference between big and biggest.
	player.max_db = 20.0
	# Distance still dulls the top, but close cars keep their bite.
	player.attenuation_filter_cutoff_hz = 9000.0
	player.attenuation_filter_db = -18.0
	add_child(player)
	return player
