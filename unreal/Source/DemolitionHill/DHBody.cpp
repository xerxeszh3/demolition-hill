// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHBody.h"

#include "Components/BoxComponent.h"
#include "Components/MeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"

#include "DHConvert.h"
#include "DemolitionHill.h"

using dh::port::Vec3;

UStaticMesh* DHBody::Mesh(const FString& Name, bool bNeeded)
{
	const FString Path = FString::Printf(TEXT("/Game/Art/Cars/%s.%s"), *Name, *Name);
	UStaticMesh* Found = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Found && bNeeded)
	{
		UE_LOG(LogDemolitionHill, Warning, TEXT("No mesh %s: run Scripts/import_art.py"), *Path);
	}
	return Found;
}

namespace
{
	UStaticMesh* Stretched(const UStaticMesh* From, const dh::port::BodyFit& Fit, const FString& Name)
	{
		const FStaticMeshRenderData* Data = From->GetRenderData();
		if (!Data || Data->LODResources.IsEmpty())
		{
			return nullptr;
		}
		const FStaticMeshLODResources& Lod = Data->LODResources[0];
		const FPositionVertexBuffer& Positions = Lod.VertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& Rest = Lod.VertexBuffers.StaticMeshVertexBuffer;
		const FColorVertexBuffer& Colors = Lod.VertexBuffers.ColorVertexBuffer;
		const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
		const int32 Count = int32(Positions.GetNumVertices());
		if (Count == 0 || Indices.Num() == 0)
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("%s can't be stretched: its corners aren't at hand"), *From->GetName());
			return nullptr;
		}
		// The mesh has the car's right along x, its back along y and up along z, in cm.
		const auto Moved = [&Fit](const FVector3f& P) {
			const Vec3 To = Fit.at({P.X * 0.01, P.Z * 0.01, P.Y * 0.01});
			return FVector3f(FVector(To.x, To.z, To.y) * 100.0);
		};
		FMeshDescription Mesh;
		FStaticMeshAttributes All(Mesh);
		All.Register();
		const int32 Channels = int32(Rest.GetNumTexCoords());
		All.GetVertexInstanceUVs().SetNumChannels(Channels);
		Mesh.ReserveNewVertices(Count);
		Mesh.ReserveNewVertexInstances(Count);
		Mesh.ReserveNewTriangles(Indices.Num() / 3);
		TVertexAttributesRef<FVector3f> At = All.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = All.GetVertexInstanceNormals(), Tangents = All.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = All.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector4f> Tints = All.GetVertexInstanceColors();
		TVertexInstanceAttributesRef<FVector2f> UVs = All.GetVertexInstanceUVs();
		for (int32 i = 0; i < Count; ++i)
		{
			const FVertexID Corner = Mesh.CreateVertex();
			const FVertexInstanceID Its = Mesh.CreateVertexInstance(Corner);
			const FVector3f P = Positions.VertexPosition(i);
			At[Corner] = Moved(P);
			// How much longer everything here got each way.
			const FVector3f More((Moved(P + FVector3f(0.5f, 0.0f, 0.0f)) - Moved(P - FVector3f(0.5f, 0.0f, 0.0f))).X, (Moved(P + FVector3f(0.0f, 0.5f, 0.0f)) - Moved(P - FVector3f(0.0f, 0.5f, 0.0f))).Y,
				(Moved(P + FVector3f(0.0f, 0.0f, 0.5f)) - Moved(P - FVector3f(0.0f, 0.0f, 0.5f))).Z);
			const FVector4f X = Rest.VertexTangentX(i), Z = Rest.VertexTangentZ(i);
			Normals[Its] = (FVector3f(Z) / More).GetSafeNormal();
			Tangents[Its] = (FVector3f(X) * More).GetSafeNormal();
			Signs[Its] = GetBasisDeterminantSign(FVector(FVector3f(X)), FVector(FVector3f(Rest.VertexTangentY(i))), FVector(FVector3f(Z)));
			Tints[Its] = FVector4f(FLinearColor(int32(Colors.GetNumVertices()) > i ? Colors.VertexColor(i) : FColor::White));
			for (int32 Channel = 0; Channel < Channels; ++Channel)
			{
				UVs.Set(Its, Channel, Rest.GetVertexUV(i, Channel));
			}
		}
		// Slots by names of their own: in the file two may have the same.
		TArray<FStaticMaterial> Slots = From->GetStaticMaterials();
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			Slots[i].ImportedMaterialSlotName = FName(*FString::Printf(TEXT("Slot%d"), i));
		}
		for (const FStaticMeshSection& Section : Lod.Sections)
		{
			const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
			All.GetPolygonGroupMaterialSlotNames()[Group] = Slots[Section.MaterialIndex].ImportedMaterialSlotName;
			for (uint32 i = 0; i < Section.NumTriangles; ++i)
			{
				const FVertexInstanceID Three[] = {FVertexInstanceID(int32(Indices[Section.FirstIndex + i * 3])), FVertexInstanceID(int32(Indices[Section.FirstIndex + i * 3 + 1])), FVertexInstanceID(int32(Indices[Section.FirstIndex + i * 3 + 2]))};
				if (Three[0] != Three[1] && Three[1] != Three[2] && Three[0] != Three[2])
				{
					Mesh.CreateTriangle(Group, Three);
				}
			}
		}
		UStaticMesh* Made = NewObject<UStaticMesh>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UStaticMesh::StaticClass(), FName(*Name)), RF_Transient);
		Made->bAllowCPUAccess = true;  // it bends as well
		Made->SetStaticMaterials(Slots);
		UStaticMesh::FBuildMeshDescriptionsParams How;
		How.bFastBuild = true;
		How.bAllowCpuAccess = true;
		How.bCommitMeshDescription = false;
		How.bMarkPackageDirty = false;
		Made->BuildFromMeshDescriptions({&Mesh}, How);
		return Made;
	}
}

