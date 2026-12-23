// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHTrack.h"

#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"

#include "DHConvert.h"
#include "DemolitionHill.h"

using dh::port::Vec3;

namespace
{
	constexpr int32 AlongSteps = 401;  // about a metre each
	constexpr int32 AcrossSteps = 12;
	constexpr double WallFoot = 0.3;
	constexpr double EmbankmentRun = 1.4;
	constexpr double GroundReach = 1500.0;
	constexpr double GroundDrop = 0.03;  // keeps the open ground from fighting with the track on the straights

	struct FMeshBuffers
	{
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FProcMeshTangent> Tangents;

		int32 Add(const Vec3& Point, const Vec3& Normal, const Vec3& Tangent, const FVector2D& UV)
		{
			Vertices.Add(DHConvert::Position(Point));
			Normals.Add(DHConvert::Direction(Normal));
			Tangents.Add(FProcMeshTangent(DHConvert::Direction(Tangent), false));
			UVs.Add(UV);
			return Vertices.Num() - 1;
		}

		// Whichever way round faces along the vertices' normals.
		void Triangle(int32 A, int32 B, int32 C)
		{
			const FVector Facing = (Vertices[B] - Vertices[C]) ^ (Vertices[A] - Vertices[C]);
			const bool bRight = (Facing | (Normals[A] + Normals[B] + Normals[C])) >= 0.0;
			Triangles.Append({A, bRight ? B : C, bRight ? C : B});
		}

		void Quad(int32 A, int32 B, int32 C, int32 D)
		{
			Triangle(A, B, C);
			Triangle(B, D, C);
		}

		void Commit(UProceduralMeshComponent* Mesh, int32 Section, UMaterialInterface* Material)
		{
			Mesh->CreateMeshSection(Section, Vertices, Triangles, Normals, UVs, TArray<FColor>(), Tangents, true);
			Mesh->SetMaterial(Section, Material);
		}
	};

	UMaterialInterface* Art(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/Art/Materials/%s.%s"), Name, Name);
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *Path);
		if (!Material)
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("No material %s: run Scripts/import_art.py"), *Path);
			Material = UMaterial::GetDefaultMaterial(MD_Surface);
		}
		return Material;
	}
}

ADHTrack::ADHTrack()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	const auto Part = [this](const TCHAR* Name) {
		UProceduralMeshComponent* Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(Name);
		Mesh->SetupAttachment(RootComponent);
		Mesh->bUseComplexAsSimpleCollision = true;
		Mesh->bUseAsyncCooking = false;
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		return Mesh;
	};
	Surface = Part(TEXT("Surface"));
	Ground = Part(TEXT("Ground"));
	Walls = Part(TEXT("Walls"));
}

void ADHTrack::Build(int32 Paving)
{
	Oval.paving = static_cast<dh::vehicle::Paving>(FMath::Clamp(Paving, 0, 2));
	BuildSurface();
	BuildGround();
	const double Middle = (Oval.track_width + Oval.wall_thickness) * 0.5;
	BuildWall(0, Middle);
	BuildWall(1, -Middle);
}

void ADHTrack::BuildSurface()
{
	FMeshBuffers Mesh;
	const double Half = Oval.track_width * 0.5;
	for (int32 Row = 0; Row <= AlongSteps; ++Row)
	{
		const double Along = Oval.lap_length() * Row / AlongSteps;
		for (int32 Column = 0; Column <= AcrossSteps; ++Column)
		{
			const double Lateral = FMath::Lerp(-Half, Half, double(Column) / AcrossSteps);
			const dh::port::Pose At = Oval.pose_at(Along, Lateral);
			// Metres across from the inner wall and along the lap.
			const int32 Index = Mesh.Add(At.origin, At.up, At.right, FVector2D(Lateral + Half, Along));
			if (Row > 0 && Column > 0)
			{
				Mesh.Quad(Index - AcrossSteps - 2, Index - AcrossSteps - 1, Index - 1, Index);
			}
		}
	}
	const TCHAR* Names[] = {TEXT("M_Dirt"), TEXT("M_Asphalt"), TEXT("M_Snow")};
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Art(Names[int32(Oval.paving)]), this);

	// The damp patches the tyres feel, for the material to show.
	const dh::vehicle::OvalGround Grip = Oval.ground();
	if (!Grip.damp.empty())
	{
		UTexture2D* Damp = UTexture2D::CreateTransient(Grip.damp_columns, Grip.damp_rows, PF_G8);
		Damp->SRGB = false;
		Damp->AddressX = TA_Clamp;
		Damp->AddressY = TA_Wrap;
		FTexture2DMipMap& Mip = Damp->GetPlatformData()->Mips[0];
		uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		for (size_t i = 0; i < Grip.damp.size(); ++i)
		{
			Pixels[i] = uint8(FMath::RoundToInt(Grip.damp[i] * 255.0f));
		}
		Mip.BulkData.Unlock();
		Damp->UpdateResource();
		Material->SetTextureParameterValue(TEXT("Damp"), Damp);
	}
	Mesh.Commit(Surface, 0, Material);
}

