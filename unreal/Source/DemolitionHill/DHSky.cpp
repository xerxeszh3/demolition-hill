// SPDX-License-Identifier: GPL-3.0-or-later
// What's above and round the track: the sky, its light and the haze, for every
// time of day and weather.
#include "DHGameMode.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "DemolitionHill.h"

using dh::port::Daytime;
using dh::port::Weather;

namespace
{
	/** The picture of a sky all round, or of nothing: then it's worked out from the air. */
	struct FSky
	{
		const TCHAR* Picture = nullptr;
		float Energy = 0.0f;
		float Blur = 0.0f;  // which leaves only clouds of it
		FLinearColor Tint = FLinearColor::White;
		// The sun, or the moon, or what comes through the clouds.
		FRotator From = FRotator(-50.0, 150.0, 0.0);
		float Lux = 0.0f;
		FLinearColor Color = FLinearColor::White;
		float Wide = 0.6f;  // degrees
		float SkyLight = 1.0f;
		float Fog = 0.0f;
		float FogFalloff = 0.05f;
		FLinearColor FogGlow = FLinearColor::Black;
		bool bMeter = false;  // the camera adjusts itself
		float Exposure = 0.0f;
		float White = 0.0f;  // K, of what the camera takes for white; lower is bluer
	};

	const TCHAR* const NightSky = TEXT("/Game/Art/Textures/T_NightSky.T_NightSky");
	const TCHAR* const CloudySky = TEXT("/Game/Art/Textures/T_CloudySky.T_CloudySky");
	// Where the moon hangs in the sky's picture (MOON_UV in fair_dressing.gd).
	const FRotator Moon(-17.3, 0.599 * 360.0 - 180.0, 0.0);
	const FLinearColor Moonlight(0.62f, 0.7f, 0.92f);

	FSky Clear(Daytime Time, bool bSnow)
	{
		FSky It;
		if (Time == Daytime::Night)
		{
			It.Picture = NightSky;
			It.Energy = 0.2f;
			It.Blur = bSnow ? 6.0f : 0.0f;  // it doesn't snow out of a clear sky
			It.From = Moon;
			It.Lux = 0.15f;
			It.Color = Moonlight;
			It.SkyLight = 1.4f;
			It.Fog = 0.025f;
			It.FogGlow = bSnow ? FLinearColor(0.02f, 0.026f, 0.036f) : FLinearColor(0.012f, 0.014f, 0.02f);
			return It;
		}
		// The meter reads the dark clay and would bleach the sky and paint.
		It.bMeter = true;
		It.SkyLight = 1.2f;
		It.FogFalloff = 0.1f;
		It.Color = FLinearColor(1.0f, 0.93f, 0.82f);
		switch (Time)
		{
		case Daytime::Sunset:
			It.From = FRotator(-5.0, 163.0, 0.0);
			It.Lux = 30.0f;
			It.Fog = bSnow ? 0.02f : 0.012f;
			It.Exposure = bSnow ? -0.3f : -0.9f;
			break;
		case Daytime::Morning:
			It.From = FRotator(-9.0, -38.0, 0.0);
			It.Lux = 7.0f;
			It.Fog = 0.05f;  // it hasn't burnt off yet
			It.Exposure = bSnow ? 0.7f : -0.4f;
			break;
		default:
			// Late afternoon: long shadows across the track.
			It.From = FRotator(bSnow ? -21.0 : -22.0, 150.0, 0.0);
			It.Lux = bSnow ? 7.0f : 9.0f;
			It.Fog = bSnow ? 0.02f : 0.011f;
			It.Exposure = bSnow ? 0.9f : -0.5f;
		}
		if (bSnow && Time != Daytime::Sunset)
		{
			// The meter takes snow for something grey, hence the exposure. The air
			// has turned the sun yellow enough by itself, and all this white shows it.
			It.Color = FLinearColor(0.8f, 0.87f, 1.0f);
			It.White = 6100.0f;
		}
		return It;
	}

	/** Under cloud all over: no shadows to speak of, and the light from everywhere. */
	FSky Cloudy(Daytime Time, bool bFog, bool bSnow)
	{
		FSky It;
		It.Fog = bFog ? 0.2f : bSnow ? 0.09f : 0.05f;
		It.FogFalloff = bFog ? 0.06f : 0.05f;
		if (Time == Daytime::Night)
		{
			It.Picture = NightSky;
			It.Energy = 0.14f;
			It.Blur = 6.0f;
			It.From = Moon;
			It.Lux = 0.05f;
			It.Color = Moonlight;
			It.SkyLight = 1.4f;
			It.FogGlow = FLinearColor(0.008f, 0.01f, 0.014f);
			return It;
		}
		It.Picture = CloudySky;
		It.Wide = 25.0f;
		switch (Time)
		{
		case Daytime::Sunset:
			It.Energy = 0.26f;
			It.Tint = FLinearColor(1.0f, 0.74f, 0.66f);
			It.From = FRotator(-20.0, 163.0, 0.0);
			It.Lux = 0.1f;
			break;
		case Daytime::Morning:
			It.Energy = 0.36f;
			It.Tint = FLinearColor(0.9f, 0.95f, 1.0f);
			It.From = FRotator(-30.0, -38.0, 0.0);
			It.Lux = 0.3f;
			break;
		default:
			It.Energy = 0.5f;
			It.Lux = 0.5f;
		}
		It.FogGlow = It.Tint * It.Energy * 0.5f;
		return It;
	}
}

