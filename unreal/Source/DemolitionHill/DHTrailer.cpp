// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHTrailer.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"

#include "DHBody.h"
#include "DHCar.h"
#include "DHConvert.h"
#include "DHCrashes.h"
#include "DHTrack.h"

using dh::port::Vec3;
namespace trailer = dh::port::trailer;

namespace
{
	constexpr double WheelMeshRadius = 0.38;  // m, the truck's
	constexpr double DropOnReset = 0.15;      // m
	// Never so filthy that nobody can tell the deck from the track.
	constexpr double MostLow = 0.45;
	constexpr double MostFront = 0.3;
	FQuat RampTurn(double Raise) { return FQuat(FVector::RightVector, -(trailer::kWedgeTip - Raise)); }
	constexpr int32 BoardCount = 3;
	constexpr int32 PostCount = 2;
	const Vec3 Hinge{0.0, trailer::kDeckTop, trailer::kDeckLength * 0.5};
}

ADHTrailer::ADHTrailer()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	bAsyncPhysicsTickEnabled = true;

	const auto Box = [this](const TCHAR* Name, const dh::port::ColliderBox& Shape) {
		UBoxComponent* Component = CreateDefaultSubobject<UBoxComponent>(Name);
		DHBody::Shape(Component, Shape);
		Component->SetCollisionProfileName(TEXT("PhysicsActor"));
		Component->SetRelativeLocation(DHConvert::Position(Shape.center));
		return Component;
	};
	Deck = Box(TEXT("Deck"), trailer::kDeckBox);
	RootComponent = Deck;
	Tongue = Box(TEXT("Tongue"), trailer::kTongueBox);
	Tongue->SetupAttachment(Deck);
	Headboard = Box(TEXT("Headboard"), trailer::kHeadboardBox);
	Headboard->SetupAttachment(Deck);
	RampWedge = Box(TEXT("RampWedge"), trailer::kWedgeBox);
	RampWedge->SetupAttachment(Deck);
	RampWedge->SetRelativeRotation(RampTurn(0.0));
	// The real one gives way to the ground.
	RampWedge->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);
	RampWedge->SetCollisionResponseToChannel(FDHCrashes::Wall, ECR_Ignore);

	const auto Part = [this](const TCHAR* Name) {
		UStaticMeshComponent* Component = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Component->SetupAttachment(Deck);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetRelativeRotation(DHBody::MeshTurn);
		return Component;
	};
	Bed = Part(TEXT("Bed"));
	Ramp = Part(TEXT("Ramp"));
	for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
	{
		Wheels.Add(Part(*FString::Printf(TEXT("Wheel%d"), i)));
	}
	for (int32 i = 0; i < BoardCount + PostCount; ++i)
	{
		Boards.Add(Part(*FString::Printf(TEXT("Board%d"), i)));
	}
	Hitch = CreateDefaultSubobject<UPhysicsConstraintComponent>(TEXT("Hitch"));
	Hitch->SetupAttachment(Deck);
	Hitch->SetRelativeLocation(DHConvert::Position(trailer::kHitch));
}

void ADHTrailer::Setup(const ADHTrack* Track, const TSharedRef<FDHField>& Race, const TSharedRef<FDHCrashes>& Among)
{
	Oval = Track->Shape();
	Ground = Oval.ground();
	Earth = Track->Ruts();
	Field = Race;
	Crashes = Among;
	const dh::port::CarSetup Spec = dh::port::trailer_setup();
	CrashIndex = Crashes->Add(this, Spec);
	Chassis = dh::port::Chassis(Spec.params);
	Chassis.mount_height = Spec.mount_height;
	Chassis.axle_offset = Spec.axle_offset;
	Bed->SetStaticMesh(DHBody::Mesh(TEXT("Trailer")));
	Ramp->SetStaticMesh(DHBody::Mesh(TEXT("Trailer_Ramp")));
	for (UStaticMeshComponent* Part : {Bed.Get(), Ramp.Get()})
	{
		const TArray<FName> Slots = Part->GetMaterialSlotNames();
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			if (Slots[i].ToString().StartsWith(TEXT("TrailerLamp")))
			{
				Lamps.Add(Part->CreateDynamicMaterialInstance(i));
			}
		}
	}
	// The headboard: planks on steel posts.
	const Vec3 Foot{0.0, trailer::kDeckTop, trailer::kHeadboardBox.center.z};
	const Vec3 Size = trailer::kHeadboardBox.size;
	for (int32 i = 0; i < Boards.Num(); ++i)
	{
		const bool bPost = i >= BoardCount;
		const double High = Size.y / BoardCount;
		const Vec3 At = bPost ? Foot + Vec3{(i - BoardCount - 0.5) * (Size.x - 0.3), Size.y * 0.5, -0.03} : Foot + Vec3{0.0, (i + 0.5) * High, 0.03};
		const Vec3 Wide = bPost ? Vec3{0.08, Size.y + 0.05, 0.06} : Vec3{Size.x, High - 0.05, 0.05};
		Boards[i]->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Boards[i]->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, bPost ? TEXT("/Game/Art/Materials/M_TrailerFrame.M_TrailerFrame") : TEXT("/Game/Art/Materials/M_TrailerWood.M_TrailerWood")));
		Boards[i]->SetRelativeTransform(FTransform(FQuat::Identity, DHConvert::Position(At), FVector(Wide.z, Wide.x, Wide.y)));
	}
	for (UStaticMeshComponent* Wheel : Wheels)
	{
		Wheel->SetStaticMesh(DHBody::Mesh(TEXT("Truck_Wheel")));
		Wheel->SetRelativeScale3D(FVector(Spec.params.wheel_radius / WheelMeshRadius));
	}
}

