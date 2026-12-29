// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHTrack.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GenerateMips.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "TextureResource.h"

#include "DHConvert.h"
#include "DHCrashes.h"
#include "DemolitionHill.h"

using dh::port::Vec3;

namespace
{
	constexpr int32 AcrossSteps = 12;
	constexpr double ArenaPacked = 0.7;  // of the way from the middle to the wall
	constexpr double WallFoot = 0.3;
	constexpr double EmbankmentRun = 1.4;
	constexpr double GroundReach = 1500.0;
	constexpr int32 MarksAcross = 1024;  // under 2 cm a pixel
	constexpr int32 MarksAlong = 16384;  // under 2.5 cm a pixel
	constexpr int32 MarksSquare = 4096;  // both ways, for the arena: under 2 cm a pixel
	constexpr int32 MipsEvery = 12;      // frames; only the distance needs them
	constexpr double TroddenReach = 8.0;  // from the inner wall, that the infield's material tells apart
	constexpr double BoardsApart = 14.0;  // m, as BARRIER in import_art.py has it
	constexpr double GroundDrop = 0.03;  // keeps the open ground from fighting with the track on the straights

	struct FMeshBuffers
	{
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FVector2D> Grooves;  // only for the track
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
			if (Facing.SizeSquared() < 1.0)
			{
				return;  // nothing to it: the arena's middle, where the turns' rows all meet
			}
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
			Mesh->CreateMeshSection(Section, Vertices, Triangles, Normals, UVs, Grooves, TArray<FVector2D>(), TArray<FVector2D>(), TArray<FColor>(), Tangents, true);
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

