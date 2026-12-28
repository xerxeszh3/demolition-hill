// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include "dh/port/crash.hpp"

class ADHCar;
class ADHTrailer;
class ADHTrack;

/**
 * Crashes between everybody on the track (dh::port::Crashes): worked out all
 * at once by whatever moves first in a physics step, before Unreal moves
 * anything. Unreal itself only keeps the cars' rigid cores apart, and the full
 * boxes off the ground.
 */
struct FDHCrashes
{
	/** What the walls collide as; everything else that stands still is ground. See DefaultEngine.ini. */
	static constexpr ECollisionChannel Wall = ECC_GameTraceChannel1;

	explicit FDHCrashes(const ADHTrack* Track);
	/** Before play begins. Returns which body it is. */
	int32 Add(ADHCar* Car, const dh::port::CarSetup& Spec);
	int32 Add(ADHTrailer* Trailer, const dh::port::CarSetup& Spec);

	/** Physics thread, by whatever moves before it does anything else in a step. */
	void Begin(double SimTime, double DeltaTime);
	dh::port::CrashBody& Body(int32 Index) { return All.bodies[size_t(Index)]; }
	/** What a body feels from somebody's wheels on top of it, N and m in the world. */
	void Push(int32 Index, const dh::port::Vec3& Force, const dh::port::Vec3& Point);

	/** Game thread: whom a knock came from, the same as in a Press. */
	uint64 Who(const AActor* Actor, const UPrimitiveComponent* Part) const;
	static uint64 Who(const dh::port::Press& Press) { return uint64(Press.other + 1); }

	dh::port::Crashes All;

private:
	TArray<ADHCar*> Cars;  // in order; null for the trailer
	ADHTrailer* Trailer = nullptr;
	int32 TrailerIndex = INDEX_NONE;
	double LastTime = -1.0;
};
