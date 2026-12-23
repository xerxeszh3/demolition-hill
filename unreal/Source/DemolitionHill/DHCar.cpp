// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHCar.h"

#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

#include "DHBodywork.h"
#include "DHConvert.h"
#include "DHTrack.h"
#include "DemolitionHill.h"

using dh::port::Vec3;

namespace
{
	// How glTF import turns the game's axes: x stays x, and ahead is -y.
	const FQuat MeshTurn(FVector::UpVector, UE_DOUBLE_HALF_PI);

	// The chase camera of the Godot game (metres).
	constexpr double CameraDistance = 7.5;
	constexpr double CameraHeight = 2.4;
	constexpr double CameraAhead = 4.0;
	constexpr double CameraSharpness = 6.0;
	constexpr double CameraFov = 70.0;  // up and down, as Godot has it
	constexpr double CameraFovPerSpeed = 0.4;

	constexpr double RideHeight = 0.72;  // m from the ground to the body's origin
	constexpr double StepsPerSecond = 120.0;

	FVector BoxExtent(const dh::port::ColliderBox& Box)
	{
		return FVector(Box.size.z, Box.size.x, Box.size.y) * 50.0;
	}

	UStaticMesh* CarMesh(const FString& Name, bool bNeeded = true)
	{
		const FString Path = FString::Printf(TEXT("/Game/Art/Cars/%s.%s"), *Name, *Name);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh && bNeeded)
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("No car mesh %s: run Scripts/import_art.py"), *Path);
		}
		return Mesh;
	}
}

ADHCar::ADHCar()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	bAsyncPhysicsTickEnabled = true;

	const auto Box = [this](const TCHAR* Name, const dh::port::ColliderBox& Shape) {
		UBoxComponent* Component = CreateDefaultSubobject<UBoxComponent>(Name);
		Component->SetBoxExtent(BoxExtent(Shape));
		Component->SetCollisionProfileName(TEXT("PhysicsActor"));
		Component->SetRelativeLocation(DHConvert::Position(Shape.center));
		return Component;
	};
	Lower = Box(TEXT("Lower"), dh::port::kLowerBox);
	RootComponent = Lower;
	Cabin = Box(TEXT("Cabin"), dh::port::kCabinBox);
	Cabin->SetupAttachment(Lower);

	const auto Part = [this](const FString& Name) {
		UStaticMeshComponent* Component = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
		Component->SetupAttachment(Lower);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetRelativeRotation(MeshTurn);
		return Component;
	};
	Body = CreateDefaultSubobject<UDHBodywork>(TEXT("Body"));
	Body->SetupAttachment(Lower);
	for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
	{
		Wheels.Add(Part(FString::Printf(TEXT("Wheel%d"), i)));
	}
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Lower);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
}

void ADHCar::Setup(const ADHTrack* Track, int32 Style, EDHDriver Driving)
{
	Oval = Track->Shape();
	Ground = Oval.ground();
	Spec = dh::port::car_setup(static_cast<dh::port::BodyStyle>(Style));
	Chassis = dh::port::Chassis(Spec.params);
	Who = Driving;
	Style_ = Style;
	// Some cars come with wheels of their own.
	UStaticMesh* Own = CarMesh(FString(UTF8_TO_TCHAR(Spec.name)) + TEXT("_Wheel"), false);
	bWheelsFaceOut = Own != nullptr;
	for (UStaticMeshComponent* Wheel : Wheels)
	{
		Wheel->SetStaticMesh(Own ? Own : CarMesh(TEXT("Wheel")));
	}
}

void ADHCar::Join(const TSharedRef<FDHField>& Race, int32 Index, double HoldSeconds)
{
	Field = Race;
	FieldIndex = Index;
	HoldSteps = FMath::RoundToInt64(HoldSeconds * StepsPerSecond);
	Shared.HeldFor = HoldSeconds;
}

void ADHCar::SetTemper(double Pace, double Lane)
{
	Racer.pace = Pace;
	Racer.favourite_lane = Lane;
}

void ADHCar::Paint(const FLinearColor& Color)
{
	Color_ = Color;
	bPainted = true;
}