float ADHGameMode::Daylight(Daytime Time, Weather Now) const
{
	const float Share[] = {0.0f, 1.0f, 0.35f, 0.8f};
	return Share[int32(Time)] * (Now == Weather::Clear ? 1.0f : 0.6f);
}

void ADHGameMode::LightUp(Daytime Time, Weather Now, bool bSnow)
{
	UWorld* World = GetWorld();
	const FSky It = Now == Weather::Clear ? Clear(Time, bSnow) : Cloudy(Time, Now == Weather::Fog, bSnow);

	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>();
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetActorRotation(It.From);  // given when it's spawned, this would come on top of how such a light is made
	UDirectionalLightComponent* SunLight = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
	SunLight->SetIntensity(It.Lux);
	SunLight->SetLightColor(It.Color);
	SunLight->SetLightSourceAngle(It.Wide);

	if (It.Picture)
	{
		// Only the lamps should light the haze.
		SunLight->SetVolumetricScatteringIntensity(0.0f);
		// Never solid, not even for a moment: a ball this size shoves the cars away.
		AActor* Dome = World->SpawnActor<AActor>();
		UStaticMeshComponent* Shell = NewObject<UStaticMeshComponent>(Dome);
		Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shell->SetRelativeScale3D(FVector(20000.0));
		Shell->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Shell->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_NightSky.M_NightSky")));
		if (UMaterialInstanceDynamic* Look = Shell->CreateDynamicMaterialInstance(0))
		{
			if (UTexture* Picture = LoadObject<UTexture>(nullptr, It.Picture))
			{
				Look->SetTextureParameterValue(TEXT("Sky"), Picture);
			}
			Look->SetScalarParameterValue(TEXT("Energy"), It.Energy);
			Look->SetScalarParameterValue(TEXT("Cloud"), It.Blur);
			Look->SetVectorParameterValue(TEXT("Tint"), It.Tint);
		}
		Shell->SetCastShadow(false);
		Shell->SetVisibleInRayTracing(false);
		Dome->SetRootComponent(Shell);
		Shell->RegisterComponent();
	}
	else
	{
		SunLight->SetAtmosphereSunLight(true);
		const auto Add = [World]<typename T>(T*, const TCHAR* Name) {
			AActor* Holder = World->SpawnActor<AActor>();
			T* Component = NewObject<T>(Holder, Name);
			Holder->SetRootComponent(Component);
			Component->RegisterComponent();
			return Component;
		};
		Add(static_cast<USkyAtmosphereComponent*>(nullptr), TEXT("Atmosphere"));
		UVolumetricCloudComponent* Clouds = Add(static_cast<UVolumetricCloudComponent*>(nullptr), TEXT("Clouds"));
		if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
		{
			Clouds->SetMaterial(Material);
		}
	}

	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetRealTimeCaptureEnabled(true);
	Sky->GetLightComponent()->SetIntensity(It.SkyLight);

	UExponentialHeightFogComponent* Fog = World->SpawnActor<AExponentialHeightFog>()->GetComponent();
	Fog->SetFogDensity(It.Fog);
	Fog->SetFogHeightFalloff(It.FogFalloff);
	Fog->SetVolumetricFog(true);
	if (It.Picture)
	{
		Fog->SetFogInscatteringColor(It.FogGlow);
		if (Now == Weather::Clear)
		{
			Fog->SetFogCutoffDistance(500000.0f);  // the sky has its own haze
		}
		Fog->SetVolumetricFogScatteringDistribution(0.55f);
		Fog->SetVolumetricFogDistance(16000.0f);
	}

	APostProcessVolume* Look = World->SpawnActor<APostProcessVolume>();
	Look->bUnbound = true;
	FPostProcessSettings& Settings = Look->Settings;
	Settings.bOverride_MotionBlurAmount = true;
	Settings.MotionBlurAmount = 0.35f;
	Settings.bOverride_BloomIntensity = true;
	Settings.BloomIntensity = 0.4f;
	Settings.bOverride_VignetteIntensity = true;
	Settings.VignetteIntensity = 0.25f;
	Settings.bOverride_AutoExposureBias = true;
	Settings.AutoExposureBias = It.Exposure;
	if (It.White > 0.0f)
	{
		Settings.bOverride_WhiteTemp = true;
		Settings.WhiteTemp = It.White;
	}
	if (It.bMeter)
	{
		// Against a low sun much of the picture went black, and the sky white:
		// each part gets some exposure of its own, and film gives in to the dark later.
		Settings.bOverride_LocalExposureHighlightContrastScale = true;
		Settings.LocalExposureHighlightContrastScale = 0.85f;
		Settings.bOverride_LocalExposureShadowContrastScale = true;
		Settings.LocalExposureShadowContrastScale = 0.75f;
		Settings.bOverride_FilmToe = true;
		Settings.FilmToe = 0.47f;
	}
	else
	{
		// The lamps never change, so neither does the camera: no pumping when a
		// dark car fills the picture.
		Settings.bOverride_AutoExposureMethod = true;
		Settings.AutoExposureMethod = AEM_Manual;
		Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		Settings.AutoExposureApplyPhysicalCameraExposure = false;
	}
}
