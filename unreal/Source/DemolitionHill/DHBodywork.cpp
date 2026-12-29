// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHBodywork.h"

#include <algorithm>
#include <string_view>

#include "Async/ParallelFor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "StaticMeshResources.h"

#include "DHBody.h"
#include "DHConvert.h"
#include "DHCrashes.h"
#include "DHMods.h"
#include "DHSettings.h"
#include "DemolitionHill.h"

using dh::damage::Float3;
using dh::port::Vec3;

namespace
{
	using DHBody::MeshTurn;
	constexpr int32 MostDebris = 48;  // from all cars
	constexpr double ShowBudget = 0.002;  // s in one frame, all cars together
	constexpr double WarmsUp = 2.0;       // s
	constexpr double FoldsIn = 0.075;     // s, about as long as the crash itself takes

	/** How much of the way a dent still has to go: quick at first, as the car is. */
	double ToGo(double Folding) { return FMath::Square(FMath::Max(1.0 - Folding / FoldsIn, 0.0)); }

	constexpr float SootsIn = 14.0f;      // s, an engine that burns as badly as it can

	Float3 ToCar(const FVector3f& V, float Scale) { return {V.X * Scale, V.Z * Scale, V.Y * Scale}; }
	FVector ToMesh(const Float3& V, double Scale) { return FVector(V.x, V.z, V.y) * Scale; }

	TSharedPtr<const FDHPartShape> ReadShape(const UStaticMesh* From)
	{
		static TMap<FName, TSharedPtr<const FDHPartShape>> Known;
		// One that's stretched comes and goes, each time with another number behind the same name.
		const FName Name = From->HasAnyFlags(RF_Transient) ? FName(From->GetFName(), 0) : From->GetFName();
		if (const TSharedPtr<const FDHPartShape>* Found = Known.Find(Name))
		{
			return *Found;
		}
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
		const TSharedRef<FDHPartShape> Shape = MakeShared<FDHPartShape>();
		std::vector<Float3> Points, Normals;
		std::vector<int> Triangles;
		// Metal needs corners to fold at. A Deck and the lowest quality make do with
		// those there are, and windows only crack.
		const bool bFiner = !UDHUserSettings::OnDeck() && UDHUserSettings::Get()->Levels().ShadingQuality > 0 && !From->GetName().Contains(TEXT("_Glass"));
		// Sections may share vertices; give each its own run of them.
		for (const FStaticMeshSection& Section : Lod.Sections)
		{
			FDHPartShape::FSection& Mine = Shape->Sections.AddDefaulted_GetRef();
			Mine.First = int32(Points.size());
			Mine.Slot = Section.MaterialIndex;
			const FString Slot = From->GetStaticMaterials()[Section.MaterialIndex].MaterialSlotName.ToString();
			Mine.bGlass = Slot.StartsWith(TEXT("Lamps"));  // that breaks where it's hit; windows are Panes
			TMap<uint32, int32> Placed;
			std::vector<Float3> Its, Facing;
			std::vector<int> Corners;
			Corners.reserve(Section.NumTriangles * 3);
			for (uint32 i = 0; i < Section.NumTriangles * 3; ++i)
			{
				const uint32 Corner = Indices[Section.FirstIndex + i];
				int32* At = Placed.Find(Corner);
				if (!At)
				{
					At = &Placed.Add(Corner, Placed.Num());
					Its.push_back(ToCar(Positions.VertexPosition(Corner), 0.01f));
					Facing.push_back(ToCar(FVector3f(Rest.VertexTangentZ(Corner)), 1.0f));
					Shape->UVs.Add(FVector2D(Rest.GetVertexUV(Corner, 0)));
					Shape->Colors.Add(Colors.GetNumVertices() > Corner ? Colors.VertexColor(Corner) : FColor::White);
				}
				Corners.push_back(*At);
			}
			if (bFiner && !Slot.StartsWith(TEXT("Seats")))
			{
				for (const dh::port::Midway& New : dh::port::refine(Its, Facing, Corners))
				{
					const int32 A = Mine.First + New.a, B = Mine.First + New.b;
					const FVector2D UV = (Shape->UVs[A] + Shape->UVs[B]) * 0.5;
					const FColor One = Shape->Colors[A], Other = Shape->Colors[B];
					Shape->UVs.Add(UV);
					Shape->Colors.Add(FColor(uint8((One.R + Other.R) / 2), uint8((One.G + Other.G) / 2), uint8((One.B + Other.B) / 2), uint8((One.A + Other.A) / 2)));
				}
			}
			Points.insert(Points.end(), Its.begin(), Its.end());
			Normals.insert(Normals.end(), Facing.begin(), Facing.end());
			for (const int Corner : Corners)
			{
				Mine.Triangles.Add(Corner);
				Triangles.push_back(Mine.First + Corner);
			}
			Mine.Count = int32(Points.size()) - Mine.First;
		}
		Shape->Sheet = std::make_shared<const dh::port::SheetShape>(std::move(Points), std::move(Normals), Triangles);
		Known.Add(Name, Shape);
		return Shape;
	}
}