dh::port::SprayCar ADHCar::Trace() const
{
	FScopeLock Hold(&Lock);
	return SharedTrace;
}

void ADHCar::AddGrime(const dh::port::Grime& More, bool bSnow)
{
	Grime.low = FMath::Min(Grime.low + More.low, 1.0);
	Grime.front = FMath::Min(Grime.front + More.front, 1.0);
	if (FMath::Abs(Grime.low - GrimeShown.low) + FMath::Abs(Grime.front - GrimeShown.front) < 0.004)
	{
		return;
	}
	GrimeShown = Grime;
	const FLinearColor Dirt(float(Grime.low), float(Grime.front), 0.0f, bSnow ? 1.0f : 0.0f);
	Body->Dirty(Dirt);
	for (UStaticMeshComponent* Wheel : Wheels)
	{
		for (int32 Slot = 0; Slot < Wheel->GetNumMaterials(); ++Slot)
		{
			Wheel->CreateDynamicMaterialInstance(Slot)->SetVectorParameterValue(TEXT("Dirt"), Dirt);
		}
	}
}

void ADHCar::DispatchPhysicsCollisionHit(const FRigidBodyCollisionInfo& MyInfo, const FRigidBodyCollisionInfo& OtherInfo, const FCollisionImpactData& Impact)
{
	Super::DispatchPhysicsCollisionHit(MyInfo, OtherInfo, Impact);
	if (Impact.ContactInfos.IsEmpty())
	{
		return;
	}
	FVector At = FVector::ZeroVector;
	FVector Push = FVector::ZeroVector;
	for (const FRigidBodyContactInfo& Contact : Impact.ContactInfos)
	{
		At += Contact.ContactPosition / Impact.ContactInfos.Num();
		Push += Contact.ContactNormal;
	}
	Body->Touch(uint64(uintptr_t(OtherInfo.Component.Get())), At, Push.GetSafeNormal(), Impact.TotalNormalImpulse.Size() * 0.01);
}

void ADHCar::PutBack()
{
	if (!Body->State().alive())
	{
		Body->Repair();
	}
	bWantsReset = true;
}

void ADHCar::Knock(bool bNose, double Impulse)
{
	const FTransform At = Lower->GetComponentTransform();
	const double Side = bNose ? 1.0 : -1.0;
	Body->Touch(uint64(bNose ? 1 : 2), At.TransformPositionNoScale(FVector(270.0 * Side, 20.0, 0.0)), At.TransformVectorNoScale(FVector(-Side, 0.0, 0.0)), Impulse);
}

void ADHCar::Wear(float DeltaSeconds, const dh::port::SprayCar& Now, dh::port::Spray& Spray)
{
	Body->Step(DeltaSeconds, Now, &Spray);
	FScopeLock Hold(&Lock);
	const dh::port::Wreck& State = Body->State();
	Handling = State.handling();
	bAlive = State.alive();
	Shared.Engine = State.health(dh::damage::kEngine) / dh::damage::kFullHealth;
	SharedTrace.burning = bAlive ? FMath::Clamp(1.0 - Shared.Engine / 0.6, 0.0, 1.0) : 1.0;
	SharedTrace.boiling = bAlive && State.health(dh::damage::kRadiator) <= 0.0;
}

