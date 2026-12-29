// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

namespace dh::port
{
	struct CarSetup;
	struct Pose;
	struct Vec3;
}
class ADHCar;
class UWorld;
class FDHPushes;

/**
 * On a guest, the others go where the host has them, whatever's in the way,
 * so they can end up some way inside the player's car. Its body is low, and
 * the shortest way out of there would be up: it would be thrown on their
 * roofs. This lets other cars push it aside only. If the host has it up there,
 * the host's corrections see to that.
 */
class FDHContacts
{
public:
	~FDHContacts() { Stop(); }
	/** Once they're all there. */
	void Start(UWorld* World, const ADHCar* Mine, const TArray<const ADHCar*>& Others);
	void Stop();

	/** Game thread, once a frame: pieces that lie about fly out of this car's way. It doesn't feel them. */
	static void Kick(const UWorld* World, const dh::port::CarSetup& Car, const dh::port::Pose& Pose, const dh::port::Vec3& Velocity, double DeltaSeconds);

private:
	TWeakObjectPtr<UWorld> In;
	FDHPushes* Pushes = nullptr;
};
