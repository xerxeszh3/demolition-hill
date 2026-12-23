# SPDX-License-Identifier: GPL-3.0-or-later
# One round of king of the hill: the AI truck tows the trailer around the
# oval, the players and bots try to ride it for a full lap.
#
# Modes:
#   OFFLINE - everything local (single player with bots).
#   HOST    - authoritative simulation; remote players' cars are driven by
#             their network inputs and RoundNet broadcasts snapshots.
#   CLIENT  - no authority: bodies are kinematic and follow snapshots, except
#             the local car, which is predicted (see RoundNet).
# Scoring is DHHillRules (C++) on the host/offline; clients read the
# replicated result through the same accessors (is_holding, winner, ...).
extends Node3D

enum Mode { OFFLINE, HOST, CLIENT }
## WAITING: network host waits for every client to load (or a timeout).
## COUNTDOWN: everything held still. RACING: go.
enum Phase { WAITING, COUNTDOWN, RACING }

const COUNTDOWN_SECONDS := 3.0
const WAIT_FOR_PLAYERS_SECONDS := 30.0
const DRIVER_NODES := ["PlayerDriver", "Chaser", "NetInputDriver", "TruckDriver"]

const SEDAN := preload("res://scenes/vehicles/sedan.tscn")
const PLAYER_DRIVER := preload("res://scripts/vehicle/player_driver.gd")
const CHASER_DRIVER := preload("res://scripts/vehicle/chaser_driver.gd")
const TRUCK_DRIVER := preload("res://scripts/vehicle/truck_driver.gd")
const NET_INPUT_DRIVER := preload("res://scripts/net/net_input_driver.gd")
const ROUND_NET := preload("res://scripts/net/round_net.gd")
const BOT_PAINT := [Color(0.15, 0.25, 0.45), Color(0.5, 0.45, 0.2), Color(0.2, 0.35, 0.2), Color(0.45, 0.2, 0.35)]
const PERSONALITY_NAMES := ["calm", "twitchy", "lead-foot"]
const MAX_CARS := 16
const LEAVE_CONFIRM_SECONDS := 2.5

@export var bot_count := 3
## The truck starts just behind the grid, as if it had already done most of a
## lap: everyone has to go round and catch it.
@export var truck_start_distance := 22.0
const TRUCK_HEAD_START_LAPS := 0.9
@export var round_seed := 0  # 0 = random

var mode := Mode.OFFLINE
## Car specs, index = car id: {"kind": "human"|"bot", "peer": int, "name": String, "paint": Color}
var car_specs: Array = []
var rig: TruckRig
var cars: Array[Car] = []
var player: Car
var player_id := 0
var rules := DHHillRules.new()
var personality: TruckBehavior.Personality
var net: Node  # RoundNet in HOST/CLIENT
var phase := Phase.WAITING
var countdown := COUNTDOWN_SECONDS
## Which of the session's rounds this is (0-255, wrapping), in every packet.
var round_id := 0
## Seconds left to press Enter again and restart an unfinished round.
var restart_armed := 0.0
## Seconds left to press Esc again and leave; 0 when not armed.
var leave_armed := 0.0
## Session points before this round, by score key (see Game.score_key).
var scores_before := {}
var _waited := 0.0
var _controls_locked := false
var _spectate_index := 0
var _scored := false

## Replicated scoring (CLIENT), written by RoundNet.
var replicated := {"finished": false, "winner": -1, "second": -1, "hold": PackedFloat32Array(), "holding": PackedByteArray(), "lapped": PackedByteArray()}

var _bot_rng := RandomNumberGenerator.new()
var _truck_lap := DHLapProgress.new()
var _car_laps: Array[DHLapProgress] = []

@onready var _track: OvalTrack = $Track
@onready var _camera: Camera3D = $ChaseCamera
@onready var _hud: CanvasLayer = $Hud
@onready var _overlay: CanvasLayer = $Overlay


func _enter_tree() -> void:
	# Before the track (a child) builds itself in its _ready.
	($Track as OvalTrack).paving = clean_paving(Game.round_config.get("paving", ($Track as OvalTrack).paving))


## A valid OvalTrack.Paving from an untrusted value.
static func clean_paving(raw) -> OvalTrack.Paving:
	return (raw as OvalTrack.Paving) if typeof(raw) == TYPE_INT and raw >= 0 and raw < OvalTrack.Paving.size() \
		else OvalTrack.Paving.DIRT


