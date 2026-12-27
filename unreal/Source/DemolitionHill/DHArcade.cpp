// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHArcade.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

#include "DHBody.h"
#include "DHCar.h"
#include "DHConvert.h"
#include "DHSettings.h"
#include "DHSound.h"
#include "DHSpray.h"
#include "DHTrack.h"

using dh::port::ArcadeEvent;
using dh::port::Effect;
using dh::port::Ending;
using dh::port::Flung;
using dh::port::Loot;
using dh::port::Muck;
using dh::port::Note;
using dh::port::Vec3;

namespace
{
	constexpr double CrateUp = 0.95, CrateBob = 0.12;  // m
	constexpr double CrateTurns = 1.4;                 // rad/s
	constexpr float NewsSeconds = 2.6f;
	constexpr float FlashSeconds = 0.35f;
	constexpr int32 FlameFloats = 6;  // colour, strength, seed, whether it's a tongue
	constexpr int32 MostLights = 8;
	const FLinearColor NitroBlue(0.12f, 0.38f, 1.0f), FuseFire(1.0f, 0.45f, 0.12f), BangFire(1.0f, 0.42f, 0.1f);
	const FTransform Nowhere(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
}

ADHArcade::ADHArcade()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ADHArcade::FBatch::Put(const FTransform& At, const FLinearColor& Color, float Strength, float Seed, float Tail)
{
	Now.Add(At);
	Looks.Append({Color.R, Color.G, Color.B, Strength, Seed, Tail});
}

void ADHArcade::FBatch::Draw()
{
	const int32 Used = Now.Num();
	const int32 Room = Copies->GetInstanceCount();
	const int32 Count = FMath::Max(Used, Shown);
	Now.Reserve(Count);
	while (Now.Num() < Count)
	{
		Now.Add(Nowhere);
	}
	Looks.SetNumZeroed(Count * Floats);
	if (Count > Room)
	{
		TArray<FTransform> More;
		More.Init(Nowhere, Count - Room);
		Copies->AddInstances(More, false);
	}
	if (Count > 0)
	{
		if (Floats > 0)
		{
			Copies->SetCustomData(0, Count - 1, Looks, false);
		}
		Copies->BatchUpdateInstancesTransforms(0, Now, true, true, false);
	}
	Shown = Used;
	Now.Reset();
	Looks.Reset();
}

ADHArcade::FBatch ADHArcade::Batch(const TCHAR* Mesh, int32 Floats)
{
	FBatch New;
	New.Floats = Floats;
	New.Copies = NewObject<UInstancedStaticMeshComponent>(this);
	New.Copies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	New.Copies->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Art/Arcade/%s.%s"), Mesh, Mesh)));
	New.Copies->SetNumCustomDataFloats(Floats);
	New.Copies->SetAffectDistanceFieldLighting(false);
	New.Copies->SetCastShadow(Floats == 0);
	if (Floats > 0)
	{
		New.Copies->SetAffectDynamicIndirectLighting(false);
		New.Copies->SetVisibleInRayTracing(false);
	}
	if (UDHUserSettings::OnDeck())
	{
		New.Copies->SetCullDistances(12000, 17000);
		New.Copies->SetCastShadow(false);
	}
	New.Copies->SetupAttachment(RootComponent);
	New.Copies->RegisterComponent();
	return New;
}

void ADHArcade::Follow(const ADHTrack* InTrack, const TArray<TObjectPtr<ADHCar>>& InCars, const TSharedRef<FDHField>& InField, ADHSpray* InSpray, ADHSound* InSound)
{
	Track = InTrack;
	Cars = InCars;
	Field = InField;
	Spray = InSpray;
	Sound = InSound;
	Crates = Batch(TEXT("Crate"));
	Wrenches = Batch(TEXT("Wrench"));
	Tires = Batch(TEXT("Tire"));
	Bombs = Batch(TEXT("Bomb"));
	Slicks = Batch(TEXT("Slick"));
	Plates = Batch(TEXT("Plates"));
	Cables = Batch(TEXT("Cable"));
	Flames = Batch(TEXT("Flame"), FlameFloats);
	Blasts = Batch(TEXT("Blast"), FlameFloats);
	Slicks.Copies->SetCastShadow(false);
	for (int32 i = 0; i < (UDHUserSettings::OnDeck() ? 2 : MostLights); ++i)
	{
		UPointLightComponent* New = NewObject<UPointLightComponent>(this);
		New->SetMobility(EComponentMobility::Movable);
		New->SetupAttachment(RootComponent);
		New->SetIntensityUnits(ELightUnits::Candelas);
		New->SetIntensity(0.0f);
		New->SetAttenuationRadius(1600.0f);
		New->SetSourceRadius(20.0f);
		New->SetCastShadows(false);
		New->SetVisibility(false);
		New->RegisterComponent();
		Lights.Add(New);
	}
	for (const ADHCar* Car : Cars)
	{
		Halves.Add(HalfOf(*Car));
	}
	{
		FScopeLock Hold(&Field->Lock);
		Grown.Init(1.0f, int32(Field->Arcade.crates().size()));
		for (int32 i = 0; i < Cars.Num(); ++i)
		{
			dh::port::Arcade::Car& Its = Field->Arcade.car(i);
			Its.half_length = Halves[i].X * 0.01;
			Its.half_width = Halves[i].Y * 0.01;
		}
	}
	for (ADHCar* Car : Cars)
	{
		AddTickPrerequisiteActor(Car);
	}
	Spray->AddTickPrerequisiteActor(this);
}

FVector ADHArcade::HalfOf(const ADHCar& Car) const
{
	FBox Whole(ForceInit);
	const FTransform Home = Car.GetActorTransform();
	Car.ForEachComponent<UStaticMeshComponent>(false, [&](const UStaticMeshComponent* Part) {
		if (Part->GetStaticMesh() && Part->IsRegistered())
		{
			Whole += Part->CalcBounds(Part->GetComponentTransform().GetRelativeTransform(Home)).GetBox();
		}
	});
	// Mirrors stick out further than any plate would.
	const FVector Most(270.0, 100.0, 70.0);
	return !Whole.IsValid ? Most : FVector(FMath::Clamp(FMath::Max(Whole.Max.X, -Whole.Min.X), 190.0, 290.0), FMath::Clamp(FMath::Max(Whole.Max.Y, -Whole.Min.Y), 80.0, 100.0), Most.Z);
}

void ADHArcade::Light(const FVector& At, const FLinearColor& Color, float Candelas)
{
	if (LightsUsed < Lights.Num())
	{
		UPointLightComponent* It = Lights[LightsUsed++];
		It->SetWorldLocation(At);
		It->SetLightColor(Color);
		It->SetIntensity(Candelas);
		It->SetVisibility(true);
	}
}

void ADHArcade::Show(const std::vector<ArcadeEvent>& Events)
{
	dh::port::Spray& Air = Spray->Air();
	const auto On = [this](int32 Id) -> dh::port::SprayCar { return Cars.IsValidIndex(Id) ? Cars[Id]->Trace() : dh::port::SprayCar(); };
	for (const ArcadeEvent& It : Events)
	{
		++Counts[FMath::Min(int32(It.kind), int32(UE_ARRAY_COUNT(Counts)) - 1)];
		switch (It.kind)
		{
		case ArcadeEvent::Crate:
		{
			Vec3 At;
			{
				FScopeLock Hold(&Field->Lock);
				At = Field->Arcade.crates()[size_t(It.a)].at;
			}
			At.y += CrateUp;
			Grown[It.a] = 0.0f;
			// It bursts the way the car's going.
			Vec3 Carry;
			double Nearest = 8.0;
			for (int32 i = 0; i < Cars.Num(); ++i)
			{
				const dh::port::SprayCar Now = On(i);
				const double Away = (Now.pose.origin - At).length();
				if (Away < Nearest)
				{
					Nearest = Away;
					Carry = Now.velocity * 0.55;
				}
			}
			Air.burst(Muck::Wood, At, Carry, 6.5, 0.085, 70);
			Air.cloud(Muck::Dirt, At, 2.0, 0.4, 0.8, 0.25, 4);
			Sound->Play("item_crate", At, 2.0);
			break;
		}
		case ArcadeEvent::Appear:
			Sound->Play(static_cast<Flung>(It.b) == Flung::Oil ? "item_spill" : "item_throw", It.at, 2.0);
			if (static_cast<Flung>(It.b) == Flung::Oil)
			{
				Air.burst(Muck::Mud, It.at + Vec3{0.0, 0.3, 0.0}, {}, 3.0, 0.02, 40);
			}
			break;
		case ArcadeEvent::End:
			if (static_cast<Ending>(It.b) == Ending::Bang)
			{
				Bangs.Add({It.at});
				Air.burst(Muck::Spark, It.at, {}, 22.0, 0.007, 220);
				Air.burst(Muck::Splinter, It.at, {}, 14.0, 0.05, 40);
				Air.burst(Muck::Mud, It.at, {}, 11.0, 0.05, 120);
				Air.cloud(Muck::Soot, It.at + Vec3{0.0, 0.6, 0.0}, 5.0, 0.9, 2.4, 0.75, 22);
				Air.cloud(Muck::Dirt, It.at, 7.0, 0.7, 1.4, 0.4, 12);
				Sound->Play("item_bang", It.at, 8.0);
			}
			else if (static_cast<Ending>(It.b) == Ending::Hit)
			{
				Air.burst(Muck::Spark, It.at, {}, 9.0, 0.005, 60);
				Air.burst(Muck::Splinter, It.at, {}, 6.0, 0.03, 14);
				Sound->Play("item_clang", It.at, 3.0);
			}
			break;
		case ArcadeEvent::Start:
		{
			const dh::port::SprayCar Now = On(It.a);
			const Vec3& Here = Now.pose.origin;
			switch (static_cast<Effect>(It.b))
			{
			case Effect::Nitro:
				Sound->Play("item_nitro", Here, 3.0, It.a);
				break;
			case Effect::Hooked:
				Sound->Play("item_hook", Here, 2.0, It.a);
				break;
			case Effect::Muddy:
			{
				Air.burst(Muck::Mud, Here - Now.pose.back * 1.6 + Now.pose.up * 0.8, Now.velocity, 5.0, 0.06, 90);
				dh::port::Grime Filth;
				Filth.front = 0.6;
				Filth.low = 0.3;
				if (Cars.IsValidIndex(It.a))
				{
					Cars[It.a]->AddGrime(Filth, false);
				}
				Sound->Play("item_spill", Here, 3.0, It.a);
				break;
			}
			case Effect::Armor:
				Sound->Play("item_clang", Here, 0.0, It.a);
				break;
			default:
				break;
			}
			break;
		}
		case ArcadeEvent::Told:
		{
			if (static_cast<Note>(It.a) == Note::Blocked)
			{
				const dh::port::SprayCar Now = On(It.b);
				Air.burst(Muck::Spark, Now.pose.origin, Now.velocity, 7.0, 0.005, 70);
				Sound->Play("item_clang", Now.pose.origin, 2.0, It.b);
			}
			std::vector<std::string> Names;
			for (const ADHCar* Car : Cars)
			{
				Names.push_back(TCHAR_TO_UTF8(*Car->Title));
			}
			const std::string Text = dh::port::arcade_news(It, Field->Me, Names);
			if (!Text.empty())
			{
				Said = UTF8_TO_TCHAR(Text.c_str());
				SaidFor = NewsSeconds;
			}
			break;
		}
		case ArcadeEvent::Fresh:
			Bangs.Reset();
			SaidFor = 0.0f;
			break;
		default:
			break;
		}
	}
}

void ADHArcade::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Field)
	{
		return;
	}
	Clock += DeltaSeconds;
	SaidFor = FMath::Max(SaidFor - DeltaSeconds, 0.0f);
	std::vector<dh::port::Arcade::CrateSpot> Spots;
	std::vector<dh::port::Arcade::Thing> Things;
	std::vector<dh::port::Arcade::Car> All;
	{
		FScopeLock Hold(&Field->Lock);
		Spots = Field->Arcade.crates();
		Things = Field->Arcade.things();
		for (int32 i = 0; i < Cars.Num(); ++i)
		{
			All.push_back(Field->Arcade.car(i));
		}
	}
	dh::port::Spray& Air = Spray->Air();
	LightsUsed = 0;
	const float Flicker = 0.75f + 0.25f * FMath::Sin(Clock * 71.0f) * FMath::Sin(Clock * 47.0f);
	for (int32 i = 0; i < Bangs.Num(); ++i)
	{
		FBang& It = Bangs[i];
		It.Age += DeltaSeconds;
		const float Share = It.Age / FlashSeconds;
		if (Share >= 1.0f)
		{
			Bangs.RemoveAt(i--);
			continue;
		}
		const FVector At = DHConvert::Position(It.At) + FVector(0.0, 0.0, 60.0);
		const float Left = FMath::Square(1.0f - Share);
		Blasts.Put(FTransform(FQuat(FVector::UpVector, i + Clock), At, FVector(0.8 + 3.4 * FMath::Sqrt(Share))), BangFire, 45.0f * Left, 0.37f * float(i), 0.0f);
		Light(At + FVector(0.0, 0.0, 120.0), BangFire, 9000.0f * Left);
	}
	for (int32 i = 0; i < int32(Spots.size()); ++i)
	{
		if (Spots[i].back_in > 0.0)
		{
			Grown[i] = 0.0f;
			continue;
		}
		Grown[i] = FMath::Min(Grown[i] + DeltaSeconds * 4.0f, 1.0f);
		const double Turn = Clock * CrateTurns + i * 0.9;
		const Vec3 At = Spots[i].at + Vec3{0.0, CrateUp + CrateBob * FMath::Sin(Clock * 2.2 + i * 1.3), 0.0};
		// It grows past what it's meant to be and settles.
		const double Size = Grown[i] * (1.0 + 0.5 * FMath::Sin(Grown[i] * UE_DOUBLE_PI));
		Crates.Put(FTransform(FQuat(FVector::UpVector, Turn), DHConvert::Position(At), FVector(Size)));
	}
	SparksDue += DeltaSeconds * 90.0f;
	const int32 Sparks = FMath::FloorToInt(SparksDue);
	SparksDue -= float(Sparks);
	for (const dh::port::Arcade::Thing& It : Things)
	{
		const FVector At = DHConvert::Position(It.at);
		const FVector Going = DHConvert::Direction(It.velocity);
		const FQuat Way = FRotationMatrix::MakeFromXZ(Going.IsNearlyZero() ? FVector::ForwardVector : Going, FVector::UpVector).ToQuat();
		switch (It.what)
		{
		case Flung::Wrench:
			Wrenches.Put(FTransform(Way * FQuat(FVector::RightVector, 0.25) * FQuat(FVector::UpVector, It.age * 22.0) * FQuat(FVector::RightVector, UE_DOUBLE_HALF_PI) * DHBody::MeshTurn, At, FVector(1.15)));
			break;
		case Flung::Tire:
			Tires.Put(FTransform(Way * FQuat(FVector::RightVector, It.age * It.velocity.length() / 0.42) * DHBody::MeshTurn, At + FVector(0.0, 0.0, 5.0)));
			break;
		case Flung::Bomb:
		{
			const FTransform Now(Way * FQuat(FVector::RightVector, It.age * 9.0) * DHBody::MeshTurn, At + FVector(0.0, 0.0, 15.0));
			Bombs.Put(Now);
			const FVector Fuse = Now.TransformPosition(FVector(19.0, 0.0, 46.0));
			Air.burst(Muck::Spark, DHConvert::Position(Fuse), It.velocity * 0.4, 2.5, 0.004, Sparks);
			Light(Fuse + FVector(0.0, 0.0, 25.0), FuseFire, 60.0f * Flicker);
			break;
		}
		default:
		{
			const double Left = dh::port::kOilLasts - It.age;
			const double Size = FMath::Clamp(It.age / 0.4, 0.05, 1.0) * FMath::Clamp(Left / 3.0, 0.0, 1.0);
			const dh::port::GroundPlane Under = dh::port::ground_under(Track->Shape(), It.at + Vec3{0.0, 0.5, 0.0});
			const FVector Up = DHConvert::Direction(Under.normal);
			const FQuat Lies = FQuat::FindBetweenNormals(FVector::UpVector, Up) * FQuat(FVector::UpVector, It.number * 1.7);
			Slicks.Put(FTransform(Lies, DHConvert::Position(Under.point) + Up * 0.6, FVector(Size, Size, 1.0)));
			break;
		}
		}
	}
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		const FTransform Home = Cars[i]->GetActorTransform();
		const dh::port::Arcade::Car& It = All[i];
		if (It.is(Effect::Armor))
		{
			Plates.Put(FTransform(DHBody::MeshTurn, FVector(0.0, 0.0, -4.0), FVector(Halves[i].Y / 100.0, Halves[i].X / 270.0, 1.0)) * Home);
		}
		if (It.is(Effect::Nitro))
		{
			const float Burn = float(FMath::Clamp(It.left[size_t(Effect::Nitro)] * 3.0, 0.0, 1.0));
			for (const double Side : {-1.0, 1.0})
			{
				const float Lick = Flicker * (0.9f + 0.1f * FMath::Sin(Clock * 90.0f + float(Side)));
				Flames.Put(FTransform(DHBody::MeshTurn, FVector(-Halves[i].X + 8.0, 45.0 * Side, -18.0), FVector(1.0, 0.75 + 0.35 * Lick, 1.0) * (0.4 + 0.6 * Burn)) * Home, NitroBlue, 30.0f * Burn * Lick, float(i) * 0.31f + float(Side) * 0.1f, 1.0f);
			}
			Light(Home.TransformPosition(FVector(-Halves[i].X - 90.0, 0.0, 10.0)), NitroBlue, 260.0f * Burn * Flicker);
		}
		if (It.is(Effect::Hooked) && Cars.IsValidIndex(It.hooked))
		{
			// From nose to tail, a metre at a time, hanging through a little.
			const FTransform Other = Cars[It.hooked]->GetActorTransform();
			const FVector From = Home.TransformPosition(FVector(Halves[i].X - 10.0, 0.0, 0.0)), To = Other.TransformPosition(FVector(-Halves[It.hooked].X + 10.0, 0.0, 0.0));
			const double Long = FVector::Dist(From, To);
			const int32 Count = FMath::Clamp(FMath::RoundToInt(Long / 100.0), 1, 100);
			const auto Spot = [&](int32 k) {
				const double Share = double(k) / Count;
				return FMath::Lerp(From, To, Share) - FVector(0.0, 0.0, 4.0 * Share * (1.0 - Share) * FMath::Min(Long * 0.015, 30.0));
			};
			for (int32 k = 0; k < Count; ++k)
			{
				const FVector A = Spot(k), B = Spot(k + 1);
				Cables.Put(FTransform(FRotationMatrix::MakeFromZX(B - A, FVector::UpVector).ToQuat(), A, FVector(1.0, 1.0, FVector::Dist(A, B) / 100.0)));
			}
		}
	}
	for (int32 i = LightsUsed; i < Lights.Num(); ++i)
	{
		Lights[i]->SetVisibility(false);
	}
	for (FBatch* Each : {&Crates, &Wrenches, &Tires, &Bombs, &Slicks, &Plates, &Cables, &Flames, &Blasts})
	{
		Each->Draw();
	}

	Mine_ = All[size_t(Field->Me)];
	const bool bOpening = Mine_.has != Loot::None && Mine_.opening > 0.0;
	const Loot Now = !bOpening ? Mine_.has : static_cast<Loot>(1 + int32(Mine_.opening * 14.0) % (int32(Loot::Count) - 1));
	if (bOpening && Now != Shown_)
	{
		Sound->Play("item_tick", {}, -8.0, INDEX_NONE, true);
	}
	if (bWasOpening && !bOpening && Mine_.has != Loot::None)
	{
		Sound->Play("item_got_it", {}, -4.0, INDEX_NONE, true);
	}
	bWasOpening = bOpening;
	Shown_ = Now;
}

FString ADHArcade::Tally() const
{
	return FString::Printf(TEXT("arcade: %d crates smashed, %d things thrown, %d of them ended, %d effects, %d bits of news\n"),
		Counts[ArcadeEvent::Crate], Counts[ArcadeEvent::Appear], Counts[ArcadeEvent::End], Counts[ArcadeEvent::Start], Counts[ArcadeEvent::Told]);
}