void ADHTrailer::BeginPlay()
{
	Super::BeginPlay();
	DHBody::Start(this, {Deck, Tongue, Headboard, RampWedge}, dh::port::trailer_setup());
	Handle = Deck->BodyInstance.GetBodyInstanceAsyncPhysicsTickHandle();
}

void ADHTrailer::Couple(ADHCar* To)
{
	Truck = To;
	Hitch->SetDisableCollision(true);
	const ELinearConstraintMotion Pulls = Field->bGuest ? LCM_Free : LCM_Locked;
	Hitch->SetLinearXLimit(Pulls, 0.0f);
	Hitch->SetLinearYLimit(Pulls, 0.0f);
	Hitch->SetLinearZLimit(Pulls, 0.0f);
	Hitch->SetAngularSwing1Limit(ACM_Free, 0.0f);
	Hitch->SetAngularSwing2Limit(ACM_Free, 0.0f);
	Hitch->SetAngularTwistLimit(ACM_Free, 0.0f);
	Hitch->SetConstrainedComponents(CastChecked<UPrimitiveComponent>(To->GetRootComponent()), NAME_None, Deck, NAME_None);
}

dh::port::TrailerState ADHTrailer::Now()
{
	return {DHBody::Read(Handle), Raise};
}

void ADHTrailer::Push(const Vec3& Force, const Vec3& At)
{
	DHBody::Push(Handle, DHBody::Read(Handle), Force, At);
}

/** Everyone to the grid, and the rig a little ahead of the line. */
void ADHTrailer::StartRound()
{
	const dh::port::RigPoses At = dh::port::rig_poses(Oval, dh::port::kTruckStart, 0.0, DropOnReset * 0.3);
	Raise = dh::port::ramp_raise_wanted(Oval, At.trailer);
	Chassis.reset();
	DHBody::Place(Handle, At.trailer);
	Truck->Place(At.truck, true);
	const std::vector<dh::port::SeenCar> Cars = Field->LineUp(Oval);
	dh::port::RigState Rig;
	Rig.truck.pose = At.truck;
	Rig.trailer.body.pose = At.trailer;
	FScopeLock Hold(&Field->Lock);
	Field->Cars = Cars;
	Field->Round.start(Oval, Rig, Cars);
	Field->Rounds++;
}

/** The rig folded up or got stuck: straight again where it is, whoever's on it with it. */
void ADHTrailer::Straighten(const dh::port::RigState& Rig)
{
	const dh::port::RigPoses At = dh::port::rig_poses(Oval, Oval.coords(Rig.truck.pose.origin).along, 0.0, DropOnReset);
	std::vector<dh::port::SeenCar> Cars;
	{
		FScopeLock Hold(&Field->Lock);
		Cars = Field->Cars;
	}
	const dh::port::Pose& From = Rig.trailer.body.pose;
	for (std::size_t i = 0; i < Cars.size(); ++i)
	{
		if (Cars[i].aboard)
		{
			const dh::port::Pose& Was = Cars[i].pose;
			dh::port::Pose To;
			To.origin = At.trailer.to_world(From.to_local(Was.origin));
			To.right = At.trailer.turn(From.to_local_direction(Was.right));
			To.up = At.trailer.turn(From.to_local_direction(Was.up));
			To.back = At.trailer.turn(From.to_local_direction(Was.back));
			Field->Actors[int32(i)]->Place(To);
		}
	}
	Raise = dh::port::ramp_raise_wanted(Oval, At.trailer);
	Chassis.reset();
	DHBody::Place(Handle, At.trailer);
	Truck->Place(At.truck);
	++RigResets;
}

