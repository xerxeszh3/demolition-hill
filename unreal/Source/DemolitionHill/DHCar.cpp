// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHCar.h"

#include <algorithm>
#include <limits>

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

#include "DHBody.h"
#include "DHBodywork.h"
#include "DHContacts.h"
#include "DHConvert.h"
#include "DHControls.h"
#include "DHCrashes.h"
#include "DHDriver.h"
#include "DHSettings.h"
#include "DHTrack.h"
#include "DHTrailer.h"

using dh::port::Vec3;

namespace
{
	// The chase camera of the Godot game (metres).
	constexpr double CameraDistance = 7.5;
	constexpr double CameraHeight = 2.4;
	constexpr double CameraAhead = 4.0;
	constexpr double CameraSharpness = 6.0;
	constexpr double CameraFov = 70.0;  // up and down, as Godot has it
	constexpr double CameraFovPerSpeed = 0.4;
	// And the driver's eyes.
	constexpr double InsideFov = 62.0;
	constexpr double InsideFovPerSpeed = 0.15;
	constexpr double InsideDown = -3.0;        // degrees
	constexpr double FurthestRound = 150.0;    // degrees that a head and its shoulders turn
	constexpr double LooksQuickly = 14.0;      // 1/s
	constexpr float CabinDark = 0.8f;          // stops; it would have the meter bleach what's outside
	constexpr double LeansOver = 1.15;         // of the way to the middle of the car, to look back
	constexpr double SwayShare = 0.5;          // of what the head does; all of it would make one sick

	// The gamepad. Every tyre's skid counts, and so does what's under it.
	constexpr double Limiter = 0.985;  // of the most revs there are

	double Roughness(int32 On)
	{
		switch (static_cast<dh::vehicle::Surface>(On))
		{
			case dh::vehicle::Surface::Asphalt:
			case dh::vehicle::Surface::Concrete: return 0.15;
			case dh::vehicle::Surface::Snow: return 0.5;
			case dh::vehicle::Surface::Ice: return 0.2;
			default: return 1.0;
		}
	}

	// The headlights.
	constexpr float BeamLux = 210.0f;  // of your own, where it's brightest
	constexpr float BeamReach = 6500.0f;
	constexpr float OtherCandelas = 260.0f;  // so that you can tell yours, and a pack doesn't bleach the track
	constexpr float BeamAngle = 32.0f;  // degrees from its middle to its edge; BEAM in import_art.py knows this
	constexpr double BeamDip = -4.0;    // and this
	constexpr double BeamOut = 2.5;
	constexpr double LensGlow = 9.0;
	constexpr double TailGlow = 4.0, BrakeGlow = 45.0;
	constexpr float TailCandelas = 1.2f, BrakeCandelas = 14.0f, RedReach = 450.0f;
	constexpr float BrakesLinger = 0.12f;  // s

	using dh::port::kRideHeight;  // what Taller() is about

	constexpr double Teleported = 25.0;  // m/s from one frame to the next: that wasn't driving
	constexpr double WheelsRound = 0.35;  // rad of the front wheels that a driver turns the head for
}

dh::port::Pose FDHField::Start(const dh::port::OvalTrack& Oval, int32 Index) const
{
	const int32 Count = Actors.Num();
	const int32 Slot = Index < Humans ? Count - 1 - Index : Index - Humans;
	if (bDerby)
	{
		return dh::port::derby_slot(Oval, Slot, Count);
	}
	const dh::port::TrackCoords At = Trailer ? dh::port::hill_slot(Oval, Slot, Count) : dh::port::grid_slot(Oval, Slot, Count);
	dh::port::Pose Pose = Oval.pose_at(At.along, At.lateral);
	Pose.origin += Pose.up * kRideHeight;
	return Pose;
}

std::vector<dh::port::SeenCar> FDHField::LineUp(const dh::port::OvalTrack& Oval)
{
	std::vector<dh::port::SeenCar> All(Actors.Num());
	for (int32 i = 0; i < Actors.Num(); ++i)
	{
		All[i].pose = Start(Oval, i);
		All[i].id = i;
		Actors[i]->Place(All[i].pose, true);
	}
	Go = bWaiting ? Never : Tick + FMath::RoundToInt64(Countdown * StepsPerSecond);
	return All;
}

void FDHField::StartRace(const dh::port::OvalTrack& Oval)
{
	const std::vector<dh::port::SeenCar> All = LineUp(Oval);
	FScopeLock Hold(&Lock);
	Cars = All;
	Race.start(Actors.Num(), Laps, Oval.lap_length());
	if (Arcade.on())
	{
		Arcade.restart();
	}
	Derby.start(Actors.Num());
	++Rounds;
}

ADHCar::ADHCar()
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
	Lower = Box(TEXT("Lower"), dh::port::kLowerBox);
	RootComponent = Lower;
	Cabin = Box(TEXT("Cabin"), dh::port::kCabinBox);
	Cabin->SetupAttachment(Lower);
	Core = Box(TEXT("Core"), dh::port::kCoreBox);
	Core->SetupAttachment(Lower);
	CoreCabin = Box(TEXT("CoreCabin"), dh::port::kCoreCabinBox);
	CoreCabin->SetupAttachment(Lower);

	const auto Part = [this](const FString& Name) {
		UStaticMeshComponent* Component = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
		Component->SetupAttachment(Lower);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetRelativeRotation(DHBody::MeshTurn);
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
	Style_ = Style;
	dh::port::CarSetup What = dh::port::car_setup(static_cast<dh::port::BodyStyle>(Style));
	dh::port::bolt_on(What, Bolted);
	Setup(Track, What, Driving);
}

void ADHCar::SetupTruck(const ADHTrack* Track)
{
	const dh::port::CarSetup Truck = dh::port::truck_setup(Track->Shape().paving);
	Setup(Track, Truck, EDHDriver::Truck);
	Paint(FLinearColor(0.72f, 0.70f, 0.64f));
}