UStaticMesh* DHBody::Mesh(const dh::port::CarSetup& Car, const FString& Part, bool bNeeded)
{
	const FString Name = UTF8_TO_TCHAR(Car.body) + Part;
	UStaticMesh* From = Mesh(Name, bNeeded);
	if (!From || !Car.fit.stretched)
	{
		return From;
	}
	// As long as there's a car that has it: they're big.
	static TMap<FString, TWeakObjectPtr<UStaticMesh>> Made;
	FString Key = FString::Printf(TEXT("%s %.4f %.4f"), *Name, Car.fit.wide, Car.fit.high);
	for (const double To : Car.fit.to)
	{
		Key += FString::Printf(TEXT(" %.4f"), To);
	}
	TWeakObjectPtr<UStaticMesh>& Its = Made.FindOrAdd(Key);
	if (!Its.IsValid())
	{
		const double Since = FPlatformTime::Seconds();
		Its = Stretched(From, Car.fit, FString::Printf(TEXT("%s_%08x"), *Name, GetTypeHash(Key)));
		UE_LOG(LogDemolitionHill, Verbose, TEXT("%s stretched in %.1f ms"), *Name, (FPlatformTime::Seconds() - Since) * 1000.0);
	}
	return Its.IsValid() ? Its.Get() : From;
}

UStaticMesh* DHBody::WheelMesh(const dh::port::CarSetup& Car, bool& bOwn)
{
	UStaticMesh* Own = Mesh(UTF8_TO_TCHAR(Car.body) + FString(TEXT("_Wheel")), false);
	bOwn = Own != nullptr;
	return Own ? Own : Mesh(TEXT("Wheel"));
}

FVector DHBody::WheelSize(const dh::port::CarSetup& Car)
{
	return FVector(Car.fit.tread, Car.fit.wheel, Car.fit.wheel);
}

void DHBody::Shape(UBoxComponent* Box, const dh::port::ColliderBox& As)
{
	Box->SetBoxExtent(FVector(As.size.z, As.size.x, As.size.y) * 50.0);
}

void DHBody::Start(UObject* Owner, const TArray<UBoxComponent*>& Boxes, const dh::port::CarSetup& Spec)
{
	UPhysicalMaterial* Material = NewObject<UPhysicalMaterial>(Owner);
	Material->Friction = float(dh::port::kBodyFriction);
	Material->StaticFriction = float(dh::port::kBodyFriction);
	Material->Restitution = float(dh::port::kBodyBounce);
	Material->bOverrideFrictionCombineMode = true;
	Material->FrictionCombineMode = EFrictionCombineMode::Min;
	Material->bOverrideRestitutionCombineMode = true;
	Material->RestitutionCombineMode = EFrictionCombineMode::Max;
	for (UBoxComponent* Box : Boxes)
	{
		Box->SetPhysMaterialOverride(Material);
		Box->SetNotifyRigidBodyCollision(true);
	}
	UBoxComponent* Body = Boxes[0];
	Body->BodyInstance.SleepFamily = ESleepFamily::Custom;
	Body->BodyInstance.CustomSleepThresholdMultiplier = 0.0f;
	Body->SetSimulatePhysics(true);
	Body->SetUseCCD(true);
	// Air and rolling drag are in the simulation already.
	Body->SetLinearDamping(0.0f);
	Body->SetAngularDamping(0.0f);
	Body->SetPhysicsMaxAngularVelocityInRadians(50.0f);
	Body->BodyInstance.SetInertiaConditioningEnabled(false);
	Body->SetMassOverrideInKg(NAME_None, Spec.mass, true);

	// Unreal wants the inertia along the axes where it has no cross terms:
	// tip x and z (ahead and up) to where the one there is goes away.
	const double Roll = Spec.inertia_zz;
	const double Yaw = Spec.inertia_yy;
	const double Cross = -Spec.inertia_yz;
	const double Tip = 0.5 * FMath::Atan2(2.0 * Cross, Roll - Yaw);
	const double C = FMath::Cos(Tip);
	const double S = FMath::Sin(Tip);
	const FVector Inertia(Roll * C * C + 2.0 * Cross * C * S + Yaw * S * S, Spec.inertia_xx,
		Roll * S * S - 2.0 * Cross * C * S + Yaw * C * C);
	const FQuat Axes(FRotationMatrix::MakeFromXY(FVector(C, 0.0, S), FVector::RightVector));
	const FTransform Center(Axes, DHConvert::Position(Spec.center_of_mass));

	FPhysicsCommand::ExecuteWrite(Body->BodyInstance.GetPhysicsActorHandle(), [&](const FPhysicsActorHandle& Actor) {
		FPhysicsInterface::SetMass_AssumesLocked(Actor, float(Spec.mass));
		FPhysicsInterface::SetComLocalPose_AssumesLocked(Actor, Center);
		FPhysicsInterface::SetMassSpaceInertiaTensor_AssumesLocked(Actor, Inertia * 10000.0);
	});
}

