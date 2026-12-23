# SPDX-License-Identifier: GPL-3.0-or-later
# Bot that tries to win: lines up behind the trailer's ramp, drives up,
# creeps toward the front of the deck (leaving room for a second car) and
# holds the brake. When someone else is close to winning, an aggressive bot
# charges the ramp harder and with sloppier line-up, slamming into whoever
# is riding at the back. A lapped bot can't score, so it passes the truck to
# get back on the lead lap and comes round again to board.
# It watches the traffic (see Traffic): cars take a lane each on the way
# round and queue for the ramp. They only drive into each other on purpose
# (a rider close to winning, or patience running out behind a dawdler), or
# when they lose it.
extends Node

@export var max_closing_speed := 8.0  # m/s faster than the truck when closing on it
@export var chase_speed := 14.0       # m/s faster than the truck when a long way behind
@export var boarding_margin := 2.5    # m/s faster than the truck when closing in
@export var ramp_attack_margin := 5.0 # m/s faster than the truck when driving up the ramp
@export var merge_distance := 12.0    # m behind the ramp tail where the bot lines up
@export var steer_gain := 1.4

## Seconds nearly stationary (and not riding) before asking for a respawn.
@export var stuck_seconds := 4.0

## Seconds without getting anywhere along the track while the truck drives
## on (a three-point turn that never comes out) before asking for a respawn.
@export var no_progress_seconds := 8.0

## Emitted when the bot is stuck (flipped, high-centred, wedged).
signal stuck

## Beyond this distance behind the ramp (along the track) the bot follows the
## racing line instead of aiming straight at the trailer.
@export var track_follow_distance := 25.0

var truck: DHVehicle
var trailer: Trailer
var track: OvalTrack
## 0..1: how early and how hard this bot goes after riders.
var aggression := 0.5
## Highest hold progress (0..1) among other cars on the trailer; set by the round.
var threat := 0.0
## The rider with that hold progress (null if nobody else is holding).
var threat_car: DHVehicle
## The truck has put this car a lap down (set by the round): riding won't
## score until it passes the truck's front bumper.
var lapped := false
## Which flank this bot rams a rider from (+1 right, -1 left); set by the
## round from its seeded bot RNG so rounds replay from their seed.
var charge_side := 1.0
## The line round the track this bot likes, metres from the centreline.
var favourite_lane := 0.0
## Current decision, for debugging and tests.
var state := ""
var _stuck_for := 0.0
## Seconds pushing on the throttle without getting anywhere (nose in a wall).
var _blocked_for := 0.0
var _reverse_left := 0.0
var _reverse_steer := 0.0
var _last_forward_speed := 0.0
## Steer held through a U-turn when spun round (0: not turning).
var _turn_side := 0.0
## Lap distance at the last real progress, and how long since.
var _progress_at := 0.0
var _no_progress_for := 0.0
var _traffic: Traffic
var _aids := DrivingAids.new()
## Seconds spent queuing behind someone, and left of shoving through.
var _queued_for := 0.0
var _barging_left := 0.0
var _queue_ahead_z := 0.0
## Seconds leaning on the trailer's side, and left before ramming again.
var _leaning_for := 0.0
var _ram_rest := 0.0

@onready var _car: DHVehicle = get_parent()