void ADHCar::Setup(const ADHTrack* Track, const dh::port::CarSetup& What, EDHDriver Driving)
{
	Oval = Track->Shape();
	Ground = Oval.ground();
	Earth = Track->Ruts();
	Spec = What;
	if (bArcade)
	{
		dh::port::make_arcade(Spec);
	}
	Chassis = dh::port::Chassis(Spec.params);
	{
		FScopeLock Hold(&Lock);
		Shared.Redline = Spec.params.engine.redline_rpm;
	}
	Chassis.backs_up_aboard = Driving == EDHDriver::Player || Driving == EDHDriver::Remote;
	Chassis.mount_height = Spec.mount_height;
	Chassis.axle_offset = Spec.axle_offset;
	Who = Driving;
	Title = UTF8_TO_TCHAR(Spec.name);
	DHBody::Shape(Lower, Spec.lower);
	DHBody::Shape(Cabin, Spec.cabin);
	if (!Spec.indestructible)
	{
		DHBody::Shape(Core, dh::port::core_of(Spec));
		DHBody::Shape(CoreCabin, dh::port::core_cabin_of(Spec));
		CoreCabin->SetRelativeLocation(DHConvert::Position(Spec.cabin.center));
	}
	Cabin->SetRelativeLocation(DHConvert::Position(Spec.cabin.center));
	for (UBoxComponent* Box : {Core.Get(), CoreCabin.Get()})
	{
		// The ground meets the whole car, everybody else its core.
		Box->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);
		if (Spec.indestructible)
		{
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
	for (UBoxComponent* Box : {Lower.Get(), Cabin.Get()})
	{
		if (!Spec.indestructible)
		{
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		}
	}
	// Some cars come with wheels of their own.
	UStaticMesh* Round = DHBody::WheelMesh(Spec, bWheelsFaceOut);
	for (UStaticMeshComponent* Wheel : Wheels)
	{
		Wheel->SetStaticMesh(Round);
		Wheel->SetRelativeScale3D(DHBody::WheelSize(Spec));
	}
}

void ADHCar::Join(const TSharedRef<FDHField>& Race, int32 Index)
{
	Field = Race;
	FieldIndex = Index;
	BodyIndex = Index == INDEX_NONE ? Race->TruckBody() : Index;
	Rammer = dh::port::DerbyDriver(Race->Seed * 7919u + uint32(Index + 1) * 104729u);
	Rammer.humans = Race->Humans;
	Shared.HeldFor = FDHField::Countdown;
	Shared.bWaiting = Race->bWaiting;
}

void ADHCar::Meet(const TSharedRef<FDHCrashes>& Everybody)
{
	Crashes = Everybody;
	CrashIndex = Crashes->Add(this, Spec);
}

void ADHCar::Used(const dh::port::Wear& Was)
{
	Began = Was;
	bUsed = true;
}

void ADHCar::BeforeCrashes(dh::port::CrashBody& Crash)
{
	Crash.stands_on(Chassis);
	FScopeLock Hold(&Lock);
	if (Mended != Repairs)
	{
		Mended = Repairs;
		Crash.metal.reset();
		Crash.flat = {};
		Crash.shaken = {};
	}
	constexpr double MostCrushed = 0.9;
	const int32 Zones[] = {dh::damage::kFront, dh::damage::kRear, dh::damage::kLeft, dh::damage::kRight};
	for (int32 Face = 0; bUsed && Face < dh::port::Crumple::kFaces; ++Face)
	{
		Crash.metal.ensure_crushed(Face, (1.0 - Began.health[Zones[Face]] / dh::damage::kFullHealth) * MostCrushed);
	}
	if (Field && Field->bGuest)
	{
		// The host's crashes are the ones that count: at least as crushed as it is hurt there.
		for (int32 Face = 0; Face < dh::port::Crumple::kFaces; ++Face)
		{
			Crash.metal.ensure_crushed(Face, (1.0 - Health[Zones[Face]] / dh::damage::kFullHealth) * MostCrushed);
		}
	}
}

void ADHCar::Stand(double Along, double Lateral, double Yaw, double Speed)
{
	StandAlong = Along;
	StandLateral = Lateral;
	StandYaw = Yaw;
	StandSpeed = Speed;
	bStand = true;
}

void ADHCar::TakePush(const dh::port::BodyState& State, const Vec3& Force, const Vec3& Point)
{
	DHBody::Push(Handle, State, Force, Point);
}

void ADHCar::AfterCrashes(dh::port::CrashBody& Crash)
{
	if (!Crash.presses.empty())
	{
		FScopeLock Hold(&Lock);
		Presses.insert(Presses.end(), Crash.presses.begin(), Crash.presses.end());
		Crash.presses.clear();
	}
	const double Now = FMath::Max(Crash.shaken.front, Crash.shaken.rear);
	if (Now > MostShaken)
	{
		MostShaken = Now;
	}
	const double Pull = Crash.force.length() / Spec.mass / dh::port::kGravity;
	HardestPull = FMath::Max(HardestPull.load(), Pull);
}

void ADHCar::SetTemper(double Pace, double Lane)
{
	Racer.pace = Pace;
	Racer.favourite_lane = Lane;
	Racer.nerve = FMath::Clamp((Pace - 0.82) / 0.13, 0.0, 1.0);  // the quick ones don't wait for anybody
}

void ADHCar::SetRough(double Rough)
{
	Racer.rough = Rough;
	Hunter.rough = Rough;
	Rammer.rough = Rough;
}

void ADHCar::SetHunter(double Aggression, double Side, double Lane)
{
	Hunter.aggression = Aggression;
	Hunter.side = Side;
	Hunter.favourite_lane = Lane;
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
		DHBody::Dirty(Wheel, Dirt);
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
	Body->Touch(Crashes ? Crashes->Who(OtherInfo.Actor.Get(), OtherInfo.Component.Get()) : uint64(uintptr_t(OtherInfo.Component.Get())), At, Push.GetSafeNormal(), Impact.TotalNormalImpulse.Size() * 0.01);
}

void ADHCar::PutBack()
{
	if (Field && Field->bGuest)
	{
		++Wanted;  // the host sees to it
		return;
	}
	if (!Body->State().alive())
	{
		if (Field && Field->Trailer)
		{
			FScopeLock Hold(&Field->Lock);
			if (Field->Round.finished())
			{
				return;
			}
			bTowed = true;
		}
		else if (Field && (Field->bDerby || Field->bKeeps))
		{
			return;  // out until the next round, or for good
		}
		if (Field && Field->bKeeps)
		{
			Body->Patch();
		}
		else
		{
			Body->Repair();
		}
	}
	bWantsReset = true;
}

void ADHCar::Repair()
{
	Body->Repair();
}

void ADHCar::Tow()
{
	Body->Repair();
	bWantsReset = true;
}

void ADHCar::Struck(const Vec3& At, double Impulse)
{
	// Each is another thing to be hit by, and not the last one still leaning on it.
	Body->Touch(MAX_uint64 - 2 - ++Strikes, DHConvert::Position(At), Lower->GetComponentLocation() - DHConvert::Position(At), Impulse);
}

void ADHCar::UseItem(bool bBack)
{
	if (!Field || !Field->Arcade.on())
	{
		return;
	}
	if (Field->bGuest)
	{
		++Uses;  // the host sees to it
		bUsedBack = bBack;
		return;
	}
	FScopeLock Hold(&Field->Lock);
	if (!Field->Held())
	{
		Field->Arcade.use(FieldIndex, Field->Race, bBack);
	}
}

void ADHCar::Stop()
{
	Body->Stop();
}

void ADHCar::CountHits()
{
	const std::vector<dh::port::Impact>& Felt = Body->State().impacts();
	if (std::none_of(Felt.begin(), Felt.end(), [](const dh::port::Impact& It) { return It.impulse > dh::port::DerbyRound::kHit; }))
	{
		return;
	}
	FScopeLock Hold(&Field->Lock);
	const Vec3 Here = Field->Cars[FieldIndex].pose.origin;
	for (const dh::port::SeenCar& Other : Field->Cars)
	{
		if (Other.id != FieldIndex && Other.alive && (Other.pose.origin - Here).length() < dh::port::DerbyRound::kReach)
		{
			Field->Derby.note_hit(FieldIndex);
			return;
		}
	}
}

dh::port::Help ADHCar::HelpWanted() const
{
	// The bots' lines and speeds go by the help they've always had.
	return Who == EDHDriver::Player || Who == EDHDriver::Remote ? Helped.load() : dh::port::Help::Full;
}

void ADHCar::Steer(const dh::vehicle::DriverInput& Input, bool bNowHorn, dh::port::Help With)
{
	Helped = With;
	bHorn = bNowHorn;
	FScopeLock Hold(&Lock);
	Controls = Input;
}

dh::vehicle::DriverInput ADHCar::Steering() const
{
	FScopeLock Hold(&Lock);
	return Asked;
}

void ADHCar::TakeNews(std::vector<dh::port::KnockNews>& Into, int32 Index)
{
	for (dh::port::KnockNews& Each : News)
	{
		Each.car = Index;
		Into.push_back(Each);
	}
	News.clear();
}

void ADHCar::Knock(bool bNose, double Impulse)
{
	const FTransform At = Lower->GetComponentTransform();
	const double Side = bNose ? 1.0 : -1.0;
	Body->Touch(MAX_uint64 - (bNose ? 0 : 1), At.TransformPositionNoScale(FVector(270.0 * Side, 20.0, 0.0)), At.TransformVectorNoScale(FVector(-Side, 0.0, 0.0)), Impulse);
}

void ADHCar::Wear(float DeltaSeconds, const dh::port::SprayCar& Now, dh::port::Spray& Spray)
{
	std::vector<dh::port::Press> Felt;
	{
		FScopeLock Hold(&Lock);
		Felt.swap(Presses);
	}
	for (const dh::port::Press& Each : Felt)
	{
		const double Share = 1.0 / FMath::Max(Each.weight, 1e-9);
		Body->Crash(FDHCrashes::Who(Each), Each.point * Share, Each.push * Share, Each.impulse, Each.expected);
	}
	Body->Step(DeltaSeconds, Now, &Spray);
	FDHContacts::Kick(GetWorld(), Spec, Now.pose, Now.velocity, DeltaSeconds);
	const dh::port::Wreck& State = Body->State();
	Knocks.insert(Knocks.end(), State.impacts().begin(), State.impacts().end());
	for (const dh::port::Impact& Impact : State.impacts())
	{
		Jolt = FMath::Max(Jolt, Impact.impulse);
	}
	if (Field && Field->bShared && !Field->bGuest)
	{
		for (const dh::port::Impact& Impact : State.impacts())
		{
			News.push_back({0, Impact, Body->Repairs(), State.all_health()});
		}
	}
	if (Field && Field->bDerby && !Field->bGuest)
	{
		CountHits();
	}
	PiecesOff += int32(State.broken_off().size());
	GlassBroken.insert(GlassBroken.end(), Body->GlassBroken().begin(), Body->GlassBroken().end());
	bDragging |= !State.dragging().empty();
	dh::port::Headlamps Lamps = dh::port::headlamps_left(State.health(dh::damage::kFront), State.alive());
	Lamps.left *= Body->Wired(0);
	Lamps.right *= Body->Wired(1);
	BrakesFor = bBrakes ? BrakesLinger : FMath::Max(BrakesFor - DeltaSeconds, 0.0f);
	Shine(Lamps, dh::port::tail_lamps_left(State.health(dh::damage::kRear), State.alive()), BrakesFor > 0.0f);
	FScopeLock Hold(&Lock);
	Handling = State.handling();
	bAlive = State.alive();
	Repairs = Body->Repairs();
	Health = State.all_health();
	Shared.Engine = State.health(dh::damage::kEngine) / dh::damage::kFullHealth;
	SharedTrace.burning = bAlive ? FMath::Clamp(1.0 - Shared.Engine / 0.6, 0.0, 1.0) : 1.0;
	SharedTrace.boiling = bAlive && State.health(dh::damage::kRadiator) <= 0.0;
}

void ADHCar::BeginPlay()
{
	Super::BeginPlay();
	Body->Build(Spec, Style_, uint32(Style_ * 101 + FieldIndex * 13 + 7), Number);
	if (bUsed)
	{
		Body->Wear(Began);
	}
	if (Field && Field->bGuest)
	{
		Body->Follow();
	}
	if (Field)
	{
		Body->SetFrailty(Field->Frailty);
	}
	if (bPainted)
	{
		Body->Paint(Color_);
	}
	Body->Decorate(Job, Number);
	AddHeadlights();
	if (FParse::Param(FCommandLine::Get(), TEXT("smashed")))
	{
		Body->Smash();
	}
	{
		FScopeLock Hold(&Lock);
		Repairs = Body->Repairs();
		Mended = Repairs;
		Health = Body->State().all_health();
	}
	DHBody::Start(this, Spec.indestructible ? TArray<UBoxComponent*>{Lower, Cabin} : TArray<UBoxComponent*>{Lower, Cabin, Core, CoreCabin}, Spec);
	Heading = GetActorForwardVector();
	Handle = Lower->BodyInstance.GetBodyInstanceAsyncPhysicsTickHandle();
	PlaceWheels();
}

void ADHCar::Fit(int32 Tyres)
{
	Chassis.tyres = static_cast<dh::port::Tyres>(FMath::Clamp(Tyres, 0, dh::port::kTyreSets - 1));
	for (UStaticMeshComponent* Wheel : Wheels)
	{
		DHBody::Tread(Wheel, int32(Chassis.tyres));
	}
}

void ADHCar::Seat(int32 Person)
{
	Occupant = NewObject<UDHDriver>(this);
	Occupant->SetupAttachment(Lower);
	Occupant->RegisterComponent();
	Occupant->Sit(Person, Spec.indestructible ? dh::port::truck_seat() : dh::port::seat_of(static_cast<dh::port::BodyStyle>(Style_)));
}

void ADHCar::AddHeadlights()
{
	const TArray<FVector> Lenses = Body->Headlamps();
	for (int32 i = 0; bHeadlights && i < Lenses.Num(); ++i)
	{
		USpotLightComponent* Beam = NewObject<USpotLightComponent>(this);
		Beam->SetMobility(EComponentMobility::Movable);
		Beam->SetupAttachment(Body);
		// Just clear of the glass, dipped, and each a little to its own side.
		Beam->SetRelativeLocationAndRotation(Lenses[i] + FVector(12.0, 0.0, 0.0), FRotator(BeamDip, i == 0 ? -BeamOut : BeamOut, 0.0));
		if (bOwnView)
		{
			// It reaches further than a real one would, against all the fair's lamps.
			Beam->SetUseInverseSquaredFalloff(false);
			Beam->SetLightFalloffExponent(2.0f);
			Beam->SetIntensity(BeamLux);
			Beam->SetLightFunctionMaterial(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_Beam.M_Beam")));
		}
		else
		{
			Beam->SetIntensityUnits(ELightUnits::Candelas);
			Beam->SetIntensity(OtherCandelas);
		}
		Beam->SetLightColor(FLinearColor(1.0f, 0.86f, 0.66f));
		Beam->SetAttenuationRadius(bOwnView ? BeamReach : 3500.0f);
		Beam->SetOuterConeAngle(BeamAngle);
		Beam->SetInnerConeAngle(BeamAngle * 0.25f);
		Beam->SetSourceRadius(6.0f);
		// Shadows run ahead of your own; for everybody's there's no time.
		Beam->SetCastShadows(bOwnView && !UDHUserSettings::OnDeck());
		Beam->SetVolumetricScatteringIntensity(bOwnView ? 0.03f : 0.8f);
		if (!bOwnView)
		{
			Beam->SetAffectGlobalIllumination(false);
			Beam->SetIndirectLightingIntensity(0.0f);
			Beam->SetMaxDrawDistance(11000.0f);
			Beam->SetMaxDistanceFadeRange(3000.0f);
		}
		Beam->RegisterComponent();
		Beams.Add(Beam);
	}
	const TArray<FVector> Tails = Body->TailLamps();
	if (bHeadlights && Tails.Num() == 2 && !UDHUserSettings::OnDeck())
	{
		RedLight = NewObject<USpotLightComponent>(this);
		RedLight->SetMobility(EComponentMobility::Movable);
		RedLight->SetupAttachment(Body);
		RedLight->SetRelativeLocation((Tails[0] + Tails[1]) * 0.5 - FVector(12.0, 0.0, 0.0));
		RedLight->SetLightColor(FLinearColor(1.0f, 0.03f, 0.01f));
		RedLight->SetIntensityUnits(ELightUnits::Candelas);
		RedLight->SetIntensity(0.0f);
		RedLight->SetAttenuationRadius(RedReach);
		RedLight->SetSourceRadius(15.0f);
		RedLight->SetRelativeRotation(FRotator(-25.0, 180.0, 0.0));
		RedLight->SetInnerConeAngle(35.0f);
		RedLight->SetOuterConeAngle(78.0f);
		RedLight->SetCastShadows(false);
		RedLight->SetAffectGlobalIllumination(false);
		RedLight->SetIndirectLightingIntensity(0.0f);
		RedLight->SetVolumetricScatteringIntensity(0.2f);
		RedLight->SetMaxDrawDistance(9000.0f);
		RedLight->SetMaxDistanceFadeRange(2000.0f);
		RedLight->RegisterComponent();
	}
	Shine({1.0, 1.0}, {1.0, 1.0}, false);
}

void ADHCar::Shine(const dh::port::Headlamps& Ahead, const dh::port::Headlamps& Behind, bool bBraking)
{
	// Off, they're only glass.
	const double Head = bHeadlights ? LensGlow : 0.06, Tail = bBraking ? BrakeGlow : bHeadlights ? TailGlow : 0.15;
	const FLinearColor Now(float(Ahead.left * Head), float(Ahead.right * Head), float(Behind.left * Tail), float(Behind.right * Tail));
	if (Now == Glows)
	{
		return;
	}
	Glows = Now;
	const double Share[] = {Ahead.left, Ahead.right};
	for (int32 i = 0; i < Beams.Num(); ++i)
	{
		Beams[i]->SetVisibility(Share[i] > 0.0);
	}
	if (RedLight)
	{
		const float Bright = float((Behind.left + Behind.right) * 0.5) * (bBraking ? BrakeCandelas : TailCandelas);
		RedLight->SetVisibility(Bright > 0.0f);
		RedLight->SetIntensity(Bright);
	}
	Body->Shine(Now);
}

dh::port::BodyState ADHCar::Read()
{
	return DHBody::Read(Handle);
}

void ADHCar::Place(const dh::port::Pose& Usual, bool bNewRound)
{
	dh::port::Pose To = Usual;  // for one of ours
	To.origin += To.up * Taller();
	DHBody::Place(Handle, To);
	if (Field && FieldIndex != INDEX_NONE && Field->Actors.IsValidIndex(FieldIndex) && Field->Actors[FieldIndex] == this)
	{
		// Whoever else is put back in this very step mustn't go there as well.
		FScopeLock Hold(&Field->Lock);
		if (size_t(FieldIndex) < Field->Cars.size())
		{
			Field->Cars[FieldIndex].pose = To;
		}
	}
	if (Crashes)
	{
		Crashes->Body(CrashIndex).shaken = {};
	}
	++Placed;
	Chassis.reset();
	Lever.reset();
	Shifter.reset();
	Aids = {};
	Foot = {};
	Racer.was_reset();
	Hunter.was_reset();
	Rammer.was_reset();
	if (Who == EDHDriver::Truck)
	{
		if (bNewRound)
		{
			Tower = dh::port::TruckDriver(Oval, Field->Seed);  // somebody else's turn
		}
		Tower.was_reset();
	}
}

void ADHCar::Correct(const dh::port::GuestView::Fix& Fix)
{
	DHBody::Put(Handle, Fix.to);
	if (Fix.jump)
	{
		Chassis.reset();
		Lever.reset();
		Shifter.reset();
		Aids = {};
		Foot = {};
		Racer.was_reset();
		Hunter.was_reset();
		Rammer.was_reset();
	}
}

/** Physics thread: stands the car on its wheels where there's room. */
void ADHCar::PutBackOnTrack(const dh::port::TrackCoords& At)
{
	double Along = At.along;
	if (Field && Field->Trailer)
	{
		dh::port::RigState Rig;
		Rig.truck = Field->Truck->Read();
		Along = dh::port::clear_of_rig(Oval, Along, Rig);
	}
	dh::port::Pose Pose = Oval.pose_at(Along, dh::port::clearest_lane(Oval, Along, Others));
	Pose.origin += Pose.up * kRideHeight;
	Place(Pose);
}

/**
 * The oval is known exactly, and so is the trailer: no need to ask Unreal
 * what's under a wheel.
 */
int32 ADHCar::FindGround(const dh::port::BodyState& State, std::array<dh::port::WheelHit, dh::vehicle::kWheelCount>& Hits)
{
	int32 OnTrailer = 0;
	const bool bTrailer = Field && Field->Trailer && Who != EDHDriver::Truck;
	const dh::port::TrailerState Trailer = bTrailer ? Field->Trailer->Now() : dh::port::TrailerState();
	for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
	{
		{
			FScopeLock Hold(&Earth->Lock);
			Hits[i] = dh::port::land_on(Oval, Ground, Earth->Map, Chassis, i, State.pose, Feels[i], 1.0 / dh::port::kTicksPerSecond);
		}
		if (bTrailer)
		{
			const dh::port::WheelHit Up = dh::port::land_on_trailer(Chassis, i, State.pose, Trailer);
			if (Up.hit && (!Hits[i].hit || Up.compression > Hits[i].compression))
			{
				Hits[i] = Up;
				++OnTrailer;
			}
		}
		if (Crashes)
		{
			const bool bWasOnTrailer = Hits[i].blocks_reverse;
			Hits[i] = Crashes->All.under_wheel(CrashIndex, Chassis, i, State.pose, Hits[i]);
			OnTrailer -= bWasOnTrailer && !Hits[i].blocks_reverse ? 1 : 0;
		}
	}
	return OnTrailer;
}

bool ADHCar::Drive(const dh::port::BodyState& State, bool bAboard, double DeltaTime, dh::vehicle::DriverInput& Raw)
{
	if (Who == EDHDriver::TestDriver)
	{
		Raw = Driver.update(Oval, Chassis, State);
	}
	else if (Who == EDHDriver::Truck || (Who == EDHDriver::Racer && Field->Trailer))
	{
		dh::port::RigState Rig;
		Rig.truck = Field->Truck->Read();
		Rig.truck_speed = Field->Truck->GroundSpeed();
		Rig.trailer = Field->Trailer->Now();
		if (Who == EDHDriver::Truck)
		{
			Raw = Tower.update(Oval, Chassis, Rig, DeltaTime);
			return true;
		}
		dh::port::HillCue Cue;
		{
			FScopeLock Hold(&Field->Lock);
			Cue.lapped = Field->Round.lapped(FieldIndex);
			Cue.threat_car = Field->Round.threat_to(FieldIndex);
			Cue.threat = Cue.threat_car >= 0 ? Field->Round.hold(Cue.threat_car) : 0.0;
		}
		Raw = Hunter.update(Oval, Chassis, State, Others, Rig, bAboard, Cue, DeltaTime);
		return Hunter.direct();
	}
	else if (Who == EDHDriver::Racer && Field->bDerby)
	{
		{
			FScopeLock Hold(&Field->Lock);
			Rammer.left = Field->Derby.left(FieldIndex);
		}
		Raw = Rammer.update(Oval, Chassis, State, Others, DeltaTime);
	}
	else if (Who == EDHDriver::Racer)
	{
		{
			FScopeLock Hold(&Field->Lock);
			Racer.top_speed = Field->Race.home(FieldIndex) ? dh::port::kCoolDownSpeed : std::numeric_limits<double>::infinity();
			if (Field->Arcade.on())
			{
				Racer.go_for = Field->Arcade.bot_lane(FieldIndex);
				Racer.sticky = dh::port::kArcadeGrip;
			}
		}
		Raw = Racer.update(Oval, Chassis, State, Others, DeltaTime);
	}
	return false;
}

void ADHCar::AsyncPhysicsTickActor(float DeltaTime, float SimTime)
{
	if (!Handle.IsValid() || (Field && Field->Trailer && !Field->Truck->CanRead()))
	{
		return;
	}
	if (Field)
	{
		Field->Begin(SimTime);
	}
	if (Crashes)
	{
		Crashes->Begin(SimTime, DeltaTime);
	}
	const bool bInField = Field && Who != EDHDriver::Truck;
	if (bInField && !Field->Trailer && FieldIndex == 0 && Field->bNewRound.exchange(false))
	{
		Field->StartRace(Oval);  // the trailer sees to it when there is one
		return;
	}
	dh::port::BodyState State = Read();
	dh::port::BodyNow Told;
	const bool bFollows = Field && Field->Follows(BodyIndex, Told);
	if (bFollows)
	{
		State = Told.state;
		DHBody::Put(Handle, State);
	}
	else if (Field)
	{
		Field->Report(BodyIndex, State, Applied, bHorn, Placed);
	}
	const bool bGuest = Field && Field->bGuest;
	if (bBoard.exchange(false) && bInField && Field->Trailer)
	{
		const dh::port::BodyState Deck = Field->Trailer->Now().body;
		State.pose = Deck.pose;
		State.pose.origin = Deck.pose.to_world({0.0, dh::port::trailer::kDeckTop + kRideHeight + Taller(), -BoardAt});
		if (BoardAt < -dh::port::trailer::kTail)
		{
			const dh::port::TrackCoords Behind = Oval.coords(State.pose.origin);
			State.pose = Oval.pose_at(Behind.along, Behind.lateral);
			State.pose.origin += State.pose.up * (kRideHeight + Taller());
		}
		State.center_of_mass = State.pose.to_world(Spec.center_of_mass);
		State.linear_velocity = Deck.velocity_at(State.center_of_mass) - State.pose.back * BoardSpeed;
		State.angular_velocity = Deck.angular_velocity;
		DHBody::Put(Handle, State);
		Chassis.reset();
		Lever.reset();
		Foot = {};
		Aids = {};
	}
	if (bStand.exchange(false))
	{
		dh::port::Pose There = Oval.pose_at(StandAlong, StandLateral);
		There.back = There.back.rotated(There.up, StandYaw * dh::port::kPi / 180.0);
		There.right = There.up.cross(There.back);
		There.origin += There.up * kRideHeight;
		Place(There);
		State = Read();
		State.linear_velocity = There.back * -StandSpeed;
		DHBody::Send(Handle, State);
	}
	if (bInField)
	{
		FScopeLock Hold(&Field->Lock);
		Others = Field->Cars;
		Others.erase(Others.begin() + FieldIndex);
	}
	Chassis.left_alone_for += DeltaTime;
	if (std::any_of(Others.begin(), Others.end(), [&State](const dh::port::SeenCar& Other) { return dh::port::jostles(State.pose, State.linear_velocity, Other); }))
	{
		Chassis.left_alone_for = 0.0;
	}
	dh::port::TrackCoords At = Oval.coords(State.pose.origin, Clock.along());
	bool bRuns;
	double Condition = 1.0;
	dh::port::Arcade::Influence Items;
	Items.grip = 1.0;
	if (bInField)
	{
		FScopeLock Hold(&Field->Lock);
		if (Field->Arcade.on())
		{
			Items = Field->Arcade.influence(FieldIndex);
		}
	}
	{
		FScopeLock Hold(&Lock);
		dh::vehicle::HandlingModifiers Changes = Crashes ? Crashes->Body(CrashIndex).shaken.on(Handling) : Handling;
		for (double& Each : Changes.grip)
		{
			Each *= Items.grip;
		}
		Condition = Shared.Engine;
		Chassis.sim().set_modifiers(Changes);
		bRuns = bAlive;
	}
	const bool bStuck = Who == EDHDriver::Racer && bRuns && (Field && Field->Trailer ? Hunter.stuck() : Field && Field->bDerby ? Rammer.stuck() : Racer.stuck());
	if (bGuest && bStuck)
	{
		++Wanted;
		Racer.was_reset();
		Hunter.was_reset();
		Rammer.was_reset();
	}
	else if (bWantsReset.exchange(false) || bStuck)
	{
		if (Oval.eight && Clock.astray())
		{
			At.along = Clock.along();  // back on its own road
		}
		if (bTowed.exchange(false))
		{
			dh::port::RigState Rig;
			Rig.truck = Field->Truck->Read();
			const dh::port::TrackCoords Back = dh::port::back_in_slot(Oval, Rig, Others);
			dh::port::Pose Pose = Oval.pose_at(Back.along, Back.lateral);
			Pose.origin += Pose.up * kRideHeight;
			Place(Pose);
			FScopeLock Hold(&Field->Lock);
			Field->Round.back_in(Oval, FieldIndex, Back.along);
		}
		else if (Field && Field->bDerby)
		{
			Place(dh::port::tipped_back(Oval, State.pose, Others));  // where it is, on its wheels
		}
		else
		{
			PutBackOnTrack(At);
		}
		FScopeLock Hold(&Lock);
		++Shared.Resets;
		return;
	}

	std::array<dh::port::WheelHit, dh::vehicle::kWheelCount> Hits;
	const int32 OnTrailer = FindGround(State, Hits);
	const dh::port::ChassisForces Push = Chassis.step(DeltaTime, State, Hits);
	if (!Field || !Field->bGuest)  // the host says what becomes of the ground
	{
		FScopeLock Hold(&Earth->Lock);
		dh::port::press_in(Earth->Map, Chassis, State, Hits, DeltaTime);
	}
	if (!bFollows)
	{
		DHBody::Push(Handle, State, Push);
		if (Crashes)
		{
			const dh::port::CrashBody& Crash = Crashes->Body(CrashIndex);
			DHBody::PushAll(Handle, Crash.force, Crash.torque);
			const dh::port::Crashes::Climb Climb = Crashes->All.climb(CrashIndex, Chassis, State, Hits, Push, DeltaTime);
			DHBody::PushAll(Handle, {}, Climb.torque);
			for (const dh::port::Crashes::Trodden& Each : Climb.wheels)
			{
				if (Each.who != dh::port::kNobody)
				{
					DHBody::Push(Handle, State, Each.back, Each.point);
					Crashes->Push(Each.who, Each.down, Each.point);
				}
			}
		}
		if (Items.any())
		{
			dh::port::BodyState Moved = State;
			Items.on(Moved, std::any_of(Hits.begin(), Hits.end(), [](const dh::port::WheelHit& Each) { return Each.hit; }), DeltaTime);
			DHBody::Send(Handle, Moved);
		}
	}
	bool bAboard = false;
	double Shove = 0.0;
	double ToRamp = 0.0;
	if (bInField && Field->Trailer)
	{
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			if (!bGuest && Push.wheels[i].active && Hits[i].blocks_reverse)
			{
				Field->Trailer->Push(-Push.wheels[i].force, Push.wheels[i].point);
			}
		}
		const dh::port::Pose Deck = Field->Trailer->Now().body.pose;
		bAboard = dh::port::carries(Deck, State.pose.origin, OnTrailer);
		Shove = bAboard ? dh::port::shove_of(Chassis, Spec.mass) : 0.0;
		for (const dh::port::SeenCar& Other : Others)
		{
			const dh::port::Shoved By = dh::port::shoved(State.pose, Other);
			if (bAboard && !bFollows && By.force.dot(By.force) > 0.0)
			{
				DHBody::Push(Handle, State, By.force, By.point);
			}
		}
		const double Lap = Oval.lap_length();
		ToRamp = FMath::Fmod(Oval.coords(Deck.to_world({0.0, 0.0, dh::port::trailer::kTail})).along - At.along + Lap, Lap);
		if (ToRamp > Lap - 40.0)  // beside the rig, or just ahead of it
		{
			ToRamp -= Lap;
		}
	}
	if (bInField)
	{
		FScopeLock Hold(&Field->Lock);
		Field->Cars[FieldIndex] = {State.pose, State.linear_velocity, FieldIndex, bRuns, bAboard, Shove, bAboard && Chassis.foot_down()};
		if (Field->Arcade.on())
		{
			dh::port::Arcade::Car& Its = Field->Arcade.car(FieldIndex);
			Its.pose = State.pose;
			Its.velocity = State.linear_velocity;
			Its.alive = bRuns;
			Its.bot = Who == EDHDriver::Racer && !bScripted;
			Its.condition = Condition;
		}
	}

	const bool bHeld = Field && Field->Held();
	if (bHeld)
	{
		Clock = {};
	}
	Clock.update(At.along, Oval.lap_length(), bHeld ? 0.0 : DeltaTime);
	if (bInField && !Field->Trailer && !Field->bDerby && !bGuest)
	{
		// The player may have the car repaired and carry on.
		FScopeLock Hold(&Field->Lock);
		Field->Race.update(FieldIndex, Clock, bRuns || Who == EDHDriver::Player || Who == EDHDriver::Remote || Field->Arcade.on(), bHeld ? 0.0 : DeltaTime);
	}

	dh::vehicle::DriverInput Raw;
	{
		FScopeLock Hold(&Lock);
		Raw = Controls;
		Shared.Speed = Chassis.ground_speed();
		Shared.Rpm = Chassis.sim().telemetry().engine_rpm;
		Shared.Gear = Chassis.sim().telemetry().gear;
		Shared.bManual = Applied.gear != dh::vehicle::kAutomatic;
		Shared.bShiftUp = Shared.bManual && dh::port::shift_light(Chassis);
		Shared.bGearWaits = Chassis.waiting() != dh::port::kNotWaiting;
		Shared.Waiting = Shared.bGearWaits ? Chassis.waiting() : 0;
		Shared.Laps = Clock.laps();
		Shared.LastLap = Clock.last_lap();
		Shared.CurrentLap = Clock.current();
		Shared.Progress = Clock.progress(Oval.lap_length());
		Shared.bWaiting = bHeld && Field->Go == FDHField::Never;
		Shared.HeldFor = !bHeld ? 0.0 : Shared.bWaiting ? FDHField::Countdown : (Field->Go - Field->Tick) / FDHField::StepsPerSecond;
		Shared.Lateral = At.lateral;
		Shared.bAstray = Clock.astray();
		Shared.Sideways = Chassis.ground_speed() > 5.0
			? FMath::RadiansToDegrees(FMath::Atan2(State.linear_velocity.dot(State.pose.right), Chassis.ground_speed())) : 0.0;
		Shared.Lean = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(State.pose.right.y, -1.0, 1.0)));
		++Shared.Steps;
		Shared.bAboard = bAboard;
		Shared.Boardings += bAboard && !bWasAboard ? 1 : 0;
		Shared.ToRamp = ToRamp;
		SharedTrace.pose = State.pose;
		SharedTrace.velocity = State.linear_velocity;
		SharedTrace.speed = Chassis.ground_speed();
		for (int32 i = 0; i < dh::vehicle::kWheelCount; ++i)
		{
			const dh::vehicle::WheelOutput& Wheel = Chassis.sim().wheels()[i];
			SharedTrace.wheels[i] = {Hits[i].hit, Hits[i].point, Hits[i].ground.surface, Wheel.slip_ratio, Wheel.slip_angle, OnTrailer > 0 ? 0.0 : Ground.water(Hits[i].point.x, Hits[i].point.z)};
			WheelPoses[i] = DHBody::Wheel(Chassis, i, bWheelsFaceOut);
		}
	}
	bWasAboard = bAboard;
	if (bFollows && BodyIndex != Field->Me)
	{
		Apply(Told.input);
		bHorn = Told.horn;
		return;
	}
	bool bDirect = false;
	if (bHeld)
	{
		Raw = {};
		Raw.handbrake = true;
	}
	else
	{
		if (Who == EDHDriver::Player)
		{
			Raw.steer = dh::port::DrivingAids::stick(Raw.steer, Chassis);
		}
		bDirect = Drive(State, bAboard, DeltaTime, Raw);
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
	Shift(Raw, DeltaTime);
	{
		FScopeLock Hold(&Lock);
		Asked = Raw;
	}
	Driven += DeltaTime;
	if (bShowOff && !bHeld)
	{
		const double Beat = FMath::Fmod(Driven, 3.0);
		Raw.handbrake = Beat > 1.2 && Beat < 2.3;
	}
	if (bDirect && bRuns && !bGuest)
	{
		Apply(Raw);
		return;
	}
	Raw.throttle = Foot.update(Raw.throttle, Chassis, DeltaTime);
	Apply(Aids.update(Chassis, State, Raw, DeltaTime, HelpWanted()));
}