ADHDebris::ADHDebris()
{
	Hull = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Hull"));
	RootComponent = Hull;
	Hull->bUseComplexAsSimpleCollision = false;
	// It lies on the ground and against the walls. Cars go through it, and FDHContacts::Kick has it fly.
	Hull->SetCollisionObjectType(ECC_Destructible);
	Hull->SetCollisionResponseToAllChannels(ECR_Ignore);
	Hull->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Hull->SetCollisionResponseToChannel(FDHCrashes::Wall, ECR_Block);
	Hull->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Hull->SetUseCCD(true);
}

void ADHDebris::Take(UPrimitiveComponent* Part, const TArray<FVector>& Points, const FVector& Velocity, const FVector& Spin)
{
	const FBox Bounds(Points);
	const FVector Middle = Bounds.GetCenter();
	const FTransform At = Part->GetComponentTransform();
	SetActorTransform(FTransform(At.GetRotation(), At.TransformPosition(Middle)));
	// The corners furthest out each way are enough of a shape, a little
	// thicker than sheet metal so that it can't slip through the ground.
	TArray<FVector> Corners;
	for (int32 x = -1; x <= 1; ++x)
	{
		for (int32 y = -1; y <= 1; ++y)
		{
			for (int32 z = -1; z <= 1; ++z)
			{
				const FVector Way = FVector(x, y, z).GetSafeNormal();
				if (Way.IsZero())
				{
					continue;
				}
				const FVector* Furthest = &Points[0];
				for (const FVector& Point : Points)
				{
					Furthest = (Point | Way) > (*Furthest | Way) ? &Point : Furthest;
				}
				Corners.Add(*Furthest - Middle + Way * 1.0);
			}
		}
	}
	Hull->AddCollisionConvexMesh(Corners);
	Part->AttachToComponent(Hull, FAttachmentTransformRules::KeepWorldTransform);
	Hull->SetSimulatePhysics(true);
	// Steel: some 8 kg for a bumper, a few hundred grams for a mirror.
	const FVector Size = Bounds.GetSize() * 0.01;
	Hull->SetMassOverrideInKg(NAME_None, FMath::Clamp(Size.X * Size.Y * Size.Z * 50.0, 0.3, 14.0), true);
	Hull->SetLinearDamping(0.1f);
	Hull->SetAngularDamping(0.6f);
	Hull->SetPhysicsLinearVelocity(Velocity);
	Hull->SetPhysicsAngularVelocityInRadians(Spin);
}

FDHPart* UDHBodywork::AddPart(const dh::port::CarSetup& Car, const FString& Name, int32 Piece, bool bBends)
{
	const bool bGlass = Name.EndsWith(TEXT("_Glass"));
	UStaticMesh* From = DHBody::Mesh(Car, Name, Piece == INDEX_NONE && bBends && !bGlass);
	return From ? &AddPart(From, Piece, bBends, bGlass) : nullptr;
}

FDHPart& UDHBodywork::AddPart(UStaticMesh* From, int32 Piece, bool bBends, bool bGlass)
{
	FDHPart& Part = Parts.AddDefaulted_GetRef();
	Part.Piece = Piece;
	Part.Whole = NewObject<UStaticMeshComponent>(GetOwner());
	Part.Whole->SetupAttachment(this);
	Part.Whole->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part.Whole->SetRelativeRotation(MeshTurn);
	Part.Whole->SetStaticMesh(From);
	for (int32 Slot = 0; Slot < Part.Whole->GetNumMaterials(); ++Slot)
	{
		Part.Skins.Add(Skins.Add_GetRef(Part.Whole->CreateDynamicMaterialInstance(Slot)));
	}
	if (bGlass)
	{
		Part.Whole->SetCastShadow(false);
		Part.Whole->SetVisibleInRayTracing(false);
	}
	// Only a dented copy has anything to fold.
	Part.Whole->SetEvaluateWorldPositionOffset(false);
	Part.Whole->RegisterComponent();
	if (bBends)
	{
		Part.Shape = ReadShape(From);
	}
	return Part;
}