void ADHCar::BeginPlay()
{
	Super::BeginPlay();
	Body->Build(Spec, Style_, uint32(Style_ * 101 + FieldIndex * 13 + 7));
	if (bPainted)
	{
		Body->Paint(Color_);
	}
	BodyMaterial = NewObject<UPhysicalMaterial>(this);
	BodyMaterial->Friction = float(dh::port::kBodyFriction);
	BodyMaterial->StaticFriction = float(dh::port::kBodyFriction);
	BodyMaterial->Restitution = float(dh::port::kBodyBounce);
	BodyMaterial->bOverrideFrictionCombineMode = true;
	BodyMaterial->FrictionCombineMode = EFrictionCombineMode::Min;
	BodyMaterial->bOverrideRestitutionCombineMode = true;
	BodyMaterial->RestitutionCombineMode = EFrictionCombineMode::Max;
	Lower->SetPhysMaterialOverride(BodyMaterial);
	Cabin->SetPhysMaterialOverride(BodyMaterial);

	Lower->SetNotifyRigidBodyCollision(true);
	Cabin->SetNotifyRigidBodyCollision(true);
	Lower->BodyInstance.SleepFamily = ESleepFamily::Custom;
	Lower->BodyInstance.CustomSleepThresholdMultiplier = 0.0f;
	Lower->SetSimulatePhysics(true);
	Lower->SetUseCCD(true);
	// Air and rolling drag are in the simulation already.
	Lower->SetLinearDamping(0.0f);
	Lower->SetAngularDamping(0.0f);
	Lower->SetPhysicsMaxAngularVelocityInRadians(50.0f);
	Lower->BodyInstance.SetInertiaConditioningEnabled(false);
	SetMassProperties();
	Heading = GetActorForwardVector();
	Handle = Lower->BodyInstance.GetBodyInstanceAsyncPhysicsTickHandle();
	PlaceWheels();
}

void ADHCar::SetMassProperties()
{
	Lower->SetMassOverrideInKg(NAME_None, Spec.mass, true);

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

	FPhysicsCommand::ExecuteWrite(Lower->BodyInstance.GetPhysicsActorHandle(), [&](const FPhysicsActorHandle& Actor) {
		FPhysicsInterface::SetMass_AssumesLocked(Actor, float(Spec.mass));
		FPhysicsInterface::SetComLocalPose_AssumesLocked(Actor, Center);
		FPhysicsInterface::SetMassSpaceInertiaTensor_AssumesLocked(Actor, Inertia * 10000.0);
	});
}

/** Physics thread: stands the car on its wheels where there's room. */
void ADHCar::PutBackOnTrack(const dh::port::TrackCoords& At)
{
	dh::port::Pose Pose = Oval.pose_at(At.along, dh::port::clearest_lane(Oval, At.along, Others));
	Pose.origin += Pose.up * RideHeight;
	const FTransform To = DHConvert::Transform(Pose);
	Handle->SetX(To.GetLocation());
	Handle->SetR(To.GetRotation());
	Handle->SetV(FVector::ZeroVector);
	Handle->SetW(FVector::ZeroVector);
	Chassis.reset();
	Aids = {};
	Foot = {};
	Racer.was_reset();
}