void ADHCar::Shift(dh::vehicle::DriverInput& Raw, double DeltaTime)
{
	const int32 Steps = Shifts.exchange(0);
	if (bStickShift)
	{
		Raw = Shifter.update(Raw, Chassis, DeltaTime);
		return;
	}
	if (Who != EDHDriver::Player)
	{
		return;  // somebody else's comes with their pedals
	}
	const bool bNow = bManual;
	if (bNow && !bWasManual)
	{
		Lever.take_over(Chassis);
	}
	bWasManual = bNow;
	if (!bNow)
	{
		if (Steps != 0)
		{
			FScopeLock Hold(&Lock);
			Shared.ShiftsIgnored += FMath::Abs(Steps);
		}
		return;
	}
	for (int32 i = 0; i < FMath::Abs(Steps); ++i)
	{
		const int32 To = Lever.gear() + FMath::Sign(Steps);
		if (!Lever.move(FMath::Sign(Steps), Chassis))
		{
			FScopeLock Hold(&Lock);
			Shared.Refused += To >= -1 && To <= dh::port::manual_gears(Chassis) ? 1 : 0;
			Shared.RefusedGear = To;
			break;
		}
	}
	Raw.gear = Lever.gear();
}

void ADHCar::Apply(const dh::vehicle::DriverInput& Input)
{
	Chassis.set_input(Input);
	Applied = Input;
	bBrakes = dh::port::braking(Input, Chassis.sim().telemetry().gear);
	FScopeLock Hold(&Lock);
	Shared.Throttle = dh::port::engine_load(Input, Chassis.sim().telemetry(), Spec.params.engine);
}