	/** The slope behind the inner wall, and grass from its foot to the infield's middle. */
	void BuildInnerBank(const dh::port::OvalTrack& Oval, FMeshBuffers& Mesh)
	{
		const Vec3 Up{0.0, 1.0, 0.0};
		const Vec3 Right{1.0, 0.0, 0.0};
		const dh::port::Outline Edge = dh::port::outlines(Oval, -Oval.track_width * 0.5)[0];
		const dh::port::Outline Crest = dh::port::outlines(Oval, -Oval.crest())[0];
		const std::vector<double> Stops = Edge.stops();
		constexpr int32 Count = 4;
		std::vector<Vec3> Foot;
		TArray<int32> Feet;
		for (int32 Row = 0; Row < int32(Stops.size()); ++Row)
		{
			const dh::port::Pose Top = Crest.at(Stops[Row]);
			const Vec3 Away = Vec3{-Top.right.x, 0.0, -Top.right.z}.normalized();
			Vec3 Points[Count] = {Edge.at(Stops[Row]).origin, Top.origin, Top.origin + Away * FMath::Max(Top.origin.y * EmbankmentRun, 0.05)};
			Points[2].y = 0.0;
			for (Vec3& Point : Points)
			{
				Point.y = FMath::Max(Point.y, 0.02);
			}
			Points[3] = Points[2];
			const Vec3 Down = (Points[2] - Points[1]).normalized();
			const Vec3 Slope = Top.origin.y > 0.05 ? (Up - Down * Up.dot(Down)).normalized() : Up;
			const Vec3 Normals[Count] = {Up, (Up + Slope).normalized(), (Up + Slope).normalized(), Up};
			for (int32 i = 0; i < Count; ++i)
			{
				const int32 Index = Mesh.Add(Points[i], Normals[i], Right, FVector2D(Points[i].x, Points[i].z));
				Mesh.Grooves.Add(FVector2D(i < 2 ? 0.0 : i == 2 ? 1.5 : TroddenReach, 0.0));
				if (Row > 0 && (i == 1 || i == 2))
				{
					Mesh.Quad(Index - Count - 1, Index - Count, Index - 1, Index);
				}
				if (i == 3 && Row + 1 < int32(Stops.size()))
				{
					Foot.push_back(Points[i]);
					Feet.Add(Index);
				}
			}
		}
		for (const std::array<int, 3>& It : dh::port::fill(Foot))
		{
			Mesh.Triangle(Feet[It[0]], Feet[It[1]], Feet[It[2]]);
		}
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
	Walls->SetCollisionObjectType(FDHCrashes::Wall);
}

void ADHTrack::Build(const dh::port::OvalTrack& Shape)
{
	Oval = Shape;
	Soil = MakeShared<FDHRuts>();
	Soil->Map = dh::port::Ruts(Oval);
	BuildSurface();
	BuildGround();
	const double Middle = (Oval.track_width + Oval.wall_thickness) * 0.5;
	int32 Section = 0;
	for (const double Lateral : {Middle, -Middle})
	{
		for (const dh::port::Outline& Line : dh::port::outlines(Oval, Lateral))
		{
			BuildWall(Section++, Line, Lateral > 0.0);
		}
	}
}

double ADHTrack::WorstGap() const
{
	constexpr double Step = 3.0;
	constexpr double Missing = 1000.0;
	const FCollisionQueryParams How(NAME_None, true);
	double Worst = 0.0;
	for (double Along = 0.0; Along < Oval.lap_length(); Along += Step)
	{
		for (const double Share : {-0.4, 0.0, 0.4})
		{
			const FVector At = DHConvert::Position(Oval.point_at(Along, Share * Oval.track_width));
			const FVector From = At + FVector(0.0, 0.0, 1000.0);
			const FVector To = At - FVector(0.0, 0.0, 200.0);
			FHitResult Hit;
			Worst = FMath::Max(Worst, Surface->LineTraceComponent(Hit, From, To, How) ? FMath::Abs(Hit.ImpactPoint.Z - At.Z) * 0.01 : Missing);
			if (Walls->LineTraceComponent(Hit, From, To, How))
			{
				Worst = FMath::Max(Worst, FMath::Abs(Hit.ImpactPoint.Z - At.Z) * 0.01);
			}
		}
	}
	return Worst;
}

FVector2D ADHTrack::Extent() const
{
	return Oval.arena ? FVector2D(2.0 * Oval.track_width, 2.0 * Oval.track_width + Oval.straight_length) : FVector2D(Oval.track_width, Oval.lap_length());
}

dh::port::TrackCoords ADHTrack::Spot(const Vec3& At) const
{
	if (!Oval.arena)
	{
		return Oval.coords(At);
	}
	dh::port::TrackCoords Here;
	Here.lateral = At.x;
	Here.along = Extent().Y * 0.5 - At.z;
	return Here;
}

void ADHTrack::BuildSurface()
{
	FMeshBuffers Mesh;
	const double Half = Oval.track_width * 0.5;
	// The eight's first road runs on over the crossing, and its second stops at its edges.
	const double Second = Oval.eight ? (Oval.straight_length + Oval.lap_length()) * 0.5 + Half : 0.0;
	const double Length = Oval.lap_length() - (Oval.eight ? Oval.track_width : 0.0);
	const int32 AlongSteps = FMath::Max(FMath::RoundToInt32(Oval.lap_length()), 401);  // about a metre each
	for (int32 Row = 0; Row <= AlongSteps; ++Row)
	{
		const double Along = Second + Length * Row / AlongSteps;
		const double Paint = FMath::Clamp((FMath::Abs(Oval.past_crossing(Along)) - Half - 5.0) / 2.0, 0.0, 1.0);
		for (int32 Column = 0; Column <= AcrossSteps; ++Column)
		{
			const double Lateral = FMath::Lerp(-Half, Half, double(Column) / AcrossSteps);
			const dh::port::Pose At = Oval.pose_at(Along, Lateral);
			// Metres across from the inner wall and along the lap.
			int32 Index;
			if (Oval.arena)
			{
				const dh::port::TrackCoords On = Spot(At.origin);
				Index = Mesh.Add(At.origin, At.up, {1.0, 0.0, 0.0}, FVector2D(On.lateral + Extent().X * 0.5, On.along));
				// Packed as in the oval's groove, and loose as by its wall.
				const double Loose = FMath::Clamp((Lateral + Half - ArenaPacked * Oval.track_width) / ((1.0 - ArenaPacked) * Oval.track_width), 0.0, 1.0);
				Mesh.Grooves.Add(FVector2D(FMath::Lerp(0.38, 0.96, Loose) * 18.0, 0.0));
			}
			else
			{
				Index = Mesh.Add(At.origin, At.up, At.right, FVector2D(Lateral + Half, Along));
				// The same, from the inside of the turn, where the groove is; and where there are painted lines.
				Mesh.Grooves.Add(FVector2D(FMath::Clamp(Oval.lane_of({Along, Lateral}), -Half, Half) + Half, Paint));
			}
			if (Row > 0 && Column > 0)
			{
				Mesh.Quad(Index - AcrossSteps - 2, Index - AcrossSteps - 1, Index - 1, Index);
			}
		}
	}
	const TCHAR* Names[] = {TEXT("M_Dirt"), TEXT("M_Asphalt"), TEXT("M_Snow")};
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Art(Names[int32(Oval.paving)]), this);

