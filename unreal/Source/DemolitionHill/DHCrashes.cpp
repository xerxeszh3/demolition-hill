// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHCrashes.h"

#include "Components/PrimitiveComponent.h"

#include "DHCar.h"
#include "DHTrack.h"
#include "DHTrailer.h"

using dh::port::CrashBody;

FDHCrashes::FDHCrashes(const ADHTrack* Track) : All(Track->Shape()) {}

int32 FDHCrashes::Add(ADHCar* Car, const dh::port::CarSetup& Spec)
{
	All.bodies.push_back(Spec.indestructible ? CrashBody::solid(Spec, dh::port::truck_boxes(Spec)) : CrashBody::car(Spec));
	return Cars.Add(Car);
}

int32 FDHCrashes::Add(ADHTrailer* Its, const dh::port::CarSetup& Spec)
{
	All.bodies.push_back(CrashBody::solid(Spec, dh::port::trailer_boxes()));
	All.bodies.back().drives = false;
	Trailer = Its;
	return TrailerIndex = Cars.Add(nullptr);
}

void FDHCrashes::Begin(double SimTime, double DeltaTime)
{
	if (SimTime == LastTime)
	{
		return;
	}
	LastTime = SimTime;
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		CrashBody& It = Body(i);
		It.there = Cars[i] ? Cars[i]->CanRead() : Trailer->CanRead();
		if (It.there)
		{
			It.state = Cars[i] ? Cars[i]->Read() : Trailer->Now().body;
			if (Cars[i])
			{
				Cars[i]->BeforeCrashes(It);
			}
		}
	}
	All.step(DeltaTime);
	for (int32 i = 0; i < Cars.Num(); ++i)
	{
		if (Cars[i])
		{
			Cars[i]->AfterCrashes(Body(i));
		}
	}
}

void FDHCrashes::Push(int32 Index, const dh::port::Vec3& Force, const dh::port::Vec3& Point)
{
	if (Cars[Index])
	{
		Cars[Index]->TakePush(Body(Index).state, Force, Point);
	}
}

uint64 FDHCrashes::Who(const AActor* Actor, const UPrimitiveComponent* Part) const
{
	if (Part && Part->GetCollisionObjectType() == Wall)
	{
		return uint64(dh::port::kWall + 1);
	}
	const int32 Index = Actor && Actor == Trailer ? TrailerIndex : Cars.IndexOfByPredicate([Actor](const ADHCar* Car) { return Car && Car == Actor; });
	return Index != INDEX_NONE ? uint64(Index + 1) : uint64(uintptr_t(Part));
}