FTransform DHBody::Wheel(const dh::port::Chassis& Chassis, int32 i, bool bFacesOut)
{
	const Vec3 Up{0.0, 1.0, 0.0};
	const double Steer = -Chassis.sim().wheels()[i].steer_angle;
	dh::port::Pose Pose;
	Pose.origin = Chassis.wheel_center(i);
	Pose.right = Pose.right.rotated(Up, Steer);
	Pose.back = Pose.back.rotated(Up, Steer).rotated(Pose.right, Chassis.spin_angle(i));
	Pose.up = Pose.up.rotated(Pose.right, Chassis.spin_angle(i));
	// Left ones are first and third.
	const bool bTurned = bFacesOut && i % 2 == 0;
	return FTransform(DHConvert::Rotation(Pose) * (bTurned ? MeshTurn.Inverse() : MeshTurn), DHConvert::Position(Pose.origin));
}

void DHBody::Tread(UMeshComponent* Wheel, int32 Tyres)
{
	for (int32 Slot = 0; Slot < Wheel->GetNumMaterials(); ++Slot)
	{
		if (UMaterialInstanceDynamic* Skin = Wheel->CreateDynamicMaterialInstance(Slot))
		{
			Skin->SetScalarParameterValue(TEXT("Tread"), float(Tyres));
		}
	}
}

void DHBody::Dirty(UMeshComponent* Mesh, const FLinearColor& Dirt)
{
	for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
	{
		if (UMaterialInstanceDynamic* Skin = Mesh->CreateDynamicMaterialInstance(Slot))
		{
			Skin->SetVectorParameterValue(TEXT("Dirt"), Dirt);
		}
	}
}

dh::port::BodyState DHBody::Read(FBodyInstanceAsyncPhysicsTickHandle& Handle)
{
	const FVector Location = Handle->X();
	const FQuat Turn = Handle->R();
	dh::port::BodyState State;
	State.pose = DHConvert::Pose(Location, Turn);
	State.center_of_mass = DHConvert::Position(Location + Turn.RotateVector(Handle->CenterOfMass()));
	State.linear_velocity = DHConvert::Position(FVector(Handle->V()));
	State.angular_velocity = DHConvert::Spin(FVector(Handle->W()));
	return State;
}

void DHBody::Push(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State, const Vec3& Force, const Vec3& At)
{
	Handle->AddForce(DHConvert::Force(Force));
	Handle->AddTorque(DHConvert::Torque((At - State.center_of_mass).cross(Force)));
}

void DHBody::Push(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State, const dh::port::ChassisForces& Forces)
{
	Handle->AddForce(DHConvert::Force(Forces.drag));
	for (const dh::port::WheelForce& Wheel : Forces.wheels)
	{
		if (Wheel.active)
		{
			Push(Handle, State, Wheel.force, Wheel.point);
		}
	}
}

void DHBody::PushAll(FBodyInstanceAsyncPhysicsTickHandle& Handle, const Vec3& Force, const Vec3& Torque)
{
	Handle->AddForce(DHConvert::Force(Force));
	Handle->AddTorque(DHConvert::Torque(Torque));
}

void DHBody::Send(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State)
{
	Handle->SetV(DHConvert::Position(State.linear_velocity));
	Handle->SetW(DHConvert::Spin(State.angular_velocity));
}

void DHBody::Put(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::BodyState& State)
{
	const FTransform At = DHConvert::Transform(State.pose);
	Handle->SetX(At.GetLocation());
	Handle->SetR(At.GetRotation());
	Send(Handle, State);
}

void DHBody::Place(FBodyInstanceAsyncPhysicsTickHandle& Handle, const dh::port::Pose& To)
{
	const FTransform At = DHConvert::Transform(To);
	Handle->SetX(At.GetLocation());
	Handle->SetR(At.GetRotation());
	Handle->SetV(FVector::ZeroVector);
	Handle->SetW(FVector::ZeroVector);
}
