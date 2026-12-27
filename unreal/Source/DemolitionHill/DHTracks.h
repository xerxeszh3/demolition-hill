// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include "dh/port/own_track.hpp"

/**
 * The tracks that players have drawn, a JSON file for each, and the ones that
 * come with the game. The files are like those of Jim Smith's Demolition Hill
 * (docs/MODDING.md there), so they can be passed from one game to the other.
 * What only his game knows is left alone.
 */
namespace DHTracks
{
	struct FEntry
	{
		FString Key;  // its file, without .json; one that comes with the game starts with *
		dh::port::OwnTrack Track;
		FString Trouble;  // why it can't be raced, or empty
		bool Ours() const { return Key.StartsWith(TEXT("*")); }
		FString Mod;  // whose it is, if it came with one: it can't be changed either
	};

	FString Folder();
	/** Those with files first, by name. Read once, and again after Look(). */
	const TArray<FEntry>& All();
	void Look();
	/** From what's in a file. */
	bool Read(const FString& Text, dh::port::OwnTrack& Track);
	/** By its key. A name will do too, without its spaces, as on the command line. */
	const FEntry* Find(const FString& Key);
	FString Name(const dh::port::OwnTrack& Track);

	/** Into its file, or a new one if Key is empty. Empty if it worked, or what went wrong. */
	FString Save(const dh::port::OwnTrack& Track, FString& Key);
	bool Delete(const FString& Key);

	/** What was being drawn when the game was closed. */
	void KeepDraft(const dh::port::OwnTrack& Track, const FString& Key);
	bool Draft(dh::port::OwnTrack& Track, FString& Key);
	void DropDraft();
}