func _ready() -> void:
	# Children (FairDressing) have set up the night environment by now.
	Settings.apply_to_environment(($WorldEnvironment as WorldEnvironment).environment)
	SoundBank.preload_all()
	_apply_config(Game.round_config)
	var rng := RandomNumberGenerator.new()
	if round_seed != 0:
		rng.seed = round_seed
	else:
		rng.randomize()

	_bot_rng.seed = rng.randi()
	rig = TruckRig.spawn(self, _track.transform_at(truck_start_distance), 0.5, _track)
	personality = TruckBehavior.random_personality(rng)
	var truck_driver: Node = null
	# Drawn in every mode: a client has to use up the same numbers as the host
	# or its cars end up in other grid slots.
	var truck_seed := rng.randi()
	if mode != Mode.CLIENT:
		truck_driver = _attach(rig.truck, TRUCK_DRIVER, "TruckDriver")
		truck_driver.setup(_track, truck_seed, personality, rig)

	# Starting grid ahead of the truck, up to four abreast. The grid order is
	# shuffled by the round seed so nobody always starts at the front.
	var slots := range(car_specs.size())
	_shuffle(slots, rng)
	var head_start := TRUCK_HEAD_START_LAPS
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--head-start="):  # test hook: 0.1 = just up the road
			head_start = clampf(float(arg.get_slice("=", 1)), 0.05, 0.95)
	var front_row := (_track.lap_fraction(rig.front_bumper()) - head_start) * _track.lap_length()
	for i in car_specs.size():
		var spec: Dictionary = car_specs[i]
		_attach_driver(_spawn_car(_grid_transform(front_row, slots[i]), spec), spec, i)

	if mode == Mode.CLIENT:
		rig.truck.freeze_mode = RigidBody3D.FREEZE_MODE_KINEMATIC
		rig.truck.freeze = true
		rig.trailer.freeze_mode = RigidBody3D.FREEZE_MODE_KINEMATIC
		rig.trailer.freeze = true
	else:
		truck_driver.riders = cars

	# Everyone starts on the lead lap, most of a lap behind the truck.
	var truck_fraction := _track.lap_fraction(rig.front_bumper())
	_truck_lap.reset(truck_fraction)
	for car in cars:
		var lag := fposmod(truck_fraction - _track.lap_fraction(car.global_position), 1.0)
		var lap := DHLapProgress.new()
		lap.reset(truck_fraction - lag)
		_car_laps.append(lap)

	if mode != Mode.OFFLINE:
		net = ROUND_NET.new()
		net.name = "RoundNet"
		add_child(net)
		net.setup(self)
		net.measure_view = Array(OS.get_cmdline_user_args()).any(func(arg): return arg.begins_with("--report-after="))

	var crowd := CrowdAudio.new()
	crowd.name = "Crowd"
	add_child(crowd)
	crowd.setup(self, FairDressing.grandstand_seats(_track))
	_camera.target = player
	player.destroyed.connect(_on_player_destroyed)
	_camera.global_position = player.global_position + Vector3(0, 3, 8)
	_hud.car = player
	_hud.track = _track
	_overlay.setup(self)
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--report-after="):
			get_tree().create_timer(clampf(float(arg.get_slice("=", 1)), 1.0, 600.0)).timeout.connect(_report_and_quit)
		elif arg.begins_with("--restart-after=") and mode == Mode.HOST and not Game.test_restarted:
			# Test hook: play a second round, the way a real session does.
			get_tree().create_timer(clampf(float(arg.get_slice("=", 1)), 1.0, 600.0)).timeout.connect(func():
				Game.test_restarted = true
				Game.restart_round())