dh::port::CarNoise ADHCar::TakeNoise()
{
	dh::port::CarNoise Noise;
	Noise.knocks.swap(Knocks);
	Noise.pieces_off = PiecesOff;
	Noise.glass.swap(GlassBroken);
	Noise.dragging = bDragging;
	PiecesOff = 0;
	bDragging = false;
	FScopeLock Hold(&Lock);
	Noise.pose = SharedTrace.pose;
	Noise.velocity = SharedTrace.velocity;
	Noise.wheels = SharedTrace.wheels;
	Noise.rpm = Shared.Rpm;
	Noise.throttle = Shared.Throttle;
	Noise.engine = Shared.Engine;
	Noise.alive = bAlive;
	Noise.horn = !bHorn ? dh::port::Horn::None : Spec.indestructible ? dh::port::Horn::Truck : dh::port::horn_of(static_cast<dh::port::BodyStyle>(Style_));
	return Noise;
}

FDHCarStatus ADHCar::Status() const
{
	FDHCarStatus Now;
	{
		FScopeLock Hold(&Lock);
		Now = Shared;
	}
	if (Field && Field->Trailer && Who != EDHDriver::Truck)
	{
		FScopeLock Hold(&Field->Lock);
		Now.Hold = Field->Round.hold(FieldIndex);
		Now.bLapped = Field->Round.lapped(FieldIndex);
	}
	return Now;
}