func _physics_process(delta: float) -> void:
	if truck == null or trailer == null:
		return
	if not _car.is_alive():
		state = "dead"
		_car.set_driver_input(0.0, 0.0, 0.0, false)
		return
	var moving := _car.linear_velocity.length() > 0.7 or _car.get_ground_relative_speed() > 0.7
	_stuck_for = 0.0 if moving or trailer.carries(_car) else _stuck_for + delta
	if _stuck_for >= stuck_seconds or _going_nowhere(delta):
		_stuck_for = 0.0
		_no_progress_for = 0.0
		_progress_at = -1.0  # measure afresh from wherever we respawn
		_turn_side = 0.0
		_reverse_left = 0.0
		stuck.emit()
		return
	var tr := trailer.global_transform
	var local := tr.affine_inverse() * _car.global_position
	var truck_speed := truck.get_forward_speed()
	if _traffic == null and track != null:
		_traffic = Traffic.new(_car, track, trailer)
	if _traffic != null:
		_traffic.ignored = [threat_car] if _charging() and threat_car != null else []
		_traffic.update(delta)
	_barging_left = maxf(_barging_left - delta, 0.0)
	if not trailer.carries(_car) and _unstick(delta):
		return

	if trailer.carries(_car):
		if _charging() and _car_ahead_on_deck(local):
			# Aboard behind the leader: keep shoving instead of parking.
			state = "shove"
			var aim := tr * Vector3(0.5 * charge_side, 0.0, local.z - 5.0)
			_car.set_driver_input(1.0, 0.0, DrivingUtil.steer_toward(_car, aim, 1.5), false)
			return
		if lapped and track != null:
			# Riding a lap down scores nothing: drive off and go pass the truck.
			state = "leave"
			var off := tr * Vector3(6.0 * charge_side, 0.0, local.z - 3.0)
			_car.set_driver_input(1.0, 0.0, DrivingUtil.steer_toward(_car, off, 2.0), false)
			return
		state = "ride"
		_ride(local)
		return

	var ramp_tail_z := trailer.deck_length * 0.5 + trailer.ramp_length
	if track != null and lapped:
		_unlap()
		return
	if track != null and _follow_track(tr * Vector3(0.0, 0.0, ramp_tail_z), truck_speed):
		return
	if _charging() and threat_car != null and _flank_attack(local, tr, truck_speed):
		return
	var behind := local.z > trailer.deck_length * 0.5 - 1.0
	var gap := local.z - ramp_tail_z
	var target: Vector3
	var desired: float
	var alongside := not behind and local.z > -trailer.deck_length * 0.5 - 6.0 \
		and absf(local.x) < trailer.deck_width * 0.5 + 3.0
	var queuing := behind and _must_queue(local, delta)
	if alongside:
		# Beside the trailer: ease off and drop back on our own side so we
		# don't shove it sideways, then line up behind it.
		state = "alongside"
		var side := 1.0 if local.x >= 0.0 else -1.0
		target = tr * Vector3(side * 4.5, 0.0, local.z - 10.0)
		desired = truck_speed - 3.0
	elif not queuing and behind and gap < merge_distance and absf(local.x) < 3.0 and _boarding_ok(local, tr, _charging()):
		# Merge onto the trailer's centreline a few metres ahead and drive up
		# (harder when charging a rider who's about to win).
		state = "charge" if _charging() else "attack"
		# A charging bot aims off-centre to clip the rider's rear corner and
		# spin them off the side; a boarding bot keeps to the centreline.
		var offset := (0.6 * charge_side) if _charging() else 0.0
		target = tr * Vector3(offset, 0.0, local.z - 6.0)
		desired = truck_speed + ramp_attack_margin + (4.0 * aggression if _charging() else 0.0)
	elif not queuing and behind and gap < merge_distance:
		# Close behind but not lined up (or rig turning): hold station a few
		# metres back on the centreline; drops back off the ramp if misaligned.
		state = "hold"
		target = tr * Vector3(0.0, 0.0, minf(local.z, ramp_tail_z + 6.0) - 6.0)
		desired = truck_speed + clampf((gap - 6.0) * 0.5, -3.0, 2.0)
	elif queuing:
		# Someone's ahead of us for the ramp: tuck in behind, a little to one
		# side, and take our turn (or their place if they make a mess of it).
		state = "queue"
		var place := maxf(_queue_ahead_z + 8.5, ramp_tail_z + 3.0)
		target = tr * Vector3(1.6 * charge_side, 0.0, minf(local.z, place + 8.0) - 8.0)
		desired = truck_speed + clampf((local.z - place) * 0.4, -3.0, 4.0)
	else:
		# Close in on the ramp tail; faster the further behind.
		state = "close"
		target = tr * Vector3(0.0, 0.0, ramp_tail_z + 4.0)
		var distance := _car.global_position.distance_to(target)
		var max_close := max_closing_speed + (3.0 if _charging() else 0.0)
		desired = truck_speed + clampf(distance * 0.4, boarding_margin, max_close)
	if track != null and state == "close":
		var here := track.lap_fraction(_car.global_position) * track.lap_length()
		desired = minf(desired, _corner_limit(here, 0.0))
	_drive_to(target, desired)