	// The damp patches the tyres feel, for the material to show.
	const dh::port::TrackGround Grip = Oval.ground();
	if (!Grip.damp.empty())
	{
		const int32 Columns = Oval.arena ? FMath::RoundToInt32(Extent().X * 4.0) : Grip.damp_columns;
		const int32 Rows = Oval.arena ? FMath::RoundToInt32(Extent().Y * 4.0) : Grip.damp_rows;
		UTexture2D* Damp = UTexture2D::CreateTransient(Columns, Rows, PF_G8);
		Damp->SRGB = false;
		Damp->AddressX = TA_Clamp;
		Damp->AddressY = Oval.arena ? TA_Clamp : TA_Wrap;
		FTexture2DMipMap& Mip = Damp->GetPlatformData()->Mips[0];
		uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		for (int32 i = 0; i < Columns * Rows; ++i)
		{
			double Wet = 0.0;
			if (Oval.arena)
			{
				const Vec3 There{(i % Columns + 0.5) / 4.0 - Extent().X * 0.5, 0.0, Extent().Y * 0.5 - (i / Columns + 0.5) / 4.0};
				const dh::port::TrackCoords On = Oval.coords(There);
				Wet = Grip.dampness(On.along, On.lateral);
			}
			else
			{
				Wet = Grip.damp[i];
			}
			Pixels[i] = uint8(FMath::RoundToInt(FMath::Clamp(Wet, 0.0, 1.0) * 255.0));
		}
		Mip.BulkData.Unlock();
		Damp->UpdateResource();
		Material->SetTextureParameterValue(TEXT("Damp"), Damp);
	}
	MakeMarksMap();
	Material->SetTextureParameterValue(TEXT("Marks"), Marks);
	MakeRutsMap();
	if (RutsDrawn)
	{
		Material->SetTextureParameterValue(TEXT("Ruts"), RutsDrawn);
	}
	Material->SetVectorParameterValue(TEXT("Size"), FLinearColor(float(Extent().X), float(Extent().Y), Oval.arena ? 1.0f : 0.0f, 0.0f));
	Mesh.Commit(Surface, 0, Material);
}

namespace
{
	uint8 RutTexel(double Depth)
	{
		return uint8(FMath::Clamp(FMath::RoundToInt32(Depth / dh::port::Ruts::kStep) + 128, 0, 255));
	}
}

void ADHTrack::MakeRutsMap()
{
	dh::port::Ruts& Map = Soil->Map;
	if (!Map.any())
	{
		return;
	}
	Map.take_changed();
	RutsDrawn = UTexture2D::CreateTransient(Map.columns(), Map.rows(), PF_G8);
	RutsDrawn->SRGB = false;
	RutsDrawn->Filter = TF_Bilinear;
	RutsDrawn->AddressX = TA_Clamp;
	RutsDrawn->AddressY = Oval.arena ? TA_Clamp : TA_Wrap;
	FTexture2DMipMap& Mip = RutsDrawn->GetPlatformData()->Mips[0];
	uint8* Pixels = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 Row = 0; Row < Map.rows(); ++Row)
	{
		for (int32 Column = 0; Column < Map.columns(); ++Column)
		{
			*Pixels++ = RutTexel(Map.depth(Row, Column));
		}
	}
	Mip.BulkData.Unlock();
	RutsDrawn->UpdateResource();
}