void ADHCar::AsyncPhysicsTickActor(float DeltaTime, float SimTime)
{
	if (!Handle.IsValid())
	{
		return;
	}
	const FVector Location = Handle->X();
	const FQuat Turn = Handle->R();
	dh::port::BodyState State;
	State.pose = DHConvert::Pose(Location, Turn);
	State.center_of_mass = DHConvert::Position(Location + Turn.RotateVector(Handle->CenterOfMass()));
	State.linear_velocity = DHConvert::Position(FVector(Handle->V()));
	State.angular_velocity = DHConvert::Spin(FVector(Handle->W()));

	if (Field)
	{
		FScopeLock Hold(&Field->Lock);
		Others = Field->Cars;
		Field->Cars[FieldIndex] = {State.pose, State.linear_velocity};
		Others.erase(Others.begin() + FieldIndex);
	}
	const dh::port::TrackCoords At = Oval.coords(State.pose.origin);
	bool bRuns;
	{
		FScopeLock Hold(&Lock);
		Chassis.sim().set_modifiers(Handling);
		bRuns = bAlive;
	}
	if (bWantsReset.exchange(false) || (Who == EDHDriver::Racer && bRuns && Racer.stuck()))
	{
		PutBackOnTrack(At);
		FScopeLock Hold(&Lock);
		++Shared.Resets;
		return;
	}

	// The oval is known exactly, so no need to ask Unreal what's under a wheel
	// until there's something else to stand on.
	std::array<dh::port::WheelHit, dh::vehicle::kWheelCount> Hits;
	for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
	{
		const Vec3 Mount = State.pose.to_world(Chassis.mount(i));
		const dh::port::GroundPlane Plane = dh::port::ground_under(Oval, Mount);
		Hits[i] = Chassis.land(i, State.pose, Plane.point, Plane.normal);
		Hits[i].ground = Ground.sample(Mount.x, Mount.z);
	}
	const dh::port::ChassisForces Push = Chassis.step(DeltaTime, State, Hits);
	Vec3 Force = Push.drag;
	Vec3 Torque;
	for (const dh::port::WheelForce& Wheel : Push.wheels)
	{
		if (Wheel.active)
		{
			Force += Wheel.force;
			Torque += (Wheel.point - State.center_of_mass).cross(Wheel.force);
		}
	}
	Handle->AddForce(DHConvert::Force(Force));
	Handle->AddTorque(DHConvert::Torque(Torque));

	const bool bHeld = HoldSteps > 0;
	if (bHeld)
	{
		--HoldSteps;
	}
	Clock.update(At.along, Oval.lap_length(), bHeld ? 0.0 : DeltaTime);

	dh::vehicle::DriverInput Raw;
	{
		FScopeLock Hold(&Lock);
		Raw = Controls;
		Shared.Speed = Chassis.ground_speed();
		Shared.Rpm = Chassis.sim().telemetry().engine_rpm;
		Shared.Gear = Chassis.sim().telemetry().gear;
		Shared.Laps = Clock.laps();
		Shared.LastLap = Clock.last_lap();
		Shared.CurrentLap = Clock.current();
		Shared.Progress = Clock.progress(Oval.lap_length());
		Shared.HeldFor = HoldSteps / StepsPerSecond;
		Shared.Lateral = At.lateral;
		Shared.Sideways = Chassis.ground_speed() > 5.0
			? FMath::RadiansToDegrees(FMath::Atan2(State.linear_velocity.dot(State.pose.right), Chassis.ground_speed())) : 0.0;
		Shared.Lean = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(State.pose.right.y, -1.0, 1.0)));
		++Shared.Steps;
		SharedTrace.pose = State.pose;
		SharedTrace.velocity = State.linear_velocity;
		SharedTrace.speed = Chassis.ground_speed();
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			const dh::vehicle::WheelOutput& Wheel = Chassis.sim().wheels()[i];
			SharedTrace.wheels[i] = {Hits[i].hit, Hits[i].point, Hits[i].ground.surface, Wheel.slip_ratio, Wheel.slip_angle};
		}
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			const Vec3 Up{0.0, 1.0, 0.0};
			const double Steer = -Chassis.sim().wheels()[i].steer_angle;
			dh::port::Pose Wheel;
			Wheel.origin = Chassis.wheel_center(i);
			Wheel.right = Wheel.right.rotated(Up, Steer);
			Wheel.back = Wheel.back.rotated(Up, Steer).rotated(Wheel.right, Chassis.spin_angle(i));
			Wheel.up = Wheel.up.rotated(Wheel.right, Chassis.spin_angle(i));
			WheelPoses[i] = DHConvert::Transform(Wheel);
		}
	}
	if (bHeld)
	{
		Raw = {};
		Raw.handbrake = true;
	}
	else if (Who == EDHDriver::TestDriver)
	{
		Raw = Driver.update(Oval, Chassis, State);
	}
	else if (Who == EDHDriver::Racer)
	{
		Raw = Racer.update(Oval, Chassis, State, Others, DeltaTime);
	}
	if (bRunAmok && !bHeld)
	{
		Raw = {};
		Raw.throttle = 1.0;
	}
	if (!bRuns)
	{
		Raw = {};  // rolls to a stop
		Raw.brake = Chassis.ground_speed() > 0.5 ? 0.15 : 0.0;
	}
	Driven += DeltaTime;
	if (bShowOff && !bHeld)
	{
		const double Beat = FMath::Fmod(Driven, 3.0);
		Raw.handbrake = Beat > 1.2 && Beat < 2.3;
	}
	Raw.throttle = Foot.update(Raw.throttle, Chassis, DeltaTime);
	Chassis.set_input(Aids.update(Chassis, State, Raw, DeltaTime));
}

FDHCarStatus ADHCar::Status() const
{
	FScopeLock Hold(&Lock);
	return Shared;
}