void UDHBodywork::AddWindows(const dh::port::CarSetup& Car, const FString& Name, int32 Piece, bool bBreaks, uint32 Seed)
{
	FDHPart* Part = AddPart(Car, Name, Piece, bBreaks);
	if (Part && Part->Shape)
	{
		Part->Panes = MakeShared<dh::port::Glazing>(*Part->Shape->Sheet, Seed);
	}
}

void UDHBodywork::Build(const dh::port::CarSetup& Car, int32 Style, uint32 Seed, int32 Number)
{
	Dice.Initialize(int32(Seed));
	Wreck = dh::port::Wreck(Car, static_cast<dh::port::BodyStyle>(Style), Seed);
	Parts.Reserve(int32(Wreck.pieces().size()) + 4);
	AddPart(Car, FString(), INDEX_NONE, !Car.indestructible);
	if (Parts.Num())
	{
		constexpr double Lowest = -0.55;  // m, where the paint jobs' sides begin
		const double Top = Parts[0].Whole->GetStaticMesh()->GetBoundingBox().Max.Z * 0.01;
		Place = FLinearColor(float(Car.lower.size.z), float(Top), float(Top - Lowest), float(Car.lower.size.x));
	}
	AddPart(Car, TEXT("_Inside"), INDEX_NONE, false);
	for (int32 i = 0; i < int32(Wreck.pieces().size()); ++i)
	{
		AddPart(Car, FString(TEXT("_")) + UTF8_TO_TCHAR(Wreck.pieces()[i].spec.name), i, true);
	}
	// After all that, so that a piece itself is found before its windows and what's on it.
	for (const dh::port::GearOn& On : dh::port::gear_on(Car))
	{
		UStaticMesh* From = DHBody::GearMesh(Car, On, Number);
		const std::vector<dh::port::Wreck::Piece>& Pieces = Wreck.pieces();
		const std::string_view With = On.rides ? On.rides : On.own;
		const auto Its = std::find_if(Pieces.begin(), Pieces.end(), [With](const dh::port::Wreck::Piece& Each) { return With == Each.spec.name; });
		if (From)
		{
			AddPart(From, Its == Pieces.end() ? INDEX_NONE : int32(Its - Pieces.begin()), true, false).bGear = true;
		}
	}
	AddWindows(Car, TEXT("_Glass"), INDEX_NONE, !Car.indestructible, Seed);
	for (int32 i = 0; i < int32(Wreck.pieces().size()); ++i)
	{
		AddWindows(Car, FString(TEXT("_")) + UTF8_TO_TCHAR(Wreck.pieces()[i].spec.name) + TEXT("_Glass"), i, true, Seed + 1);
	}
	WarmUp();
}

void UDHBodywork::WarmUp()
{
	constexpr double Size = 0.1;  // cm
	Warming = NewObject<UProceduralMeshComponent>(GetOwner());
	Warming->SetupAttachment(this);
	Warming->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Warming->SetRelativeLocation(FVector(0.0, 0.0, 20.0));  // under the seats
	Warming->SetBoundsScale(2000.0f);  // or it's too small to be drawn at all
	const TArray<FVector> Corners = {FVector::ZeroVector, FVector(Size, 0.0, 0.0), FVector(0.0, Size, 0.0)};
	const TArray<FVector> Up = {FVector::UpVector, FVector::UpVector, FVector::UpVector};
	const TArray<FVector2D> At = {FVector2D::ZeroVector, FVector2D(1.0, 0.0), FVector2D(0.0, 1.0)};
	const TArray<FVector2D> Still = {FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector};
	const TArray<FColor> White = {FColor::White, FColor::White, FColor::White};
	TSet<UMaterialInterface*> Seen;
	for (const FDHPart& Part : Parts)
	{
		for (int32 Slot = 0; Part.Shape && Slot < Part.Whole->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Skin = Part.Whole->GetMaterial(Slot);
			bool bSeen = !Skin;
			if (Skin)
			{
				Seen.Add(Skin->GetMaterial(), &bSeen);
			}
			if (!bSeen)
			{
				const int32 Section = Warming->GetNumSections();
				Warming->CreateMeshSection(Section, Corners, {0, 1, 2}, Up, At, At, Still, Still, White, TArray<FProcMeshTangent>(), false);
				Warming->SetMaterial(Section, Skin);
			}
		}
	}
	Warming->RegisterComponent();
}

int32 UDHBodywork::PanesLost() const
{
	int32 Count = 0;
	for (const FDHPart& Part : Parts)
	{
		if (Part.Panes)
		{
			for (const dh::port::Glazing::Pane& Pane : Part.Panes->panes())
			{
				Count += Pane.state == dh::port::Glazing::State::Gone;
			}
		}
	}
	return Count;
}