## Steers for `target` at `desired` m/s, minding the traffic and the grip.
func _drive_to(target: Vector3, desired: float) -> void:
	var steer := DrivingUtil.steer_toward(_car, target, steer_gain)
	if _traffic != null and _barging_left <= 0.0:
		desired = _traffic.limit_speed(desired)
		steer = _traffic.guard_steer(steer)
	var pedals := DrivingUtil.speed_control(_car.get_forward_speed(), desired)
	var throttle := minf(pedals[0], DrivingUtil.heading_throttle_cap(_car, target))
	_drive(throttle, pedals[1], steer)


## With the same feel for the tyres letting go that players get.
func _drive(throttle: float, brake: float, steer: float) -> void:
	_aids.update(_car, throttle, brake, steer, false, get_physics_process_delta_time())
	_car.set_driver_input(_aids.throttle, _aids.brake, _aids.steer, false)


## Whether to wait for the car ahead of us at the ramp. Patience is finite:
## hot-headed bots soon push past, which is a nudge up the back for whoever
## is dithering there.
func _must_queue(local: Vector3, delta: float) -> bool:
	if _traffic == null or _charging() or _barging_left > 0.0:
		return false
	var ahead := _traffic.ahead_in_queue(local)
	if ahead == null:
		_queued_for = maxf(_queued_for - delta, 0.0)
		return false
	_queue_ahead_z = trailer.to_local(ahead.global_position).z
	_queued_for += delta
	if _queued_for > lerpf(14.0, 5.0, aggression):
		_queued_for = 0.0
		_barging_left = 3.0
		return false
	return true


## Side attack on a rider about to win: come up beside the trailer level with
## them, then steer into their flank to shove them off the 3 m deck.
## Returns false when not in position for it (e.g. still far behind).
func _flank_attack(local: Vector3, tr: Transform3D, truck_speed: float) -> bool:
	var rider := tr.affine_inverse() * threat_car.global_position
	var half_width := trailer.deck_width * 0.5
	if local.z > trailer.deck_length * 0.5 + trailer.ramp_length + 14.0:
		return false  # still well behind: the normal approach brings us up
	var side := signf(local.x) if absf(local.x) > 0.5 else charge_side
	var level := absf(local.z - rider.z) < 1.8
	# One good hit, then back off for another run: leaning on the trailer
	# doesn't reach the rider, it only folds up the rig.
	var delta := get_physics_process_delta_time()
	_ram_rest = maxf(_ram_rest - delta, 0.0)
	_leaning_for = _leaning_for + delta if absf(local.x) < half_width + 1.4 else 0.0
	if _leaning_for > 0.4:
		_leaning_for = 0.0
		_ram_rest = 4.0
	var target: Vector3
	var desired: float
	if level and _ram_rest <= 0.0 and absf(local.x) < half_width + 3.5:
		state = "ram"
		target = threat_car.global_position
		desired = truck_speed + 2.0
	else:
		state = "flank"
		target = tr * Vector3(side * (half_width + 2.8), 0.0, rider.z + 1.0)
		desired = truck_speed + clampf((local.z - rider.z) * 0.5, -3.0, 4.0)
	_drive_to(target, desired)
	return true


## Nose against a wall or a wreck: back out with the wheels turned the other
## way, like a driver would, before the slower respawn kicks in.
func _unstick(delta: float) -> bool:
	var wrong_way := _wrong_way()
	if _reverse_left > 0.0:
		# Seconds of actually backing up: wheels scrabbling uphill don't count
		# in full.
		var backing := -_car.get_forward_speed()
		_reverse_left -= delta * (1.0 if backing > 0.8 else 0.4)
		state = "reverse"
		# Straight out first: full lock scrubs off what little pull there is.
		_drive(0.0, 1.0, -_reverse_steer * clampf(backing, 0.0, 1.0))
		return true
	var input := _car.get_driver_input()
	var speed := _car.get_forward_speed()
	var gaining := (speed - _last_forward_speed) / delta > 0.5
	_last_forward_speed = speed
	# Pushing without picking up speed. A car still rolling back out of a
	# reverse is speeding up, not blocked: counting it would loop forever.
	var pushing := input[0] > 0.25 and speed < 1.0 and not gaining
	_blocked_for = _blocked_for + delta if pushing else 0.0
	if _blocked_for > 1.2:
		_blocked_for = 0.0
		_reverse_left = 1.6
		_reverse_steer = signf(input[2]) if absf(input[2]) > 0.2 else 1.0
		return false
	if _turn_side == 0.0 and absf(wrong_way) > 110.0 and absf(speed) < 4.0:
		_turn_side = _u_turn_side()
	if _turn_side != 0.0:
		if absf(wrong_way) < 60.0:
			_turn_side = 0.0
		else:
			# Spun round. Chasing a point just up the track at full lock can
			# orbit it forever, so commit to one slow U-turn across the
			# width (backing off whatever wall stops it, above).
			state = "turn round"
			_drive(0.5, 0.0, _turn_side)
			return true
	return false