void ADHTrack::BuildGround()
{
	FMeshBuffers Mesh;
	const Vec3 Up{0.0, 1.0, 0.0};
	const Vec3 Right{1.0, 0.0, 0.0};
	constexpr int32 Cells = 30;
	for (int32 Row = 0; Row <= Cells; ++Row)
	{
		for (int32 Column = 0; Column <= Cells; ++Column)
		{
			const double X = FMath::Lerp(-GroundReach, GroundReach, double(Column) / Cells);
			const double Z = FMath::Lerp(-GroundReach, GroundReach, double(Row) / Cells);
			const int32 Index = Mesh.Add({X, -GroundDrop, Z}, Up, Right, FVector2D(X, Z));
			if (Row > 0 && Column > 0)
			{
				Mesh.Quad(Index - Cells - 2, Index - Cells - 1, Index - 1, Index);
			}
		}
	}
	// The bare earth behind the outer wall, down to the foot of the slope.
	const double Half = Oval.track_width * 0.5;
	for (int32 Row = 0; Row <= AlongSteps; ++Row)
	{
		const double Along = Oval.lap_length() * Row / AlongSteps;
		const double Height = Oval.height_at(Along, Oval.crest());
		Vec3 Points[] = {Oval.point_at(Along, Half), Oval.point_at(Along, Oval.crest()),
		                 Oval.point_at(Along, Oval.crest() + Height * EmbankmentRun)};
		Points[2].y = -GroundDrop;
		const Vec3 Outward = (Points[2] - Points[1]).normalized();
		const Vec3 Normals[] = {Up, (Up + Outward).normalized(), (Up * EmbankmentRun + Outward).normalized()};
		for (int32 i = 0; i < 3; ++i)
		{
			const int32 Index = Mesh.Add(Points[i], Normals[i], Right, FVector2D(Points[i].x, Points[i].z));
			if (Row > 0 && i > 0)
			{
				Mesh.Quad(Index - 4, Index - 3, Index - 1, Index);
			}
		}
	}
	const bool bSnow = Oval.paving == dh::vehicle::Paving::Snow;
	Mesh.Commit(Ground, 0, Art(bSnow ? TEXT("M_SnowGround") : TEXT("M_Fairground")));

	// Grass in the middle, up to the foot of the inner wall.
	FMeshBuffers Infield;
	const double Edge = -Half - Oval.wall_thickness;
	const int32 Middle = Infield.Add({0.0, 0.02, 0.0}, Up, Right, FVector2D::ZeroVector);
	for (int32 Row = 0; Row <= AlongSteps; ++Row)
	{
		Vec3 Point = Oval.point_at(Oval.lap_length() * Row / AlongSteps, Edge);
		Point.y = 0.02;
		const int32 Index = Infield.Add(Point, Up, Right, FVector2D(Point.x, Point.z));
		if (Row > 0)
		{
			Infield.Triangle(Middle, Index - 1, Index);
		}
	}
	Infield.Commit(Ground, 1, Art(bSnow ? TEXT("M_SnowGround") : TEXT("M_Infield")));
}

void ADHTrack::BuildWall(int32 Section, double Lateral)
{
	FMeshBuffers Mesh;
	const double Half = Oval.wall_thickness * 0.5;
	// Corners across the wall: down one side, over the top, down the other.
	struct FCorner
	{
		double Across, Height;
		Vec3 Facing;  // right, up
	};
	const FCorner Corners[] = {
		{-Half, -WallFoot, {-1.0, 0.0, 0.0}}, {-Half, Oval.wall_height, {-1.0, 0.0, 0.0}},
		{-Half, Oval.wall_height, {0.0, 1.0, 0.0}}, {Half, Oval.wall_height, {0.0, 1.0, 0.0}},
		{Half, Oval.wall_height, {1.0, 0.0, 0.0}}, {Half, -WallFoot, {1.0, 0.0, 0.0}},
	};
	constexpr int32 Count = UE_ARRAY_COUNT(Corners);
	for (int32 Row = 0; Row <= AlongSteps; ++Row)
	{
		const double Along = Oval.lap_length() * Row / AlongSteps;
		const dh::port::Pose At = Oval.pose_at(Along, Lateral);
		for (int32 i = 0; i < Count; ++i)
		{
			const FCorner& Corner = Corners[i];
			const int32 Index = Mesh.Add(At.to_world({Corner.Across, Corner.Height, 0.0}), At.turn(Corner.Facing), -At.back,
				FVector2D(Along, Corner.Facing.y > 0.5 ? Corner.Across : -Corner.Height));
			if (Row > 0 && i % 2 == 1)
			{
				Mesh.Quad(Index - Count - 1, Index - Count, Index - 1, Index);
			}
		}
	}
	Mesh.Commit(Walls, Section, Art(TEXT("M_Concrete")));
}