bool UDHBodywork::Open(const Vec3& At) const
{
	bool bOpen = false;
	double Nearest = TNumericLimits<double>::Max();
	for (const FDHPart& Part : Parts)
	{
		const int Index = Part.Panes ? Part.Panes->nearest(At) : -1;
		if (Index < 0)
		{
			continue;
		}
		const dh::port::Glazing::Pane& Pane = Part.Panes->panes()[Index];
		const double Away = (Pane.middle - At).length();
		if (Away < Nearest)
		{
			Nearest = Away;
			bOpen = Pane.state == dh::port::Glazing::State::Gone || (Part.Piece != INDEX_NONE && Wreck.pieces()[Part.Piece].state == dh::port::Wreck::State::Gone);
		}
	}
	return bOpen;
}

void UDHBodywork::Smash()
{
	for (FDHPart& Part : Parts)
	{
		if (Part.Panes)
		{
			Shatter(Part, Part.Panes->smash(), {}, nullptr);
		}
	}
}

void UDHBodywork::Shatter(FDHPart& Part, const std::vector<int>& Which, const dh::port::SprayCar& Trace, dh::port::Spray* Spray)
{
	for (const int Index : Which)
	{
		const dh::port::Glazing::Pane& Pane = Part.Panes->panes()[Index];
		Part.bPanesChanged = true;
		Broken.push_back(Pane.middle);
		if (!Spray || Pane.state != dh::port::Glazing::State::Gone)
		{
			continue;
		}
		// Where the metal took it, as far as that's been worked out.
		const std::vector<Float3>& Now = Part.Metal && !Part.bWorking ? Part.Metal->points() : Part.Shape->Sheet->points;
		std::vector<Vec3> Corners;
		Corners.reserve(Pane.corners.size());
		for (const int Corner : Pane.corners)
		{
			const Float3& At = Now[Corner];
			Corners.push_back(Trace.pose.to_world({At.x, At.y, At.z}));
		}
		Spray->shatter(Corners, Trace.velocity);
	}
}

void UDHBodywork::Paint(const FLinearColor& Color)
{
	for (const FDHPart& Part : Parts)
	{
		const TArray<FName> Slots = Part.Whole->GetMaterialSlotNames();
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			UMaterialInstanceDynamic* Coat = Cast<UMaterialInstanceDynamic>(Part.Whole->GetMaterial(Slot));
			if (Coat && Slots[Slot].ToString().StartsWith(TEXT("Paint")))
			{
				Coat->SetVectorParameterValue(TEXT("Tint"), Color);
			}
		}
	}
}

void UDHBodywork::Decorate(int32 Job, int32 Number)
{
	const auto Put = [this](const FLinearColor& Where) {
		for (const FDHPart& Part : Parts)
		{
			for (int32 Slot = 0; !Part.bGear && Slot < Part.Skins.Num(); ++Slot)
			{
				UMaterialInstanceDynamic* Skin = Part.Skins[Slot];
				if (Skin && Art)
				{
					Skin->SetTextureParameterValue(TEXT("Art"), Art);
				}
				if (Skin)
				{
					Skin->SetVectorParameterValue(TEXT("Place"), Where);
				}
			}
		}
	};
	const int32 Which = ++Wearing;
	if (!dh::port::paint_job(Job))
	{
		Put(FLinearColor::Transparent);
		return;
	}
	DHMods::Draw(Job, Number, [Put, Which, Weak = TWeakObjectPtr<UDHBodywork>(this)](UTexture2D* Sheet) {
		UDHBodywork* Still = Weak.Get();
		if (Still && Still->Wearing == Which)
		{
			Still->Art = Sheet;
			Put(Still->Place);
		}
	});
}

void UDHBodywork::Dirty(const FLinearColor& Dirt)
{
	for (UMaterialInstanceDynamic* Skin : Skins)
	{
		if (Skin)
		{
			Skin->SetVectorParameterValue(TEXT("Dirt"), Dirt);
		}
	}
}