void ADHTrack::FlushRuts()
{
	if (!RutsDrawn)
	{
		return;
	}
	const int32 Columns = Soil->Map.columns();
	std::vector<int> Rows;
	uint8* Pixels = nullptr;
	{
		FScopeLock Hold(&Soil->Lock);
		Rows = Soil->Map.take_changed();
		if (Rows.empty())
		{
			return;
		}
		// The renderer has these until it has copied them.
		Pixels = new uint8[Rows.size() * size_t(Columns)];
		uint8* To = Pixels;
		for (const int Row : Rows)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				*To++ = RutTexel(Soil->Map.depth(Row, Column));
			}
		}
	}
	FUpdateTextureRegion2D* Regions = new FUpdateTextureRegion2D[Rows.size()];
	int32 Count = 0;
	for (size_t i = 0; i < Rows.size(); ++i)
	{
		if (Count > 0 && Regions[Count - 1].DestY + Regions[Count - 1].Height == uint32(Rows[i]))
		{
			++Regions[Count - 1].Height;
			continue;
		}
		Regions[Count++] = FUpdateTextureRegion2D(0, Rows[i], 0, int32(i), Columns, 1);
	}
	RutsDrawn->UpdateTextureRegions(0, Count, Regions, Columns, 1, Pixels, [](uint8* Data, const FUpdateTextureRegion2D* Drawn) {
		delete[] Data;
		delete[] Drawn;
	});
}

void ADHTrack::MakeMarksMap()
{
	Marks = NewObject<UTextureRenderTarget2D>(this);
	Marks->bAutoGenerateMips = true;
	Marks->AddressX = TA_Clamp;
	Marks->AddressY = Oval.arena ? TA_Clamp : TA_Wrap;
	Marks->Filter = TF_Default;
	Marks->LODGroup = TEXTUREGROUP_World;  // for the sharper sampling at a slant
	Marks->TargetGamma = 1.0f;
	Marks->ClearColor = FLinearColor(0.5f, 0.0f, 0.0f, 1.0f);
	Marks->InitCustomFormat(Oval.arena ? MarksSquare : MarksAcross, Oval.arena ? MarksSquare : MarksAlong, PF_B8G8R8A8, true);
	Marks->UpdateResourceImmediate(true);
}

