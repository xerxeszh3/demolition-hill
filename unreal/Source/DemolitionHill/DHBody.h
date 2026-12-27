// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "PhysicsEngine/BodyInstance.h"

#include "dh/port/car_specs.hpp"
#include "dh/port/chassis.hpp"
#include "dh/port/gear.hpp"

class UBoxComponent;
class UMeshComponent;
class UStaticMesh;

/** What everything on wheels needs of Unreal: the cars, the truck and its trailer. */
namespace DHBody
{
	/** How glTF import turns the game's axes: x stays x, and ahead is -y. */
	inline const FQuat MeshTurn(FVector::UpVector, UE_DOUBLE_HALF_PI);

	UStaticMesh* Mesh(const FString& Name, bool bNeeded = true);
	/** A part of that car, "" its body or "_Glass" its windows. One of a mod's car is stretched to its size (dh::port::BodyFit). */
	UStaticMesh* Mesh(const dh::port::CarSetup& Car, const FString& Part, bool bNeeded = true);
	/** Something bolted on it, in the car's meshes' space, on a car with that number. */
	UStaticMesh* GearMesh(const dh::port::CarSetup& Car, const dh::port::GearOn& On, int32 Number);
	/** Its wheel, the plain one if it has none of its own; bOwn says which. */
	UStaticMesh* WheelMesh(const dh::port::CarSetup& Car, bool& bOwn);
	/** How much bigger than that its wheels are, in the mesh's space. */
	FVector WheelSize(const dh::port::CarSetup& Car);
	void Shape(UBoxComponent* Box, const dh::port::ColliderBox& As);

	/** Lets the first box, with the others welded to it, move and collide. In BeginPlay. */
	void Start(UObject* Owner, const TArray<UBoxComponent*>& Boxes, const dh::port::CarSetup& Spec);

	/** Gives a wheel the tread of those (dh::port::Tyres). */
	void Tread(UMeshComponent* Wheel, int32 Tyres);
	/** Wheel i in the body's space, ready for its mesh. bFacesOut: made for the right side only. */
	FTransform Wheel(const dh::port::Chassis& Chassis, int32 i, bool bFacesOut);
	void Dirty(UMeshComponent* Mesh, const FLinearColor& Dirt);

	// Physics thread.
	dh::port::BodyState Read(FBodyInstanceAsyncPhysicsTickHandle& Handle);
	void Push(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State, const dh::port::Vec3& Force, const dh::port::Vec3& At);
	void Push(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State, const dh::port::ChassisForces& Forces);
	/** Torque: about the centre of mass. */
	void PushAll(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::Vec3& Force, const dh::port::Vec3& Torque);
	/** Has it there, moving like that. */
	void Put(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State);
	/** Only the way it's moving. */
	void Send(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State);
	/** Puts it there, standing still. */
	void Place(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::Pose& To);
}
