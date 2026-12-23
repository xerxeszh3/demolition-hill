// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include "dh/port/vec.hpp"

// Between the simulation's axes (metres, x right, y up, -z ahead, right-handed)
// and Unreal's (centimetres, x ahead, y right, z up, left-handed).
namespace DHConvert
{
	inline FVector Direction(const dh::port::Vec3& V) { return FVector(-V.z, V.x, V.y); }
	inline dh::port::Vec3 Direction(const FVector& V) { return {V.Y, V.Z, -V.X}; }

	inline FVector Position(const dh::port::Vec3& V) { return Direction(V) * 100.0; }
	inline dh::port::Vec3 Position(const FVector& V) { return Direction(V * 0.01); }

	// N to kg cm/s^2.
	inline FVector Force(const dh::port::Vec3& V) { return Direction(V) * 100.0; }

	// Turning things change sign as well: the two spaces are mirror images.
	inline FVector Spin(const dh::port::Vec3& V) { return FVector(V.z, -V.x, -V.y); }
	inline dh::port::Vec3 Spin(const FVector& V) { return {-V.Y, -V.Z, V.X}; }

	// N m to kg cm^2/s^2.
	inline FVector Torque(const dh::port::Vec3& V) { return Spin(V) * 10000.0; }

	inline FQuat Rotation(const dh::port::Pose& P)
	{
		return FQuat(FMatrix(Direction(-P.back), Direction(P.right), Direction(P.up), FVector::ZeroVector));
	}

	inline FTransform Transform(const dh::port::Pose& P) { return FTransform(Rotation(P), Position(P.origin)); }

	inline dh::port::Pose Pose(const FVector& Location, const FQuat& Turn)
	{
		return {Position(Location), Direction(Turn.GetAxisY()), Direction(Turn.GetAxisZ()), -Direction(Turn.GetAxisX())};
	}
}
