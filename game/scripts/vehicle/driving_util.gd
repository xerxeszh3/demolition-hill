# SPDX-License-Identifier: GPL-3.0-or-later
# Small helpers shared by AI drivers.
class_name DrivingUtil
extends RefCounted


## Steering input (-1..1) that turns `car` toward `target` (world space).
static func steer_toward(car: Node3D, target: Vector3, gain := 2.0) -> float:
	var local := car.global_transform.affine_inverse() * target
	# Local space: forward is -Z, right is +X.
	var steer := atan2(local.x, -local.z) * gain
	if car is RigidBody3D:
		var body := car as RigidBody3D
		var speed := body.linear_velocity.length()
		# Catch slides: positive yaw rate is turning left; steering right is positive.
		steer += body.angular_velocity.y * 0.35
		# Less lock at speed, like a driver who doesn't want to spin.
		var limit := clampf(7.0 / maxf(speed, 1.0), 0.25, 1.0)
		return clampf(steer, -limit, limit)
	return clampf(steer, -1.0, 1.0)


## Caps the throttle when the target is well off the nose, so a bot turning
## around (or catching a slide) doesn't floor it into a donut.
static func heading_throttle_cap(car: Node3D, target: Vector3) -> float:
	var local := car.global_transform.affine_inverse() * target
	var angle := absf(rad_to_deg(atan2(local.x, -local.z)))
	return clampf(1.0 - (angle - 25.0) / 50.0, 0.45, 1.0)


## Simple proportional speed control: returns [throttle, brake].
static func speed_control(current: float, target: float, gain := 0.35) -> Array[float]:
	var error := target - current
	if error < -1.0:
		return [0.0, clampf(-error * 0.2, 0.0, 0.7)]
	return [clampf(0.15 + error * gain, 0.0, 1.0), 0.0]