void ADHCar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PlaceWheels();
	Sway(DeltaSeconds);
	if (GetController())
	{
		ReadControls();
		MoveCamera(DeltaSeconds);
		Buzz(DeltaSeconds);
	}
}

void ADHCar::ReadControls()
{
	const APlayerController* Player = Cast<APlayerController>(GetController());
	if (!Player || bScripted)
	{
		return;
	}
	const auto Pull = [Player](EDHAction What) { return DHControls::Pull(*Player, What); };
	// Once for every press, and for one that came and went within a frame.
	const auto Pressed = [this, Player, &Pull](EDHAction What) {
		const bool bNow = Pull(What) > 0.5;
		const bool bNew = !bDown[int32(What)] && (bNow || DHControls::Tapped(*Player, What));
		bDown[int32(What)] = bNow;
		return bNew;
	};
	dh::vehicle::DriverInput Now;
	Now.throttle = Pull(EDHAction::Throttle);
	Now.brake = Pull(EDHAction::Brake);
	Now.steer = Pull(EDHAction::Right) - Pull(EDHAction::Left);
	Now.handbrake = Pull(EDHAction::Handbrake) > 0.5;
	if (Pressed(EDHAction::Reset))
	{
		PutBack();
	}
	if (Pressed(EDHAction::Use))
	{
		UseItem(DHControls::Backwards(*Player));
	}
	UDHUserSettings* Settings = UDHUserSettings::Get();
	if (Pressed(EDHAction::Gearbox))
	{
		Settings->bManual = !Settings->bManual;
		Settings->SaveSettings();
	}
	bManual = Settings->bManual;
	Helped = dh::port::Help(Settings->DrivingHelp);
	if (Pressed(EDHAction::View))
	{
		Settings->bInside = !Settings->bInside;
		Settings->SaveSettings();
	}
	// -honk: now and then, for tests.
	static const bool bNowAndThen = FParse::Param(FCommandLine::Get(), TEXT("honk"));
	bHorn = Pull(EDHAction::Horn) > 0.5 || (bNowAndThen && FMath::Fmod(GetWorld()->GetTimeSeconds(), 3.0) < 0.6);
	Shifts += (Pressed(EDHAction::ShiftUp) ? 1 : 0) - (Pressed(EDHAction::ShiftDown) ? 1 : 0);
	FScopeLock Hold(&Lock);
	Controls = Now;
}