void ADHTrack::AddMark(const dh::port::TrackCoords& From, const dh::port::TrackCoords& To, const dh::port::TyreMark& Mark)
{
	if (Mark.cover < 0.01)
	{
		return;
	}
	const FVector2D A(From.lateral, From.along);
	const FVector2D B(To.lateral, To.along);
	const FVector2D Way = (B - A).GetSafeNormal();
	const FVector2D Side(-Way.Y, Way.X);
	const double Half = Extent().X * 0.5;
	const FVector2D Scale(Marks->SizeX / Extent().X, Marks->SizeY / Extent().Y);
	const auto Pixel = [&](const FVector2D& P) { return FVector2D(P.X + Half, P.Y) * Scale; };

	// Pressed in under the tyre, heaped up along both edges of it.
	const float Cover = float(Mark.cover);
	const float Slide = float(Mark.slide);
	const bool bSoft = Mark.depth > 0.0;
	const FLinearColor Pressed(0.5f + 0.5f * float(Mark.depth), Slide, 1.0f, Cover);
	const FLinearColor Berm(0.5f - 0.4f * float(Mark.depth), Slide * 0.5f, 0.5f, Cover * 0.8f);
	const double W = Mark.half_width;
	struct FStep
	{
		double Off;
		FLinearColor Color;
	};
	TArray<FStep, TInlineAllocator<8>> Steps;
	const auto Faded = [](FLinearColor Color) { Color.A = 0.0f; return Color; };
	if (bSoft)
	{
		Steps = {{-W - 0.12, Faded(Berm)}, {-W - 0.045, Berm}, {-W, Pressed}, {W, Pressed}, {W + 0.045, Berm}, {W + 0.12, Faded(Berm)}};
	}
	else
	{
		Steps = {{-W - 0.02, Faded(Pressed)}, {-W + 0.02, Pressed}, {W - 0.02, Pressed}, {W + 0.02, Faded(Pressed)}};
	}
	for (int32 i = 0; i + 1 < Steps.Num(); ++i)
	{
		const FMarkCorner Corners[] = {
			{Pixel(A + Side * Steps[i].Off), Steps[i].Color}, {Pixel(A + Side * Steps[i + 1].Off), Steps[i + 1].Color},
			{Pixel(B + Side * Steps[i].Off), Steps[i].Color}, {Pixel(B + Side * Steps[i + 1].Off), Steps[i + 1].Color}};
		for (const int32 Corner : {0, 1, 2, 1, 3, 2})
		{
			NewMarks.Add(Corners[Corner]);
		}
	}
}