TArray<FVector> UDHBodywork::FindLamps(bool bBehind)
{
	FVector Sum[2] = {FVector::ZeroVector, FVector::ZeroVector};
	int32 Count[2] = {0, 0}, Most[2] = {0, 0};
	for (const FDHPart& Part : Parts)
	{
		if (Part.bGear)
		{
			continue;
		}
		const int32 Before[2] = {Count[0], Count[1]};
		const TSharedPtr<const FDHPartShape> Shape = Part.Shape ? Part.Shape : ReadShape(Part.Whole->GetStaticMesh());
		for (const FDHPartShape::FSection& Section : Shape->Sections)
		{
			for (int32 i = Section.First; Section.bGlass && i < Section.First + Section.Count; ++i)
			{
				const FColor& Color = Shape->Colors[i];
				const Float3& At = Shape->Sheet->points[i];
				if (Color.A > 50 && (bBehind ? At.z > 1.0f : FMath::Min3(Color.R, Color.G, Color.B) > 90 && At.z < -1.0f) && FMath::Abs(At.x) > 0.2f)
				{
					const int32 Side = At.x < 0.0f ? 0 : 1;
					Sum[Side] += FVector(-At.z, At.x, At.y) * 100.0;
					++Count[Side];
				}
			}
		}
		for (int32 Side = 0; Side < 2 && !bBehind; ++Side)
		{
			if (Count[Side] - Before[Side] > Most[Side])
			{
				Most[Side] = Count[Side] - Before[Side];
				LampPieces[Side] = Part.Piece;
			}
		}
	}
	if (Count[0] == 0 || Count[1] == 0)
	{
		return {};
	}
	return {Sum[0] / Count[0], Sum[1] / Count[1]};
}

bool UDHBodywork::Wired(int32 Side) const
{
	const int32 Piece = LampPieces[Side];
	return Piece == INDEX_NONE || Wreck.pieces()[Piece].state != dh::port::Wreck::State::Gone;
}

void UDHBodywork::Shine(const FLinearColor& Burn)
{
	Burning = Burn;
	for (const FDHPart& Part : Parts)
	{
		// Off the car, its wires are torn.
		const bool bGone = Part.Piece != INDEX_NONE && Wreck.pieces()[Part.Piece].state == dh::port::Wreck::State::Gone;
		for (int32 Slot = 0; Slot < Part.Whole->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInstanceDynamic* Skin = Cast<UMaterialInstanceDynamic>(Part.Whole->GetMaterial(Slot)))
			{
				Skin->SetVectorParameterValue(TEXT("Burn"), bGone ? FLinearColor::Transparent : Part.bGear ? FLinearColor::White : Burn);
			}
		}
	}
}

void UDHBodywork::Touch(uint64 Other, const FVector& At, const FVector& Push, double Impulse)
{
	const FTransform Car = GetComponentTransform();
	const Vec3 Point = DHConvert::Position(Car.InverseTransformPositionNoScale(At));
	Vec3 Into = DHConvert::Direction(Car.InverseTransformVectorNoScale(Push));
	// Always from the outside in.
	const Vec3 Middle{0.0, 0.0, FMath::Clamp(Point.z, -1.5, 1.5)};
	if (Into.dot(Middle - Point) < 0.0)
	{
		Into = -Into;
	}
	Wreck.touch(Other, Point, Into, Impulse);
}