void ADHCar::Sway(float DeltaSeconds)
{
	if (!Occupant || DeltaSeconds <= 0.0f)
	{
		return;
	}
	const dh::port::SprayCar Now = Trace();
	const Vec3 More = Now.velocity - WasGoing;
	WasGoing = Now.velocity;
	const Vec3 Pull = More.length() > Teleported ? Vec3{} : Now.pose.to_local_direction(More * (1.0 / DeltaSeconds));
	// The front right wheel's axle points back when it's steered to the right.
	const double Steer = -Wheels[1]->GetRelativeRotation().RotateVector(FVector::ForwardVector).X / WheelsRound;
	// To say what the horn can't, if there's no glass in the way.
	const dh::port::Seat Place = Spec.indestructible ? dh::port::truck_seat() : dh::port::seat_of(static_cast<dh::port::BodyStyle>(Style_));
	Occupant->Wave(bHorn && Body->Open(dh::port::arm_goes_out(Place)));
	Occupant->Step(DeltaSeconds, Pull, Steer, DHConvert::Position(Now.velocity));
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
		Wheels[i]->SetRelativeLocationAndRotation(Now[i].GetLocation(), Now[i].GetRotation());
	}
}

void ADHCar::Buzz(float DeltaSeconds)
{
	APlayerController* Player = Cast<APlayerController>(GetController());
	if (!Player || DeltaSeconds <= 0.0f)
	{
		return;
	}
	const dh::port::SprayCar Now = Trace();
	const FDHCarStatus Is = Status();
	dh::port::PadFeel Feel;
	Feel.knock = Jolt;
	Jolt = 0.0;
	Feel.speed = Now.velocity.length();
	for (const dh::port::WheelTrace& Wheel : Now.wheels)
	{
		if (Wheel.down)
		{
			const double Along = FMath::Clamp(Wheel.slip_ratio, -2.0, 2.0) * FMath::Max(Feel.speed, 4.0);
			Feel.slide += FMath::Sqrt(FMath::Square(Along) + FMath::Square(FMath::Sin(Wheel.slip_angle) * Feel.speed)) / Now.wheels.size();
			Feel.rough += Roughness(Wheel.surface) / Now.wheels.size();
		}
	}
	Feel.bouncing = Is.bManual && Is.Engine > 0.0 && Is.Rpm > Spec.params.engine.redline_rpm * Limiter;
	Shaking.step(DeltaSeconds, Feel);
	const double Share = DHControls::OnGamepad() ? UDHUserSettings::Get()->Rumble : 0.0;
	const auto Motor = [Player](uint64& Which, double Level, bool bHeavy) {
		if (Level < 0.004)
		{
			if (Which != 0)
			{
				Player->PlayDynamicForceFeedback(0.0f, 0.0f, bHeavy, !bHeavy, bHeavy, !bHeavy, EDynamicForceFeedbackAction::Stop, Which);
				Which = 0;
			}
			return;
		}
		Which = Player->PlayDynamicForceFeedback(float(Level), -1.0f, bHeavy, !bHeavy, bHeavy, !bHeavy, Which != 0 ? EDynamicForceFeedbackAction::Update : EDynamicForceFeedbackAction::Start, Which);
	};
	Motor(HeavyMotor, Shaking.heavy() * Share, true);
	Motor(LightMotor, Shaking.light() * Share, false);
}

