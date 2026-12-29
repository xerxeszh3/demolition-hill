// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include "dh/port/updates.hpp"

class IHttpRequest;

/**
 * Finds out whether there's a newer version, and gets it. What's downloaded is
 * the installer, which has to match the checksum that GitHub lists for it. It
 * puts the new version over this one, wherever that is, once the game has quit,
 * and starts it. Which versions count is up to dh/port/updates.hpp.
 */
class FDHUpdates : public TSharedFromThis<FDHUpdates>
{
public:
	enum class EState { Unknown, Looking, Known, Loading, Ready, Handed, Failed };

	~FDHUpdates();

	/** This version, "0.4.0". For tests -updates=0.2.0 says otherwise. */
	static FString Running();
	/** Whether there's any point in asking: not when it's played from the editor. */
	static bool Wanted();
	/** Whether this copy can be updated from within. If not, there's still the page to download from. */
	static bool CanInstall();
	/** The player's choice, or until there's one, betas for whoever runs one. */
	static bool Betas();
	void SetBetas(bool bBetas);

	/** Takes away what the last update has left behind. */
	void Clean() const;
	void Look();
	void Load();
	/** Hands over to the installer and quits. */
	void Install();

	EState State() const { return Now; }
	/** The version there is to get, if any. */
	FString Newer() const { return Offer ? FString(UTF8_TO_TCHAR(Offer->version.c_str())) : FString(); }
	/** It's an older one: the way back from the betas. */
	bool Back() const;
	/** Something finished has been published. */
	bool Any() const { return All.stable.has_value(); }
	double Size() const { return Offer ? double(Offer->size) : 0.0; }
	/** 0..1 */
	double Share() const;
	const FString& Trouble() const { return Wrong; }
	/** In a word or two. */
	FString Says() const;
	/** For tests. */
	const TCHAR* Name() const;
	/** Goes up whenever the page has to change. */
	int32 Changes = 0;

private:
	void Turn(EState To, const FString& Why = FString());
	void Choose();
	static FString Folder();
	/** Where the game is. */
	static FString Home();

	EState Now = EState::Unknown;
	FString Wrong;
	dh::port::Channels All;
	std::optional<dh::port::Download> Offer;
	FString Setup;
	int64 Loaded = 0;
	TSharedPtr<IHttpRequest> Request;
};
