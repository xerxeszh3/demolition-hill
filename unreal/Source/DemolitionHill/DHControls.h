// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class APlayerController;
struct FDHBinding;

/** What a player does at the wheel. Each has a key or two and a gamepad button. */
enum class EDHAction : uint8
{
	Throttle,
	Brake,
	Left,
	Right,
	Handbrake,
	ShiftUp,
	ShiftDown,
	Gearbox,
	Reset,
	Horn,
	View,
	LookBack,
	Use,
	Count
};

/**
 * Which key does what. The actions, their keys and how they trade places are
 * those of Jim Smith's Demolition Hill (input_setup.gd). What the player chose is in
 * UDHUserSettings.
 */
namespace DHControls
{
	const TCHAR* Title(EDHAction What);
	const TCHAR* Note(EDHAction What);

	TArray<FDHBinding> Defaults();
	/** What was saved, without what makes no sense, and with what's missing. */
	void Clean(TArray<FDHBinding>& Bindings);

	/** Whether it can be used at all: some are needed to get to the menu and about in it. */
	bool Allowed(const FKey& Key);
	/**
	 * Gives it this key or button. Whoever had it keeps its other key, or gets
	 * the one this gave up. Returns who that was, or Count.
	 */
	EDHAction Bind(TArray<FDHBinding>& Bindings, EDHAction What, const FKey& Key);

	/** 0..1; sticks and triggers can be in between. */
	double Pull(const APlayerController& Player, EDHAction What);
	/** Since the last frame, however short. */
	bool Tapped(const APlayerController& Player, EDHAction What);
	/** Ctrl, or the left stick pulled back: what's used goes over the shoulder. */
	bool Backwards(const APlayerController& Player);
	/**
	 * Where the player looks, with the stick that nothing else needs: clockwise from
	 * straight ahead, in degrees. 0 when it's let go of.
	 */
	double Look(const APlayerController& Player);
	/** The menu was given this one. */
	void Used(const FKey& Key);
	/** Whether the gamepad was the last thing used, for what we tell the player to press. */
	bool OnGamepad();
	/** What the gamepad's button for a break is called. */
	const TCHAR* BreakButton();
	/** And the one that starts the next round. */
	const TCHAR* StartButton();

	FString Name(const FKey& Key);
	/** "W or Up", or "RT". */
	FString Keys(EDHAction What, bool bPad);
	/** What to press for it, on what's in use. */
	FString Hint(EDHAction What);
	/** All of it in a few lines. */
	FString Summary();
}