void UDHBodywork::Step(float DeltaSeconds, const dh::port::SprayCar& Trace, dh::port::Spray* Spray)
{
	double Ground = -0.75;
	for (const dh::port::WheelTrace& Wheel : Trace.wheels)
	{
		if (Wheel.down)
		{
			Ground = FMath::Min(Ground, Trace.pose.to_local_direction(Wheel.at - Trace.pose.origin).y);
		}
	}
	Blacken(DeltaSeconds, Trace.burning);
	Broken.clear();
	Wreck.step(DeltaSeconds, Trace.pose, Trace.velocity, Trace.speed, Ground);
	for (const dh::port::Impact& Impact : Wreck.impacts())
	{
		++Knocks;
		Hardest = FMath::Max(Hardest, Impact.impulse);
		if (Spray)
		{
			Spray->crash(Trace.pose.to_world(Impact.point), Trace.pose.turn(-Impact.push), Trace.velocity, Impact.impulse, Impact.damage);
		}
		dh::port::Dent Dent;
		if (dh::port::dent_from(Impact, Dent))
		{
			for (FDHPart& Part : Parts)
			{
				const bool bGone = Part.Piece != INDEX_NONE && Wreck.pieces()[Part.Piece].state == dh::port::Wreck::State::Gone;
				if (Part.Shape && !bGone)
				{
					Part.Waiting.push_back(Dent);
					if (Part.Panes)
					{
						Shatter(Part, Part.Panes->hit(Impact), Trace, Spray);
					}
				}
			}
		}
	}
	if (Spray)
	{
		for (const Vec3& At : Wreck.dragging())
		{
			Spray->drag(Trace.pose.to_world(At), Trace.velocity);
		}
	}
	Warmed += DeltaSeconds;
	if (Warming && Warmed > WarmsUp)
	{
		Warming->DestroyComponent();
		Warming = nullptr;
	}
	for (FDHPart& Part : Parts)
	{
		Fold(Part, DeltaSeconds);
		Bend(Part);
		if (Part.Piece == INDEX_NONE)
		{
			continue;
		}
		const dh::port::Wreck::Piece& Piece = Wreck.pieces()[Part.Piece];
		if (Piece.state == dh::port::Wreck::State::Dangling)
		{
			const FTransform At = DHConvert::Transform(Piece.pose());
			for (USceneComponent* Shown : {static_cast<USceneComponent*>(Part.Whole), static_cast<USceneComponent*>(Part.Bent)})
			{
				if (Shown)
				{
					Shown->SetRelativeLocationAndRotation(At.GetLocation(), At.GetRotation() * MeshTurn);
				}
			}
		}
	}
	for (const int Index : Wreck.broken_off())
	{
		FDHPart* const First = Parts.FindByPredicate([Index](const FDHPart& P) { return P.Piece == Index; });
		ADHDebris* const Fallen = First ? BreakOff(*First, Trace) : nullptr;
		for (FDHPart& Part : Parts)
		{
			if (Part.Piece == Index && Part.bGear && &Part != First)
			{
				Settle(Part);
				(Part.Bent ? static_cast<UPrimitiveComponent*>(Part.Bent) : static_cast<UPrimitiveComponent*>(Part.Whole))->AttachToComponent(Fallen->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
			}
			if (Part.Piece == Index && Part.Panes)
			{
				Shatter(Part, Part.Panes->smash(), Trace, Spray);
				Bend(Part);
			}
		}
	}
	if (!Wreck.broken_off().empty())
	{
		Shine(Burning);
	}
}

void UDHBodywork::Blacken(float DeltaSeconds, double Burns)
{
	constexpr float Noticed = 0.02f;
	Soot = FMath::Min(Soot + float(Burns) * DeltaSeconds / SootsIn, 1.0f);
	if (Soot - SootShown < Noticed)
	{
		return;
	}
	SootShown = Soot;
	for (UMaterialInstanceDynamic* Skin : Skins)
	{
		if (Skin)
		{
			Skin->SetScalarParameterValue(TEXT("Soot"), Soot);
		}
	}
}

void UDHBodywork::Fold(FDHPart& Part, double DeltaSeconds)
{
	if (Part.Folding >= FoldsIn)
	{
		return;
	}
	Part.Folding += DeltaSeconds;
	for (UMaterialInstanceDynamic* Skin : Part.Skins)
	{
		if (Skin)
		{
			Skin->SetScalarParameterValue(TEXT("Folding"), float(ToGo(Part.Folding)));
		}
	}
}

/** Works out new dents beside the game, and shows them when they're ready. */
void UDHBodywork::Bend(FDHPart& Part)
{
	if (Part.bWorking)
	{
		static uint64 Frame = 0;
		static double Spent = 0.0;
		if (Frame != GFrameCounter)
		{
			Frame = GFrameCounter;
			Spent = 0.0;
		}
		// A pile-up shows over the next few frames in place of stopping one.
		if (!Part.Work.IsCompleted() || Spent > ShowBudget)
		{
			return;
		}
		const double From = FPlatformTime::Seconds();
		Part.bWorking = false;
		if (Part.Work.GetResult())
		{
			Show(Part);
		}
		Spent += FPlatformTime::Seconds() - From;
	}
	if (!Part.Metal && (Part.bPanesChanged || !Part.Waiting.empty()))
	{
		Part.Metal = MakeShared<dh::port::Sheet>(Part.Shape->Sheet);
	}
	if (Part.bPanesChanged)
	{
		Show(Part);
	}
	if (Part.Waiting.empty())
	{
		return;
	}
	Part.bWorking = true;
	Part.Work = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Metal = Part.Metal, Dents = MoveTemp(Part.Waiting)] { return Metal->take(Dents); });
	Part.Waiting.clear();
}