void ADHCar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PlaceWheels();
	if (GetController())
	{
		ReadControls();
		MoveCamera(DeltaSeconds);
	}
}

void ADHCar::ReadControls()
{
	const APlayerController* Player = Cast<APlayerController>(GetController());
	if (!Player)
	{
		return;
	}
	const auto Key = [Player](const FKey& A, const FKey& B) { return Player->IsInputKeyDown(A) || Player->IsInputKeyDown(B) ? 1.0 : 0.0; };
	const double Stick = Player->GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
	dh::vehicle::DriverInput Now;
	Now.throttle = FMath::Max(Key(EKeys::W, EKeys::Up), double(Player->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis)));
	Now.brake = FMath::Max(Key(EKeys::S, EKeys::Down), double(Player->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis)));
	Now.steer = FMath::Clamp(Key(EKeys::D, EKeys::Right) - Key(EKeys::A, EKeys::Left) + (FMath::Abs(Stick) > 0.15 ? Stick : 0.0), -1.0, 1.0);
	Now.handbrake = Key(EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom) > 0.5;
	const bool bResetKey = Key(EKeys::R, EKeys::Gamepad_FaceButton_Top) > 0.5;
	if (bResetKey && !bResetKeyDown)
	{
		PutBack();
	}
	bResetKeyDown = bResetKey;
	FScopeLock Hold(&Lock);
	Controls = Now;
}

void ADHCar::PlaceWheels()
{
	FTransform Now[dh::vehicle::kWheelCount];
	{
		FScopeLock Hold(&Lock);
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			Now[i] = WheelPoses[i];
		}
	}
	for (int32 i = 0; i < Wheels.Num(); ++i)
	{
		// Left ones are first and third; such a wheel is made for the right.
		const bool bTurned = bWheelsFaceOut && i % 2 == 0;
		Wheels[i]->SetRelativeLocationAndRotation(Now[i].GetLocation(), Now[i].GetRotation() * (bTurned ? MeshTurn.Inverse() : MeshTurn));
	}
}

void ADHCar::MoveCamera(float DeltaSeconds)
{
	const FVector Here = GetActorLocation();
	const FVector Ahead = GetActorForwardVector().GetSafeNormal2D();
	const FVector Velocity = Lower->GetPhysicsLinearVelocity() * FVector(0.01, 0.01, 0.0);
	if (bSideCamera)
	{
		const FVector At = Here + (Ahead * 4.2 + FVector::CrossProduct(FVector::UpVector, Ahead) * (bRunAmok ? -3.6 : 3.6) + FVector::UpVector * 0.9) * 100.0;
		Camera->SetWorldLocationAndRotation(At, (Here - At).Rotation());
		Camera->SetFieldOfView(60.0f);
		return;
	}
	FVector Desired = Ahead;
	if (Velocity.Size() > 3.0 && (Velocity | Ahead) > 0.0)
	{
		Desired = FMath::Lerp(Ahead, Velocity.GetSafeNormal(), 0.5).GetSafeNormal();
	}
	const double Blend = 1.0 - FMath::Exp(-CameraSharpness * DeltaSeconds);
	Heading = (Heading | Desired) > -0.99 ? FMath::Lerp(Heading, Desired, Blend).GetSafeNormal() : Desired;
	const FVector Goal = Here + (Heading * -CameraDistance + FVector::UpVector * CameraHeight) * 100.0;
	const FVector From = Camera->GetComponentLocation();
	const FVector At = FVector::Dist(From, Goal) < 3000.0 ? FMath::Lerp(From, Goal, Blend) : Goal;
	const FVector Look = Here + (Heading * CameraAhead + FVector::UpVector * 0.8) * 100.0;
	Camera->SetWorldLocationAndRotation(At, (Look - At).Rotation());
	// Unreal's field of view is side to side, on a 16:9 screen.
	const double Upright = FMath::DegreesToRadians(CameraFov + Velocity.Size() * CameraFovPerSpeed);
	Camera->SetFieldOfView(FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(Upright * 0.5) * 16.0 / 9.0)));
}