## Which way (steer sign) to U-turn so the circle sweeps over the wider part
## of the track rather than into the near wall.
func _u_turn_side() -> float:
	var here := track.lap_fraction(_car.global_position) * track.lap_length()
	var across := track.transform_at(here).basis.x
	var lateral := (_car.global_position - track.point_at(here)).dot(across)
	var toward := _car.global_transform.basis.x.dot(across)  # steering right moves us this way
	var side := -signf(lateral * toward)
	return side if side != 0.0 else 1.0


## Far from the trailer: drive the racing line. Returns false when close
## enough to switch to the direct line-up logic.
func _follow_track(ramp_tail: Vector3, truck_speed: float) -> bool:
	var lap := track.lap_length()
	var here := track.lap_fraction(_car.global_position) * lap
	var behind := fposmod(track.lap_fraction(ramp_tail) * lap - here, lap)
	if behind > lap - trailer.deck_length - trailer.ramp_length:
		return false  # past the ramp's tail: on it, or beside the trailer
	var truck_front := track.lap_fraction(truck.global_position) * lap + 3.0
	var ahead_of_truck := fposmod(here - truck_front, lap)
	var desired: float
	var lateral := 0.0
	if ahead_of_truck < 30.0:
		# Just ahead of the rig on the lead lap: letting the truck past would
		# lap us, so keep clear of its path and run on round to its tail.
		var my_lateral := (_car.global_position - track.point_at(here)).dot(track.transform_at(here).basis.x)
		lateral = 6.0 if my_lateral >= 0.0 else -6.0
		desired = truck_speed + max_closing_speed
		state = "track-ahead"
	elif behind > track_follow_distance:
		desired = truck_speed + clampf(behind * 0.15, boarding_margin, chase_speed)
		state = "track"
		# Spread out over the track while there's a way to go; come in toward
		# the middle to line up as the ramp gets close.
		lateral = favourite_lane * clampf((behind - track_follow_distance) / 40.0, 0.0, 1.0)
	else:
		return false
	lateral = _traffic.pick_lane(lateral, _rig_lateral() if ahead_of_truck < 30.0 else NAN)
	desired = minf(desired, _corner_limit(here, lateral))
	var target := _lane_point(here, lateral)
	_drive_to(target, desired)
	return true


## Speed that leaves some grip in hand through the turns: less of it out on
## the loose dirt than in the packed groove.
func _corner_limit(here: float, lane: float) -> float:
	var lateral := track.track_coords(track.to_local(_car.global_position)).y
	var grip := lerpf(0.5, 0.38, smoothstep(1.0, 4.5, maxf(lateral, lane)))
	return track.corner_speed_limit(here, lane, grip, 4.0)


## Where to aim to run along `lane`: a second or so ahead, and past the lane
## when we've drifted off it, since the tyres slip wide in the turns.
func _lane_point(here: float, lane: float) -> Vector3:
	var off := track.track_coords(track.to_local(_car.global_position)).y - lane
	return track.point_at(here + maxf(12.0, _car.get_forward_speed()), lane - clampf(off * 0.6, -2.5, 2.5))


## Metres from the centreline to the trailer.
func _rig_lateral() -> float:
	return track.track_coords(track.to_local(trailer.global_position)).y


## Degrees from our nose round to the racing direction (positive: turn right).
func _wrong_way() -> float:
	if track == null:
		return 0.0
	var here := track.lap_fraction(_car.global_position) * track.lap_length()
	var ahead := track.point_at(here + 3.0) - track.point_at(here)
	var local := _car.global_transform.basis.inverse() * ahead
	return rad_to_deg(atan2(local.x, -local.z))