void UDHBodywork::Show(FDHPart& Part)
{
	const bool bNew = !Part.Bent;
	if (bNew)
	{
		Part.Bent = NewObject<UProceduralMeshComponent>(GetOwner());
		Part.Bent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part.Bent->SetupAttachment(Part.Whole->GetAttachParent());
		Part.Bent->SetRelativeTransform(Part.Whole->GetRelativeTransform());
		if (Part.Panes)
		{
			Part.Bent->SetCastShadow(false);
			Part.Bent->SetVisibleInRayTracing(false);
		}
	}
	Part.bPanesChanged = false;
	const dh::port::Sheet& Metal = *Part.Metal;
	const int32 Total = int32(Metal.points().size());
	const float Left = float(ToGo(Part.Folding));
	if (bNew)
	{
		Part.Behind.Init(FVector3f::ZeroVector, Total);
		Part.Going.SetNumUninitialized(Total);
		for (int32 i = 0; i < Total; ++i)
		{
			Part.Going[i] = FVector3f(ToMesh(Part.Shape->Sheet->points[i], 100.0));
		}
	}
	for (int32 s = 0; s < Part.Shape->Sections.Num(); ++s)
	{
		const FDHPartShape::FSection& Section = Part.Shape->Sections[s];
		TArray<FVector> Points, Normals;
		TArray<FVector2D> UVs, Hurt, Behind, Below;
		TArray<FColor> Colors;
		Points.SetNumUninitialized(Section.Count);
		Normals.SetNumUninitialized(Section.Count);
		Hurt.SetNumUninitialized(Section.Count);
		Behind.SetNumUninitialized(Section.Count);
		Below.SetNumUninitialized(Section.Count);
		UVs.Append(&Part.Shape->UVs[Section.First], Section.Count);
		Colors.Append(&Part.Shape->Colors[Section.First], Section.Count);
		// Tens of thousands of them, and the frame waits.
		constexpr int32 AtOnce = 2048;
		ParallelFor(TEXT("DHBodywork"), Section.Count, AtOnce, [&](int32 i)
		{
			const int32 At = Section.First + i;
			Points[i] = ToMesh(Metal.points()[At], 100.0);
			Normals[i] = ToMesh(Metal.normals()[At], 1.0);
			Hurt[i] = FVector2D(Metal.mask()[At * 4], Metal.mask()[At * 4 + 1]) / 255.0;
			if (Section.bGlass && Metal.shattered()[At])
			{
				Colors[i] = FColor(6, 6, 7, 0);
			}
			if (Part.Panes)
			{
				// Gone is all of it in one spot; cracked is how badly, and where from.
				const int Pane = Part.Panes->pane_of(At);
				const dh::port::Glazing::Pane& Its = Part.Panes->panes()[Pane];
				if (Its.state == dh::port::Glazing::State::Gone)
				{
					Points[i] = ToMesh(Metal.points()[Its.corners[0]], 100.0);
				}
				const std::array<double, 2> From = Part.Panes->from_crack(At);
				Hurt[i] = FVector2D(From[0], From[1]);
				Colors[i] = FColor(uint8(FMath::RoundToInt(Part.Panes->cracked(Pane) * 255.0)), 0, 0, 255);
			}
			const FVector3f To(Points[i]);
			const bool bGone = Part.Panes && Part.Panes->panes()[Part.Panes->pane_of(At)].state == dh::port::Glazing::State::Gone;
			Part.Behind[At] = bGone || Part.bAtOnce ? FVector3f::ZeroVector : Part.Going[At] + Part.Behind[At] * Left - To;
			Part.Going[At] = To;
			Behind[i] = FVector2D(Part.Behind[At].X, Part.Behind[At].Y);
			Below[i] = FVector2D(Part.Behind[At].Z, Metal.mask()[At * 4 + 2] / 255.0);  // and how sharply it's folded
		});
		if (bNew)
		{
			Part.Bent->CreateMeshSection(s, Points, Section.Triangles, Normals, UVs, Hurt, Behind, Below, Colors, TArray<FProcMeshTangent>(), false);
			UMaterialInstanceDynamic* Skin = Cast<UMaterialInstanceDynamic>(Part.Whole->GetMaterial(Section.Slot));
			Part.Bent->SetMaterial(s, Part.Whole->GetMaterial(Section.Slot));
			if (Skin)
			{
				Skin->SetScalarParameterValue(TEXT("Worn"), 1.0f);
			}
		}
		else
		{
			Part.Bent->UpdateMeshSection(s, Points, Normals, UVs, Hurt, Behind, Below, Colors, TArray<FProcMeshTangent>());
		}
	}
	Part.Folding = Part.bAtOnce ? 1e9 : 0.0;
	Part.bAtOnce = false;
	Fold(Part, 0.0);
	if (bNew)
	{
		Part.Bent->RegisterComponent();
		Part.Whole->SetVisibility(false);
	}
}

void UDHBodywork::Settle(FDHPart& Part)
{
	if (Part.bWorking)
	{
		Part.Work.Wait();
		Part.bWorking = false;
		if (Part.Work.GetResult())
		{
			Show(Part);
		}
	}
	Part.Waiting.clear();
}

