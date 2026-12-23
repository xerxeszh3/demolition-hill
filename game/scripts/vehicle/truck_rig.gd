# SPDX-License-Identifier: GPL-3.0-or-later
# Spawns the pickup and trailer coupled by a ball hitch (PinJoint3D).
class_name TruckRig
extends RefCounted

const PICKUP := preload("res://scenes/vehicles/pickup.tscn")
const TRAILER := preload("res://scenes/trailer/trailer.tscn")

## The truck runs chains on the snow track, to get two cars up the slopes.
const SNOW_CHAINS := 1.35

var truck: Car
var trailer: Trailer
var hitch: PinJoint3D


## Spawns the rig with the truck at `truck_xform` (on the ground; the rig is
## dropped from slightly above) and the trailer straight behind it, or
## following the `track` round behind it when there is one.
static func spawn(parent: Node, truck_xform: Transform3D, drop_height := 0.5, track: OvalTrack = null) -> TruckRig:
	var rig := TruckRig.new()
	var raised := truck_xform.translated(Vector3.UP * (0.75 + drop_height))

	rig.truck = PICKUP.instantiate()
	rig.truck.name = "Truck"
	rig.truck.transform = raised
	if track != null and track.paving == OvalTrack.Paving.SNOW:
		rig.truck.grip_scale *= SNOW_CHAINS
	parent.add_child(rig.truck)

	rig.trailer = TRAILER.instantiate()
	rig.trailer.name = "Trailer"
	var hitch_world := raised * (rig.truck.get_node("Hitch") as Marker3D).position
	rig.trailer.transform = _trailer_behind(raised, hitch_world, rig.trailer, track)
	rig.trailer.track = track
	parent.add_child(rig.trailer)
	rig.trailer.settle_ramp()

	rig.hitch = PinJoint3D.new()
	rig.hitch.name = "Hitch"
	parent.add_child(rig.hitch)
	rig.hitch.global_position = hitch_world
	rig.hitch.node_a = rig.hitch.get_path_to(rig.truck)
	rig.hitch.node_b = rig.hitch.get_path_to(rig.trailer)
	return rig


## Where the trailer goes with its coupler at `hitch_world`: in line with the
## truck, or lying along the track (which curves, climbs and tilts).
static func _trailer_behind(truck_xform: Transform3D, hitch_world: Vector3, trailer_node: Trailer, track: OvalTrack) -> Transform3D:
	var basis := truck_xform.basis
	if track != null:
		var here := track.track_coords(track.to_local(truck_xform.origin))
		var hitch_at := here.x - truck_xform.origin.distance_to(hitch_world)
		# Tail first: the deck's middle then hangs over the inside of a turn,
		# where a slope is lower, instead of the tail digging into the outside.
		var tail_at := hitch_at + trailer_node.hitch_local().z - trailer_node.deck_length * 0.5 - trailer_node.ramp_length
		var under_hitch := track.point_at(hitch_at, here.y)
		var under_tail := track.point_at(tail_at, here.y)
		var up := track.transform_at((hitch_at + tail_at) * 0.5, here.y).basis.y
		basis = track.global_basis * Basis.looking_at(under_hitch - under_tail, up)
	return Transform3D(basis, hitch_world - basis * trailer_node.hitch_local())


## Teleports the whole rig, at rest, to `truck_xform` (on the ground), laid
## out like spawn does. Used when the rig jackknifes or gets stuck.
func reset_to(truck_xform: Transform3D, riders: Array = [], track: OvalTrack = null) -> void:
	# Riders keep their pose relative to the deck so a recovery never robs them.
	var carried := []
	for car in riders:
		if trailer.carries(car):
			carried.append([car, trailer.global_transform.affine_inverse() * car.global_transform])
	var raised := truck_xform.translated(Vector3.UP * 0.9)
	var hitch_world := raised * (truck.get_node("Hitch") as Marker3D).position
	var trailer_xform := _trailer_behind(raised, hitch_world, trailer, track)
	for pair in [[truck, raised], [trailer, trailer_xform]]:
		var body: DHVehicle = pair[0]
		PhysicsServer3D.body_set_state(body.get_rid(), PhysicsServer3D.BODY_STATE_TRANSFORM, pair[1])
		PhysicsServer3D.body_set_state(body.get_rid(), PhysicsServer3D.BODY_STATE_LINEAR_VELOCITY, Vector3.ZERO)
		PhysicsServer3D.body_set_state(body.get_rid(), PhysicsServer3D.BODY_STATE_ANGULAR_VELOCITY, Vector3.ZERO)
		body.reset_dynamics()
		body.reset_physics_interpolation()
	for pair in carried:
		var car: DHVehicle = pair[0]
		var pose: Transform3D = pair[1]
		# Hanging off the side it would snag the ground and hold the rig back.
		pose.origin.x = clampf(pose.origin.x, -0.5, 0.5)
		var xform: Transform3D = trailer_xform * pose
		PhysicsServer3D.body_set_state(car.get_rid(), PhysicsServer3D.BODY_STATE_TRANSFORM, xform.translated(Vector3.UP * 0.05))
		PhysicsServer3D.body_set_state(car.get_rid(), PhysicsServer3D.BODY_STATE_LINEAR_VELOCITY, Vector3.ZERO)
		PhysicsServer3D.body_set_state(car.get_rid(), PhysicsServer3D.BODY_STATE_ANGULAR_VELOCITY, Vector3.ZERO)
		car.reset_physics_interpolation()


## Angle between truck and trailer headings, degrees (0 = straight).
func hitch_angle() -> float:
	var truck_fwd := -truck.global_transform.basis.z
	var trailer_fwd := -trailer.global_transform.basis.z
	return rad_to_deg(truck_fwd.signed_angle_to(trailer_fwd, Vector3.UP))


## World position of the truck's front bumper (used for lap progress).
func front_bumper() -> Vector3:
	return truck.global_transform * Vector3(0.0, 0.0, -3.0)