## Test hook: prints a one-line JSON summary of the round and quits.
func _report_and_quit() -> void:
	var report := {
		"mode": Mode.keys()[mode],
		"cars": cars.size(),
		"player_id": player_id,
		"player_pos": [player.global_position.x, player.global_position.y, player.global_position.z],
		"player_speed": player.linear_velocity.length(),
		"truck_pos": [rig.truck.global_position.x, rig.truck.global_position.z],
		"truck_speed": rig.truck.linear_velocity.length(),
		"snapshots": net.snapshots_received if net != null else 0,
		"inputs": net.inputs_received if net != null else 0,
		"mean_correction_m": (net.correction_error_sum / maxi(net.corrections, 1)) if net != null else 0.0,
		"max_correction_m": net.correction_error_max if net != null else 0.0,
		"hard_snaps": net.hard_snaps if net != null else 0,
		"view_error_m": (net.view_error_sum / maxi(net.view_errors, 1)) if net != null else 0.0,
		"round": round_id,
		"boardings": net.boardings if net != null else 0,
		"best_hold": net.best_hold if net != null else 0.0,
		"finished": is_finished(),
		"winner": winner(),
		"rtt_ms": net.ping_ms() if net != null else 0.0,
		"remote_car_speeds": cars.map(func(c): return snappedf(c.linear_velocity.length(), 0.1)),
	}
	print("ROUND_REPORT ", JSON.stringify(report))
	get_tree().quit()


func _apply_config(config: Dictionary) -> void:
	mode = config.get("mode", Mode.OFFLINE)
	phase = Phase.COUNTDOWN if mode == Mode.OFFLINE else Phase.WAITING
	scores_before = config.get("scores", {})
	round_id = int(config.get("round", 0)) & 0xFF
	if config.has("seed"):
		round_seed = int(config.seed)
	var specs: Array = config.get("cars", [])
	if specs.is_empty():
		specs = [{"kind": "human", "peer": 1, "name": "You", "paint": Color(0.6, 0.1, 0.07), "style": 0, "number": 7}]
		for i in bot_count:
			specs.append({"kind": "bot", "peer": 0, "name": "Bot%d" % (i + 1), "paint": BOT_PAINT[i % BOT_PAINT.size()],
				"style": (i + 1) % CarBodyBuilder.STYLE_NAMES.size(), "number": 10 + i})
	car_specs = specs.slice(0, MAX_CARS)
	var local_peer: int = Net.local_id() if mode != Mode.OFFLINE else 1
	player_id = 0
	for i in car_specs.size():
		if car_specs[i].kind == "human" and car_specs[i].peer == local_peer:
			player_id = i


func _physics_process(delta: float) -> void:
	_update_phase(delta)
	_set_controls_locked(phase != Phase.RACING)
	if mode == Mode.CLIENT or phase != Phase.RACING:
		return
	_truck_lap.update(_track.lap_fraction(rig.front_bumper()))
	var ids := PackedInt32Array()
	var alive := PackedInt32Array()
	var totals := PackedFloat64Array()
	var on_trailer := PackedInt32Array()
	for i in cars.size():
		_car_laps[i].update(_track.lap_fraction(cars[i].global_position))
		ids.append(i)
		alive.append(1 if cars[i].is_alive() else 0)
		totals.append(_car_laps[i].get_total())
		on_trailer.append(1 if rig.trailer.carries(cars[i]) else 0)
	rules.update(_truck_lap.get_total(), ids, alive, totals, on_trailer)
	_feed_bots()
	if rules.is_finished() and not _scored:
		_scored = true
		Game.record_result(self)


## Tells each bot how close someone else is to winning, so it can decide to
## go and knock them off.
func _feed_bots() -> void:
	for i in cars.size():
		var bot := cars[i].get_node_or_null("Chaser")
		if bot == null:
			continue
		var threat := 0.0
		var threat_car: Car = null
		for j in cars.size():
			if j != i and rules.is_holding(j) and rules.get_hold_progress(j) > threat:
				threat = rules.get_hold_progress(j)
				threat_car = cars[j]
		bot.threat = threat
		bot.threat_car = threat_car
		bot.lapped = is_lapped(i)


func _update_phase(delta: float) -> void:
	match phase:
		Phase.WAITING:
			if mode == Mode.HOST:
				_waited += delta
				if net.all_clients_ready() or _waited >= WAIT_FOR_PLAYERS_SECONDS:
					phase = Phase.COUNTDOWN
		Phase.COUNTDOWN:
			if mode != Mode.CLIENT:
				countdown -= delta
				if countdown <= 0.0:
					countdown = 0.0
					phase = Phase.RACING


