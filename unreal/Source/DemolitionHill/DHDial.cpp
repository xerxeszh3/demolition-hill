// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHDial.h"

#include "Engine/Texture2D.h"

namespace
{
	constexpr double From = 140.0, Sweep = 260.0;  // degrees
	const FLinearColor Back(0.03f, 0.03f, 0.035f), Ink(0.95f, 0.94f, 0.9f), Red(0.95f, 0.2f, 0.13f), Orange(1.0f, 0.5f, 0.12f);

	/** Colours as they'll be on the screen, not linear. */
	struct FCanvasOfOurs
	{
		explicit FCanvasOfOurs(int32 InSize, const FLinearColor& Under) : Size(InSize)
		{
			Pixels.Init(FLinearColor(Under.R, Under.G, Under.B, 0.0f), Size * Size);
		}
		/** Away: how far a point is outside the shape, in pixels. */
		void Paint(const FLinearColor& Color, double Alpha, TFunctionRef<double(const FVector2D&)> Away)
		{
			for (int32 i = 0; i < Pixels.Num(); ++i)
			{
				const double Over = Alpha * FMath::Clamp(0.5 - Away(FVector2D(i % Size + 0.5, i / Size + 0.5) - Size * 0.5), 0.0, 1.0);
				if (Over > 0.0)
				{
					FLinearColor& Its = Pixels[i];
					const double Under = Its.A * (1.0 - Over);
					const double All = Over + Under;
					Its = Color * float(Over / All) + Its * float(Under / All);
					Its.A = float(All);
				}
			}
		}
		void Line(const FLinearColor& Color, double Alpha, const FVector2D& A, const FVector2D& B, double Width)
		{
			Paint(Color, Alpha, [&](const FVector2D& P) {
				const double Along = FMath::Clamp(((P - A) | (B - A)) / (B - A).SizeSquared(), 0.0, 1.0);
				return FVector2D::Distance(P, A + (B - A) * Along) - Width * 0.5;
			});
		}
		void Arc(const FLinearColor& Color, double Alpha, double Radius, double Start, double End, double Width)
		{
			Paint(Color, Alpha, [&](const FVector2D& P) {
				const double At = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(P.Y, P.X)) - Start + 720.0, 360.0);
				return At <= End - Start ? FMath::Abs(P.Size() - Radius) - Width * 0.5 : 1e9;
			});
		}
		UTexture2D* Texture() const
		{
			UTexture2D* Made = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
			TArray<FColor> Bytes;
			for (const FLinearColor& Each : Pixels)
			{
				Bytes.Add(Each.ToFColor(false));
			}
			void* Data = Made->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Data, Bytes.GetData(), Bytes.Num() * sizeof(FColor));
			Made->GetPlatformData()->Mips[0].BulkData.Unlock();
			Made->SRGB = true;
			Made->NeverStream = true;
			Made->AddressX = Made->AddressY = TA_Clamp;
			Made->UpdateResource();
			return Made;
		}

		int32 Size;
		TArray<FLinearColor> Pixels;
	};

	FVector2D Toward(double Degrees)
	{
		return FVector2D(FMath::Cos(FMath::DegreesToRadians(Degrees)), FMath::Sin(FMath::DegreesToRadians(Degrees)));
	}
}

double DHDial::FullScale(double Redline)
{
	return FMath::Max(6000.0, FMath::CeilToDouble((Redline + 500.0) / 1000.0) * 1000.0);
}

double DHDial::Angle(double Rpm, double Redline)
{
	return From + Sweep * FMath::Clamp(Rpm / FullScale(Redline), 0.0, 1.0);
}

UTexture2D* DHDial::Face(int32 Size, double Redline)
{
	const double One = Size / 190.0;
	const double Radius = Size * 0.5 - 2.0 * One;
	FCanvasOfOurs All(Size, Back);
	All.Paint(Back, 0.72, [&](const FVector2D& P) { return P.Size() - Radius; });
	All.Arc(Ink, 0.35, Radius - 1.5 * One, From, From + Sweep, 2.0 * One);
	All.Arc(Red, 1.0, Radius - 4.0 * One, Angle(Redline, Redline), From + Sweep, 6.0 * One);
	for (int32 i = 0; i <= int32(FullScale(Redline) / 500.0); ++i)
	{
		const FVector2D Out = Toward(Angle(i * 500.0, Redline));
		const bool bWhole = i % 2 == 0;
		All.Line(i * 500.0 >= Redline ? Red : Ink, 1.0, Out * (Radius - (bWhole ? 14.0 : 9.0) * One), Out * (Radius - 3.0 * One), (bWhole ? 3.0 : 1.5) * One);
	}
	return All.Texture();
}

UTexture2D* DHDial::Needle(int32 Size)
{
	const double One = Size / 190.0;
	const double Radius = Size * 0.5 - 2.0 * One;
	FCanvasOfOurs All(Size, Orange);
	All.Line(Orange, 1.0, FVector2D(Radius * 0.42, 0.0), FVector2D(Radius - 9.0 * One, 0.0), 4.0 * One);
	return All.Texture();
}

UTexture2D* DHDial::Lamp(int32 Size)
{
	const double One = Size / 32.0;
	FCanvasOfOurs All(Size, FLinearColor::White);
	const auto Block = [&](double Left, double Top, double Right, double Bottom) {
		const FVector2D Mid = FVector2D(Left + Right, Top + Bottom) * 0.5 * One, Half = FVector2D(Right - Left, Bottom - Top) * 0.5 * One;
		All.Paint(FLinearColor::White, 1.0, [&](const FVector2D& P) { return FMath::Max(FMath::Abs(P.X - Mid.X) - Half.X, FMath::Abs(P.Y - Mid.Y) - Half.Y); });
	};
	Block(-9.0, -5.0, 8.0, 8.0);     // the block...
	Block(-5.0, -11.0, 5.0, -8.5);   // ... the air cleaner on its neck...
	Block(-1.5, -9.0, 1.5, -4.5);
	Block(-15.0, -4.0, -12.5, 6.0);  // ... the fan on its shaft...
	Block(-13.0, -0.25, -8.5, 2.25);
	Block(7.5, -1.0, 14.5, 5.5);     // ... and the gearbox
	return All.Texture();
}
