// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include "dh/port/gear.hpp"
#include "dh/port/mods.hpp"
#include "dh/port/own_track.hpp"

class UTexture2D;

/**
 * What players have added to the game: each mod a folder, a .zip or a single
 * .json in one place. They're the mods of Jim Smith's Demolition Hill
 * (docs/MODDING.md there): cars, paint jobs, accessories and tracks. What of them this game
 * can't do is said in its Notes.
 */
namespace DHMods
{
	struct FThing
	{
		dh::port::ModKind Kind;
		FString Id;  // "mod/file": the same tomorrow, unlike...
		int32 Number;  // ... what it goes by today, see dh/port/mods.hpp
	};
	struct FMod
	{
		FString Key;  // tidy, of its folder or file
		FString Name, Version, Author, About;
		bool bOn = true;
		TArray<FThing> Things;
		TArray<TPair<FString, dh::port::OwnTrack>> Tracks;  // by id
		TArray<FString> Troubles;  // what can't be used, and why
		TArray<FString> Notes;     // what can, but not all of it
	};

	FString Folder();
	/** Read once, and again after Look(). */
	const TArray<FMod>& All();
	void Look();
	void Switch(const FString& Key, bool bOn);
	/** Puts one there to begin with. Empty if it worked, or what went wrong. */
	FString AddExample();

	/** Of mods that are on. */
	TArray<FThing> Cars();
	/** Those that come with the game first. */
	TArray<FThing> PaintJobs();
	/** That go there, those that come with the game first. */
	TArray<FThing> Gear(dh::port::Mount Mount);
	/** What goes by that name and may be used, or -1. */
	int32 Find(dh::port::ModKind Kind, const FString& Id);

	/** What bots pick from, some of the time. */
	class FWardrobe
	{
	public:
		explicit FWardrobe(bool bModCars);
		dh::port::GearSet AnyGear(FRandomStream& Dice) const;
		int32 AnyCar(FRandomStream& Dice, int32 Otherwise) const;
		int32 AnyJob(FRandomStream& Dice) const;  // or none

		TArray<FThing> Jobs, ModCars;
		TArray<FThing> Bolts[dh::port::kMounts];
	};

	/** Has that paint job drawn for a car with that number, and hands it over: at once if it's there already. */
	void Draw(int32 Job, int32 Number, TFunction<void(UTexture2D*)> Then);
}