void ADHCar::ClimbIn(bool bIn)
{
	bIsInside = bIn;
	// Bolted to the car inside it, as what's round it is; from behind it goes its own way.
	Camera->SetUsingAbsoluteLocation(!bIn);
	Camera->SetUsingAbsoluteRotation(!bIn);
	Occupant->LookThrough(bIn);
	Camera->PostProcessSettings.bOverride_AutoExposureBias = false;
	for (const APostProcessVolume* Look : TActorRange<APostProcessVolume>(GetWorld()))
	{
		if (bIn && !Look->Settings.bOverride_AutoExposureMethod)
		{
			Camera->PostProcessSettings.bOverride_AutoExposureBias = true;
			Camera->PostProcessSettings.AutoExposureBias = Look->Settings.AutoExposureBias - CabinDark;
		}
	}
	Looking = 0.0;
	if (const APlayerController* Player = Cast<APlayerController>(GetController()))
	{
		if (Player->PlayerCameraManager)
		{
			Player->PlayerCameraManager->SetGameCameraCutThisFrame();
		}
	}
}

void ADHCar::MoveCamera(float DeltaSeconds)
{
	// Unreal's field of view is side to side, on a 16:9 screen.
	const auto Widen = [this](double Upright) {
		Camera->SetFieldOfView(FMath::RadiansToDegrees(2.0 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(Upright) * 0.5) * 16.0 / 9.0)));
	};
	const bool bIn = Occupant && !bSideCamera && UDHUserSettings::Get()->bInside;
	if (bIn != bIsInside)
	{
		ClimbIn(bIn);
	}
	const APlayerController* Player = Cast<APlayerController>(GetController());
	static const bool bAlwaysBack = FParse::Param(FCommandLine::Get(), TEXT("lookback"));  // for pictures
	const bool bBack = bAlwaysBack || (Player && !bScripted && DHControls::Pull(*Player, EDHAction::LookBack) > 0.5);
	double Aim = bBack ? 180.0 : Player && !bScripted ? DHControls::Look(*Player) : 0.0;
	Aim = bIn ? FMath::Clamp(Aim, -FurthestRound, FurthestRound) : Aim;
	if (bBack && !bIn)
	{
		Looking = Aim;
	}
	else
	{
		// The short way round from behind; a neck has to come back the way it went.
		const double Off = bIn ? Aim - Looking : FRotator::NormalizeAxis(Aim - Looking);
		Looking += Off * (1.0 - FMath::Exp(-LooksQuickly * DeltaSeconds));
	}
	const FVector Here = GetActorLocation();
	const FVector Ahead = GetActorForwardVector().GetSafeNormal2D();
	const FVector Velocity = Lower->GetPhysicsLinearVelocity() * FVector(0.01, 0.01, 0.0);
	if (bIn)
	{
		const FRotator Head = Occupant->Nodding();
		const FRotator At(InsideDown + Head.Pitch * SwayShare, Looking + Head.Yaw * SwayShare * FMath::Cos(FMath::DegreesToRadians(Looking * 0.5)), Head.Roll * SwayShare);
		// Over one dashboard you have to sit up, and to see past the headrest behind you lean over, towards the middle of the car.
		FVector Eyes = Occupant->Eyes();
		Eyes.Z += Style_ == int32(dh::port::BodyStyle::Wagon) ? 3.0 : 0.0;
		const double Round = FMath::SmoothStep(50.0, FurthestRound, Looking * -FMath::Sign(Eyes.Y));
		Eyes += FVector(6.0, -LeansOver * Eyes.Y, 2.0) * Round;
		Camera->SetRelativeLocationAndRotation(Eyes, At);
		Widen(InsideFov + Velocity.Size() * InsideFovPerSpeed);
		Chase = FVector::ZeroVector;
		return;
	}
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
	FVector Goal = Here + (Heading * -CameraDistance + FVector::UpVector * CameraHeight) * 100.0;
	if (Oval.arena)
	{
		Goal = DHConvert::Position(dh::port::inside_the_wall(Oval, DHConvert::Position(Here), DHConvert::Position(Goal)));
	}
	Chase = FVector::Dist(Chase, Goal) < 3000.0 ? FMath::Lerp(Chase, Goal, Blend) : Goal;
	FVector At = Chase;
	FVector Look = Here + (Heading * CameraAhead + FVector::UpVector * 0.8) * 100.0;
	if (FMath::Abs(Looking) > 0.05)
	{
		// Round the car.
		At = Here + (At - Here).RotateAngleAxis(Looking, FVector::UpVector);
		Look = Here + (Look - Here).RotateAngleAxis(Looking, FVector::UpVector);
		if (Oval.arena)
		{
			At = DHConvert::Position(dh::port::inside_the_wall(Oval, DHConvert::Position(Here), DHConvert::Position(At)));
		}
	}
	Camera->SetWorldLocationAndRotation(At, (Look - At).Rotation());
	Widen(CameraFov + Velocity.Size() * CameraFovPerSpeed);
}