## Holds every locally driven vehicle still (brakes on) before the start.
func _set_controls_locked(locked: bool) -> void:
	if locked == _controls_locked:
		return
	_controls_locked = locked
	var bodies: Array = [rig.truck]
	bodies.append_array(cars)
	for body: DHVehicle in bodies:
		for node_name in DRIVER_NODES:
			var driver := body.get_node_or_null(node_name)
			if driver != null:
				driver.set_physics_process(not locked)
		if locked:
			# Handbrake only: holding the foot brake at a stop selects reverse.
			body.set_driver_input(0.0, 0.0, 0.0, true)


func _process(delta: float) -> void:
	leave_armed = maxf(leave_armed - delta, 0.0)
	restart_armed = maxf(restart_armed - delta, 0.0)


func _unhandled_input(event: InputEvent) -> void:
	if event.is_action_pressed("restart_round") and mode != Mode.CLIENT:
		# Starting over mid-round (a stalemate, a friend waiting to get in)
		# takes a second press.
		if is_finished() or restart_armed > 0.0:
			Game.restart_round()
		else:
			restart_armed = LEAVE_CONFIRM_SECONDS
	elif not player.is_alive() and (event.is_action_pressed("steer_left") or event.is_action_pressed("steer_right")):
		_cycle_spectate(-1 if event.is_action_pressed("steer_left") else 1)
	elif event.is_action_pressed("pause"):
		# Rounds can't pause (online), so leaving takes a second press.
		if leave_armed > 0.0:
			Game.leave_round()
		else:
			leave_armed = LEAVE_CONFIRM_SECONDS


# --- Scoring accessors (work in every mode) -------------------------------

func is_finished() -> bool:
	return replicated.finished if mode == Mode.CLIENT else rules.is_finished()


func winner() -> int:
	return replicated.winner if mode == Mode.CLIENT else rules.get_winner()


func second() -> int:
	return replicated.second if mode == Mode.CLIENT else rules.get_second()


func is_holding(id: int) -> bool:
	if mode == Mode.CLIENT:
		return id < replicated.holding.size() and replicated.holding[id] != 0
	return rules.is_holding(id)


func hold_progress(id: int) -> float:
	if mode == Mode.CLIENT:
		return replicated.hold[id] if id < replicated.hold.size() else 0.0
	return rules.get_hold_progress(id)


func is_lapped(id: int) -> bool:
	if mode == Mode.CLIENT:
		return id < replicated.lapped.size() and replicated.lapped[id] != 0
	return DHLapProgress.is_lapped(_car_laps[id].get_total(), _truck_lap.get_total())


func truck_lap_total() -> float:
	return _truck_lap.get_total()


func car_name(id: int) -> String:
	return "You" if id == player_id else str(car_specs[id].name)


func personality_name() -> String:
	return PERSONALITY_NAMES[personality]


# --- Spawning ---------------------------------------------------------------

const GRID_COLUMNS := 4
const GRID_LATERAL_SPACING := 3.2
const GRID_ROW_SPACING := 8.0


func _grid_transform(front_row: float, slot: int) -> Transform3D:
	var row := slot / GRID_COLUMNS
	var column := slot % GRID_COLUMNS
	var columns := mini(GRID_COLUMNS, car_specs.size() - row * GRID_COLUMNS)
	var lateral := (column - (columns - 1) * 0.5) * GRID_LATERAL_SPACING
	return _track.transform_at(front_row - row * GRID_ROW_SPACING, lateral)


## Fisher-Yates with the round's generator, so host and replays agree.
static func _shuffle(items: Array, rng: RandomNumberGenerator) -> void:
	for i in range(items.size() - 1, 0, -1):
		var j := rng.randi_range(0, i)
		var tmp = items[i]
		items[i] = items[j]
		items[j] = tmp


func _spawn_car(xform: Transform3D, spec: Dictionary) -> Car:
	var car: Car = SEDAN.instantiate()
	car.name = "Car%d" % cars.size()
	car.paint = spec.get("paint", Color.WHITE)
	car.body_style = int(spec.get("style", 0))
	car.number = int(spec.get("number", 0))
	car.transform = xform.translated(Vector3.UP * 0.8)
	if mode == Mode.CLIENT:
		car.damage_enabled = false  # the host owns damage
		car.show_damage = true
	add_child(car)
	cars.append(car)
	return car