ADHDebris* UDHBodywork::BreakOff(FDHPart& Part, const dh::port::SprayCar& Trace)
{
	++Lost;
	// It keeps the shape the last hit gave it.
	Settle(Part);
	const dh::port::PieceSpec& Spec = Wreck.pieces()[Part.Piece].spec;
	const Vec3 Out = Trace.pose.turn(Vec3{Spec.hinge.x, 0.0, Spec.hinge.z}.normalized());
	const Vec3 Speed = Trace.velocity + Out * Dice.FRandRange(1.0f, 2.5f) + Vec3{0.0, Dice.FRandRange(0.5f, 1.5f), 0.0};
	UPrimitiveComponent* Shown = Part.Bent ? static_cast<UPrimitiveComponent*>(Part.Bent) : static_cast<UPrimitiveComponent*>(Part.Whole);
	const std::vector<Float3>& Corners = Part.Metal ? Part.Metal->points() : Part.Shape->Sheet->points;
	TArray<FVector> Points;
	Points.Reserve(int32(Corners.size()));
	for (const Float3& Corner : Corners)
	{
		Points.Add(ToMesh(Corner, 100.0));
	}
	ADHDebris* Fallen = GetWorld()->SpawnActor<ADHDebris>();
	Fallen->Take(Shown, Points, DHConvert::Position(Speed), Dice.VRand() * Dice.FRandRange(1.0f, 6.0f));
	Debris.Add(Fallen);

	// The oldest go first.
	static TArray<TWeakObjectPtr<ADHDebris>> All;
	All.RemoveAll([](const TWeakObjectPtr<ADHDebris>& Old) { return !Old.IsValid(); });
	All.Add(Fallen);
	while (All.Num() > MostDebris)
	{
		for (USceneComponent* Child : TArray<USceneComponent*>(All[0]->GetRootComponent()->GetAttachChildren()))
		{
			Child->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
			Child->SetVisibility(false);
		}
		All[0]->Destroy();
		All.RemoveAt(0);
	}
	return Fallen;
}

bool UDHBodywork::CatchUp(uint8 Repairs)
{
	const int8 Behind = int8(Repairs - RepairsDone);
	if (Behind > 0)
	{
		Repair();
		RepairsDone = Repairs;
	}
	return Behind >= 0;
}

void UDHBodywork::Tell(const dh::port::KnockNews& Knock)
{
	if (CatchUp(Knock.repairs))
	{
		Wreck.tell(Knock.impact);
		Wreck.tell(Knock.health);
	}
}

void UDHBodywork::Tell(uint8 Repairs, const dh::port::Health& Health)
{
	if (CatchUp(Repairs))
	{
		Wreck.tell(Health);
	}
}

void UDHBodywork::Wear(const dh::port::Wear& Was)
{
	Repair();
	Wreck.wear(Was);
	std::vector<dh::port::Dent> Dents;
	for (const dh::port::Impact& Mark : Was.marks)
	{
		dh::port::Dent Dent;
		if (dh::port::dent_from(Mark, Dent))
		{
			Dents.push_back(Dent);
		}
	}
	for (FDHPart& Part : Parts)
	{
		if (Part.Piece != INDEX_NONE && Wreck.pieces()[Part.Piece].state == dh::port::Wreck::State::Gone)
		{
			Part.Whole->SetVisibility(false);
			continue;
		}
		if (!Part.Shape || Dents.empty())
		{
			continue;
		}
		Part.Waiting = Dents;
		Part.bAtOnce = true;
		if (Part.Panes)
		{
			for (const dh::port::Impact& Mark : Was.marks)
			{
				Part.Panes->hit(Mark);
			}
		}
	}
	Shine(Burning);
}

void UDHBodywork::Repair()
{
	++RepairsDone;
	Wreck.repair();
	for (FDHPart& Part : Parts)
	{
		if (Part.bWorking)
		{
			Part.Work.Wait();
			Part.bWorking = false;
		}
		Part.Waiting.clear();
		Part.Metal.Reset();
		Part.Folding = 1e9;
		Part.bAtOnce = false;
		if (Part.Panes)
		{
			Part.Panes->repair();
			Part.bPanesChanged = false;
		}
		if (Part.Bent)
		{
			Part.Bent->DestroyComponent();
			Part.Bent = nullptr;
		}
		Part.Whole->AttachToComponent(this, FAttachmentTransformRules::KeepRelativeTransform);
		Part.Whole->SetRelativeTransform(FTransform(MeshTurn));
		Part.Whole->SetVisibility(true);
	}
	Soot = SootShown = 0.0f;
	for (UMaterialInstanceDynamic* Skin : Skins)
	{
		if (Skin)
		{
			Skin->SetScalarParameterValue(TEXT("Soot"), 0.0f);
			Skin->SetScalarParameterValue(TEXT("Worn"), 0.0f);
			Skin->SetScalarParameterValue(TEXT("Folding"), 0.0f);
		}
	}
	for (const TWeakObjectPtr<ADHDebris>& Fallen : Debris)
	{
		if (Fallen.IsValid())
		{
			Fallen->Destroy();
		}
	}
	Debris.Reset();
	Shine(Burning);
}
