// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

/**
 * A way to a game over the internet, by its code (unreal/Link, in Rust, which
 * the game loads if it's there). To the rest of the game it's a port on this
 * PC. Game thread only; the work is done on threads of its own.
 */
class FDHLink
{
public:
	/** As lib.rs has them. */
	enum class EState : int32
	{
		Starting,
		Ready,
		Offline,  // can't reach the internet
		Nobody,   // no game with that code
		Lost,     // it was ready, and isn't any more
	};
	enum class ERoute : int32
	{
		Unknown,
		Direct,
		Relay,
	};

	/** Whether this copy of the game has it at all. */
	static bool Available();
	/** Empty if there's none to be had. */
	static FString NewCode();
	/** To the game on that port of this PC. Codes as dh::port::read_code gives them. */
	static TUniquePtr<FDHLink> Host(const FString& Code, uint16 Port);
	static TUniquePtr<FDHLink> Join(const FString& Code);
	/** Closes it a moment later, so that a goodbye still gets through. */
	~FDHLink();
	/** Until all of them are closed: at the end of the game. */
	static void FinishClosing();

	EState State() const;
	ERoute Route() const;
	/** Joining: where the host is to be found on this PC, once it's ready. */
	uint16 Port() const;

private:
	explicit FDHLink(void* InLink) : Link(InLink) {}
	void* Link;
};