void ADHTrack::FlushMarks()
{
	FlushRuts();
	++FramesSinceMips;
	FTextureRenderTargetResource* Target = Marks ? Marks->GameThread_GetRenderTargetResource() : nullptr;
	if (!Target)
	{
		return;
	}
	if (!NewMarks.IsEmpty())
	{
		TArray<FCanvasUVTri> Triangles;
		Triangles.Reserve(NewMarks.Num() / 3);
		for (int32 i = 0; i + 2 < NewMarks.Num(); i += 3)
		{
			FCanvasUVTri& Triangle = Triangles.AddZeroed_GetRef();
			Triangle.V0_Pos = NewMarks[i].At;
			Triangle.V1_Pos = NewMarks[i + 1].At;
			Triangle.V2_Pos = NewMarks[i + 2].At;
			Triangle.V0_Color = NewMarks[i].Color;
			Triangle.V1_Color = NewMarks[i + 1].Color;
			Triangle.V2_Color = NewMarks[i + 2].Color;
		}
		NewMarks.Reset();
		FCanvas Canvas(Target, nullptr, GetWorld(), GetWorld()->GetFeatureLevel());
		FCanvasTriangleItem Item(Triangles, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas.DrawItem(Item);
		Canvas.Flush_GameThread(true);
	}
	if (FramesSinceMips >= MipsEvery)
	{
		FramesSinceMips = 0;
		ENQUEUE_RENDER_COMMAND(MarksMips)([Target, Level = GetWorld()->GetFeatureLevel()](FRHICommandListImmediate& Commands) {
			FRDGBuilder Graph(Commands);
			FRDGTextureRef Texture = Graph.RegisterExternalTexture(CreateRenderTarget(Target->GetRenderTargetTexture(), TEXT("DHMarks")));
			FGenerateMips::Execute(Graph, Level, Texture, FGenerateMipsParams{SF_Bilinear, AM_Clamp, AM_Wrap});
			Graph.Execute();
		});
	}
}

void ADHTrack::Surround(UMaterialInterface* Earth, bool bInside)
{
	Ground->SetMeshSectionVisible(2, false);
	Ground->SetMaterial(0, Earth);
	if (bInside && !Oval.arena)
	{
		Ground->SetMaterial(1, Earth);
	}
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
	const bool bSnow = Oval.paving == dh::vehicle::Paving::Snow;
	Mesh.Commit(Ground, 2, Art(bSnow ? TEXT("M_SnowGround") : TEXT("M_Fairground")));
	Mesh = FMeshBuffers();
	// The bare earth behind the outer wall, down to the foot of the slope.
	const double Half = Oval.track_width * 0.5;
	const dh::port::Outline Edge = dh::port::outlines(Oval, Half)[0];
	const dh::port::Outline Crest = dh::port::outlines(Oval, Oval.crest())[0];
	const std::vector<double> EdgeStops = Edge.stops();
	const std::vector<double> CrestStops = Crest.stops();
	for (int32 Row = 0; Row < int32(EdgeStops.size()); ++Row)
	{
		const dh::port::Pose Top = Crest.at(CrestStops[Row]);
		const Vec3 Away = Vec3{Top.right.x, 0.0, Top.right.z}.normalized();
		Vec3 Points[] = {Edge.at(EdgeStops[Row]).origin, Top.origin, Top.origin + Away * FMath::Max(Top.origin.y * EmbankmentRun, 0.01)};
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
	Mesh.Commit(Ground, 0, Art(bSnow ? TEXT("M_SnowGround") : TEXT("M_Fairground")));

	if (Oval.arena)
	{
		return;
	}
	// Grass in the middle, up to the foot of the inner wall.
	FMeshBuffers Infield;
	for (const dh::port::Outline& Line : dh::port::outlines(Oval, -Half - Oval.wall_thickness))
	{
		if (Oval.road)
		{
			// Some of its bends lean over this side: down the slope behind the wall first.
			BuildInnerBank(Oval, Infield);
			continue;
		}
		// The tightest infield isn't that wide.
		const double Reach = FMath::Min(TroddenReach, 0.9 * (Oval.turn_radius - Half - Oval.wall_thickness));
		const auto Put = [&Infield, &Up, &Right](Vec3 Point, double FromWall) {
			Point.y = 0.02;
			Infield.Grooves.Add(FVector2D(FromWall, 0.0));  // for the material: it's trodden bare there
			return Infield.Add(Point, Up, Right, FVector2D(Point.x, Point.z));
		};
		const int32 Middle = Put(Line.middle, Reach);
		for (const double Stop : Line.stops())
		{
			const dh::port::Pose At = Line.at(Stop);
			Put(At.origin, 0.0);
			const int32 Index = Put(At.origin - At.right * Reach, Reach);
			if (Index > Middle + 2)
			{
				Infield.Quad(Index - 3, Index - 2, Index - 1, Index);
				Infield.Triangle(Middle, Index - 2, Index);
			}
		}
	}
	Infield.Commit(Ground, 1, Art(bSnow ? TEXT("M_SnowGround") : TEXT("M_Infield")));
}

void ADHTrack::BuildWall(int32 Section, const dh::port::Outline& Line, bool bOuter)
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
	const std::vector<double> Stops = Line.stops();
	// For the boards painted on it: as one reads them from the track, a whole number of times round.
	const double Boards = FMath::Max(FMath::RoundToDouble(Line.length() / BoardsApart), 1.0) / Line.length();
	for (int32 Row = 0; Row < int32(Stops.size()); ++Row)
	{
		const double Along = Stops[Row];
		const dh::port::Pose At = Line.at(Along);
		for (int32 i = 0; i < Count; ++i)
		{
			const FCorner& Corner = Corners[i];
			const int32 Index = Mesh.Add(At.to_world({Corner.Across, Corner.Height, 0.0}), At.turn(Corner.Facing), -At.back,
				FVector2D(Along, Corner.Facing.y > 0.5 ? Corner.Across : -Corner.Height));
			const bool bFaces = Corner.Facing.x * (bOuter ? -1.0 : 1.0) > 0.5;
			Mesh.Grooves.Add(FVector2D((bOuter ? Line.length() - Along : Along) * Boards, bFaces ? 1.0 : 0.0));
			if (Row > 0 && i % 2 == 1)
			{
				Mesh.Quad(Index - Count - 1, Index - Count, Index - 1, Index);
			}
		}
	}
	Mesh.Commit(Walls, Section, Art(TEXT("M_Concrete")));
}
