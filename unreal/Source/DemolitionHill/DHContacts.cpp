// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHContacts.h"

#include "Chaos/ContactModification.h"
#include "Chaos/SimCallbackObject.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "PBDRigidsSolver.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

#include "DHCar.h"

namespace
{
	constexpr double Steep = 0.5;  // more than this much of a push goes up: leave it out

	Chaos::FSingleParticlePhysicsProxy* ProxyOf(const ADHCar* Car)
	{
		const UPrimitiveComponent* Body = Car ? Cast<UPrimitiveComponent>(Car->GetRootComponent()) : nullptr;
		return Body ? Body->BodyInstance.GetPhysicsActorHandle() : nullptr;
	}
}

class FDHPushes : public Chaos::TSimCallbackObject<Chaos::FSimCallbackNoInput, Chaos::FSimCallbackNoOutput, Chaos::ESimCallbackOptions::ContactModification>
{
public:
	Chaos::FSingleParticlePhysicsProxy* Mine = nullptr;
	TArray<Chaos::FSingleParticlePhysicsProxy*> Others;

private:
	virtual void OnContactModification_Internal(Chaos::FCollisionContactModifier& Modifier) override
	{
		Chaos::FGeometryParticleHandle* Me = Mine ? Mine->GetHandle_LowLevel() : nullptr;
		if (!Me)
		{
			return;
		}
		for (Chaos::FContactPairModifier& Pair : Modifier.GetContacts(Me))
		{
			const Chaos::FGeometryParticleHandle* Other = Pair.GetOtherParticle(Me);
			if (!Others.ContainsByPredicate([Other](Chaos::FSingleParticlePhysicsProxy* Each) { return Each->GetHandle_LowLevel() == Other; }))
			{
				continue;
			}
			for (int32 i = 0; i < Pair.GetNumContacts(); ++i)
			{
				const FVector Normal = Pair.GetWorldNormal(i);
				if (FMath::Abs(Normal.Z) > Steep)
				{
					Pair.SetContactPointDisabled(i);
				}
				else
				{
					Pair.ModifyWorldNormal(Normal.GetSafeNormal2D(), i);
				}
			}
		}
	}
};

void FDHContacts::Start(UWorld* World, const ADHCar* Mine, const TArray<const ADHCar*>& Others)
{
	Stop();
	FPhysScene* Scene = World->GetPhysicsScene();
	if (!Scene || !Scene->GetSolver())
	{
		return;
	}
	In = World;
	Pushes = Scene->GetSolver()->CreateAndRegisterSimCallbackObject_External<FDHPushes>();
	Pushes->Mine = ProxyOf(Mine);
	for (const ADHCar* Each : Others)
	{
		if (Chaos::FSingleParticlePhysicsProxy* Proxy = ProxyOf(Each); Proxy && Each != Mine)
		{
			Pushes->Others.Add(Proxy);
		}
	}
}

void FDHContacts::Stop()
{
	UWorld* World = In.Get();
	if (Pushes && World && World->GetPhysicsScene() && World->GetPhysicsScene()->GetSolver())
	{
		World->GetPhysicsScene()->GetSolver()->UnregisterAndFreeSimCallbackObject_External(Pushes);
	}
	Pushes = nullptr;
}
