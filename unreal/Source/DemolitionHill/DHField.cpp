// SPDX-License-Identifier: GPL-3.0-or-later
// A round as others see it: what the host shows them, and where a guest has
// everybody in between.
#include "DHCar.h"

using dh::port::BodyNow;

void FDHField::Begin(double SimTime)
{
	if (SimTime == LastTime)
	{
		return;  // somebody else was first
	}
	LastTime = SimTime;
	if (bGuest)
	{
		TArray<FHeard> New;
		{
			FScopeLock Hold(&Post);
			Swap(New, Heard);
		}
		for (FHeard& Each : New)
		{
			View.heard(MoveTemp(Each.Shot), Each.When, Each.RoundTrip);
		}
		if (!Actors[Me]->CanRead())
		{
			return;
		}
		View.step(Actors[Me]->Read(), FPlatformTime::Seconds());
		if (View.fix().any)
		{
			Actors[Me]->Correct(View.fix());
		}
		if (View.ready())
		{
			const uint32 When = View.newest().go;
			Go = When == dh::port::kNotYet ? Never : int64(When);
			Tick = FMath::Max(FMath::FloorToInt64(View.present()), int64(0));
		}
		StepArcade();
		FScopeLock Hold(&Post);
		Aimed = {View.own, View.others, View.jumps, View.lifted, View.strayed, View.riding()};
		return;
	}
	if (bShared && Tick % dh::port::kTicksPerSnapshot == 0 && !Taking.Bodies.empty())
	{
		FScopeLock Hold(&Post);
		Taking.Tick = Tick;
		Taking.Go = Go;
		Shot = Taking;
		bShot = true;
	}
	++Tick;
	if (Go == Never && !bWaiting)
	{
		Go = Tick + FMath::RoundToInt64(Countdown * StepsPerSecond);
	}
	StepArcade();
}

void FDHField::StepArcade()
{
	FScopeLock Hold(&Lock);
	if (Arcade.on() && !Held())
	{
		Arcade.step(1.0 / StepsPerSecond, Race, !bGuest);
	}
}

void FDHField::Report(int32 Body, const dh::port::BodyState& State, const dh::vehicle::DriverInput& Input, bool bHorn, uint8 Resets)
{
	if (bShared && Tick % dh::port::kTicksPerSnapshot == 0)
	{
		const size_t Count = size_t(Actors.Num() + (Trailer ? 2 : 0));
		Taking.Bodies.resize(Count);
		Taking.Resets.resize(Count);
		Taking.Bodies[size_t(Body)] = {State, Input, bHorn};
		Taking.Resets[size_t(Body)] = Resets;
	}
}

bool FDHField::Follows(int32 Body, BodyNow& At) const
{
	if (!bGuest || !View.ready() || (Body == Me && !View.riding()))
	{
		return false;
	}
	At = View.shown(Body);
	return true;
}

bool FDHField::TakeShot(FShot& Out)
{
	FScopeLock Hold(&Post);
	const bool bNew = bShot;
	bShot = false;
	if (bNew)
	{
		Out = Shot;
	}
	return bNew;
}

void FDHField::Hear(dh::port::Snapshot&& Shot_, double When, double RoundTrip)
{
	FScopeLock Hold(&Post);
	Heard.Add({MoveTemp(Shot_), When, RoundTrip});
}

FDHField::FAim FDHField::Aim() const
{
	FScopeLock Hold(&Post);
	return Aimed;
}