void ADHTrailer::AsyncPhysicsTickActor(float DeltaTime, float SimTime)
{
	if (!Handle.IsValid() || !Truck || !Truck->CanRead())
	{
		return;
	}
	Field->Begin(SimTime);
	Crashes->Begin(SimTime, DeltaTime);
	if (Field->bNewRound.exchange(false))
	{
		StartRound();
		return;
	}
	dh::port::RigState Rig;
	Rig.truck = Truck->Read();
	Rig.truck_speed = Truck->GroundSpeed();
	Rig.trailer = Now();
	dh::port::BodyNow Told;
	const bool bFollows = Field->Follows(Field->TruckBody() + 1, Told);
	if (bFollows)
	{
		Rig.trailer.body = Told.state;
		DHBody::Put(Handle, Told.state);
	}
	else if (!Field->bGuest)
	{
		Field->Report(Field->TruckBody() + 1, Rig.trailer.body, {}, false, 0);
		if (Truck->WantsRigReset())
		{
			Straighten(Rig);
			return;
		}
	}
	const dh::port::BodyState& State = Rig.trailer.body;
	Gap = FMath::Max(Gap.load(), (Rig.truck.pose.to_world(dh::port::kTruckHitch) - State.pose.to_world(trailer::kHitch)).length());

	std::array<dh::port::WheelHit, dh::vehicle::kWheelCount> Hits;
	for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
	{
		FScopeLock Hold(&Earth->Lock);
		Hits[i] = dh::port::land_on(Oval, Ground, Earth->Map, Chassis, i, State.pose, Feels[i], 1.0 / dh::port::kTicksPerSecond);
	}
	const dh::port::ChassisForces Forces = Chassis.step(DeltaTime, State, Hits);
	if (!Field->bGuest)
	{
		FScopeLock Hold(&Earth->Lock);
		dh::port::press_in(Earth->Map, Chassis, State, Hits, DeltaTime);
	}
	if (!bFollows)
	{
		DHBody::Push(Handle, State, Forces);
		const dh::port::CrashBody& Crash = Crashes->Body(CrashIndex);
		DHBody::PushAll(Handle, Crash.force, Crash.torque);
	}
	Raise = dh::port::move_ramp(Raise, dh::port::ramp_raise_wanted(Oval, State.pose), DeltaTime);
	if (!Field->bGuest)
	{
		FScopeLock Hold(&Field->Lock);
		Field->Round.update(Oval, Rig, Field->Cars);
	}

	FScopeLock Hold(&Lock);
	SharedRaise = Raise;
	SharedTrace.pose = State.pose;
	SharedTrace.velocity = State.linear_velocity;
	SharedTrace.speed = Chassis.ground_speed();
	for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
	{
		const dh::vehicle::WheelOutput& Wheel = Chassis.sim().wheels()[i];
		SharedTrace.wheels[i] = {Hits[i].hit, Hits[i].point, Hits[i].ground.surface, Wheel.slip_ratio, Wheel.slip_angle, Ground.water(Hits[i].point.x, Hits[i].point.z)};
		WheelPoses[i] = DHBody::Wheel(Chassis, i, true);
	}
}

void ADHTrailer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Its lamps are on the truck's wires.
	if (const float Now = Truck ? Truck->Behind() : 0.0f; Now != Glow)
	{
		Glow = Now;
		for (UMaterialInstanceDynamic* Lamp : Lamps)
		{
			Lamp->SetVectorParameterValue(TEXT("Burn"), FLinearColor(Now, Now, Now, Now));
		}
	}
	FScopeLock Hold(&Lock);
	for (int32 i = 0; i < Wheels.Num(); ++i)
	{
		Wheels[i]->SetRelativeLocationAndRotation(WheelPoses[i].GetLocation(), WheelPoses[i].GetRotation());
	}
	Ramp->SetRelativeLocationAndRotation(DHConvert::Position(Hinge), RampTurn(SharedRaise) * DHBody::MeshTurn);
}

dh::port::SprayCar ADHTrailer::Trace() const
{
	FScopeLock Hold(&Lock);
	return SharedTrace;
}

void ADHTrailer::AddGrime(const dh::port::Grime& More, bool bSnow)
{
	Grime.low = FMath::Min(Grime.low + More.low, MostLow);
	Grime.front = FMath::Min(Grime.front + More.front, MostFront);
	if (FMath::Abs(Grime.low - GrimeShown.low) + FMath::Abs(Grime.front - GrimeShown.front) < 0.01)
	{
		return;
	}
	GrimeShown = Grime;
	const FLinearColor Dirt(float(Grime.low), float(Grime.front), 0.0f, bSnow ? 1.0f : 0.0f);
	DHBody::Dirty(Bed, Dirt);
	DHBody::Dirty(Ramp, Dirt);
	for (UStaticMeshComponent* Board : Boards)
	{
		DHBody::Dirty(Board, Dirt);
	}
	for (UStaticMeshComponent* Wheel : Wheels)
	{
		DHBody::Dirty(Wheel, Dirt);
	}
}