func _attach_driver(car: Car, spec: Dictionary, id: int) -> void:
	var is_local: bool = id == player_id and spec.kind == "human"
	if is_local and "--autopilot=chase" in OS.get_cmdline_user_args():
		# Test hook: the local car is driven by the chaser bot (boards and rides).
		player = car
		car.can_sleep = false
		var bot := _attach(car, CHASER_DRIVER, "Chaser")
		bot.truck = rig.truck
		bot.trailer = rig.trailer
		bot.track = _track
		return
	if is_local:
		player = car
		car.can_sleep = false
		var driver := _attach(car, PLAYER_DRIVER, "PlayerDriver")
		driver.reset_requested.connect(_on_reset_requested)
		return
	if mode == Mode.CLIENT:
		car.freeze_mode = RigidBody3D.FREEZE_MODE_KINEMATIC
		car.freeze = true
	elif spec.kind == "human":
		car.can_sleep = false
		var remote := _attach(car, NET_INPUT_DRIVER, "NetInputDriver")
		remote.peer = int(spec.peer)
		remote.reset_requested.connect(respawn_car.bind(car))
	else:
		var chaser := _attach(car, CHASER_DRIVER, "Chaser")
		chaser.truck = rig.truck
		chaser.trailer = rig.trailer
		chaser.track = _track
		chaser.stuck.connect(respawn_car.bind(car))
		chaser.aggression = _bot_rng.randf_range(0.2, 1.0)
		chaser.charge_side = 1.0 if _bot_rng.randf() < 0.5 else -1.0
		# A spread of lines, mostly in and around the packed groove.
		chaser.favourite_lane = _bot_rng.randf_range(-5.0, 3.0)


func _attach(car: Node, script: Script, node_name: String) -> Node:
	var node := Node.new()
	node.set_script(script)
	node.name = node_name
	car.add_child(node)
	return node


func _on_player_destroyed() -> void:
	# Spectate the action on the trailer; left/right cycles through the cars.
	_spectate_index = 0
	_camera.target = rig.trailer


## Spectator targets: the trailer, then every car still running.
func spectate_targets() -> Array:
	var targets: Array = [rig.trailer]
	for car in cars:
		if car.is_alive():
			targets.append(car)
	return targets


func spectate_name() -> String:
	var target: Node = _camera.target
	return "the trailer" if target == rig.trailer else car_name(cars.find(target))


func _cycle_spectate(step: int) -> void:
	var targets := spectate_targets()
	_spectate_index = posmod(_spectate_index + step, targets.size())
	_camera.target = targets[_spectate_index]


func _on_reset_requested() -> void:
	if mode == Mode.CLIENT:
		net.request_reset()
	else:
		respawn_car(player)


## Puts a car back on the track where it is, or well behind the trailer if
## that spot is taken by the truck rig.
func respawn_car(car: Car) -> void:
	if not car.is_alive():
		return
	var lap := _track.lap_length()
	var here := _track.lap_fraction(car.global_position) * lap
	var truck_front := _track.lap_fraction(rig.front_bumper()) * lap
	var behind_truck := fposmod(truck_front - here, lap)
	const RIG_LENGTH := 26.0  # truck + tongue + deck + ramp, metres
	if behind_truck < RIG_LENGTH + 6.0:
		here = truck_front - RIG_LENGTH - 14.0
	var lateral := 4.0 if car.get_instance_id() % 2 == 0 else -4.0
	# Step back along the track until the spot is clear of other bodies, so a
	# pile-up doesn't respawn cars on top of each other.
	for attempt in 12:
		var xform := _track.transform_at(here - attempt * 7.0, lateral if attempt % 2 == 0 else -lateral)
		if _spot_is_clear(xform, car):
			car.respawn(xform)
			return
	car.respawn(_track.transform_at(here, lateral))


func _spot_is_clear(xform: Transform3D, ignore: Car) -> bool:
	var box := BoxShape3D.new()
	box.size = Vector3(2.6, 1.4, 5.5)
	var query := PhysicsShapeQueryParameters3D.new()
	query.shape = box
	query.transform = xform.translated(Vector3.UP * 1.0)
	query.exclude = [ignore.get_rid()]
	for hit in get_world_3d().direct_space_state.intersect_shape(query, 8):
		if hit.collider is RigidBody3D:
			return false
	return true