## Moving (so not caught by the stuck timer) but not along the track: wedged
## against a wall, shuffling back and forth, while the truck drives away.
func _going_nowhere(delta: float) -> bool:
	if track == null:
		return false
	var lap := track.lap_length()
	var here := track.lap_fraction(_car.global_position) * lap
	var gained := fposmod(here - _progress_at + lap * 0.5, lap) - lap * 0.5
	# Only forward progress counts: reversing down the track is going nowhere.
	if _progress_at < 0.0 or trailer.carries(_car) or gained > 8.0 or truck.get_forward_speed() < 3.0:
		_progress_at = here
		_no_progress_for = 0.0
		return false
	_no_progress_for += delta
	return _no_progress_for >= no_progress_seconds


## A lap down: drive the racing line flat out and overtake the rig on
## whichever side we're on, until our nose passes its front bumper.
func _unlap() -> void:
	var lap := track.lap_length()
	var here := track.lap_fraction(_car.global_position) * lap
	var truck_at := track.lap_fraction(truck.global_position) * lap
	var gap := fposmod(truck_at - here, lap)
	var lateral := 0.0
	if gap < 60.0 or gap > lap - 15.0:  # move over well before reaching the ramp
		var my_lateral := (_car.global_position - track.point_at(here)).dot(track.transform_at(here).basis.x)
		lateral = 6.0 if my_lateral >= 0.0 else -6.0
	state = "unlap"
	lateral = _traffic.pick_lane(lateral, _rig_lateral() if lateral != 0.0 else NAN)
	var desired := minf(truck.get_forward_speed() + max_closing_speed, _corner_limit(here, lateral))
	var target := _lane_point(here, lateral)
	_drive_to(target, desired)


## Another car is on the deck within a few metres ahead of us.
func _car_ahead_on_deck(local: Vector3) -> bool:
	var space := _car.get_world_3d().direct_space_state
	var query := PhysicsRayQueryParameters3D.create(
		_car.global_position + Vector3.UP * 0.3,
		trailer.global_transform * Vector3(local.x, local.y + 0.3, local.z - 6.0))
	query.exclude = [_car.get_rid(), trailer.get_rid()]
	var hit := space.intersect_ray(query)
	return not hit.is_empty() and hit.collider is DHVehicle


## A rider is close enough to winning that this bot goes after them.
func _charging() -> bool:
	return aggression > 0.0 and threat > lerpf(0.85, 0.3, aggression)


## Commit to the ramp only on a fairly straight run, lined up with the
## trailer; once on the ramp, give up if we're hanging off its side.
## A charging bot accepts a sloppier line.
func _boarding_ok(local: Vector3, tr: Transform3D, charging := false) -> bool:
	var slack := 1.6 if charging else 1.0
	var heading_error := absf(rad_to_deg((-_car.global_transform.basis.z).signed_angle_to(-tr.basis.z, Vector3.UP)))
	var on_ramp := local.z < trailer.deck_length * 0.5 + trailer.ramp_length + 1.0
	if on_ramp:
		return absf(local.x) < 0.8 * slack and heading_error < 25.0 * slack
	var rig_angle := absf(rad_to_deg((-truck.global_transform.basis.z).signed_angle_to(-tr.basis.z, Vector3.UP)))
	return rig_angle < 8.0 * slack and heading_error < 12.0 * slack and absf(local.x) < 1.5 * slack


func _ride(local: Vector3) -> void:
	var front_spot := -trailer.deck_length * 0.5 + 3.2
	# Hold the deck centreline and the trailer's heading (aim a few metres
	# ahead on the centreline; only bites while creeping forward).
	var aim := trailer.global_transform * Vector3(0.0, 0.0, local.z - 5.0)
	var steer := DrivingUtil.steer_toward(_car, aim, 1.5)
	# Rolling wheels don't grip sideways, so sit tight on the brakes through
	# the corners and shuffle forward on the straights.
	var turning := absf(trailer.angular_velocity.y) > 0.12
	if local.z > front_spot and not turning and _car.get_ground_relative_speed() < 1.0:
		_car.set_driver_input(0.25, 0.0, steer, false)
	else:
		_car.set_driver_input(0.0, 1.0, steer, false)
