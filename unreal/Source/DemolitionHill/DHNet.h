// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include <memory>
#include <optional>
#include <vector>

#include "dh/port/session.hpp"

#include "DHLink.h"

class FSocket;

/**
 * The socket under dh::port's HostSession and GuestSession, which do the
 * talking. Lives in UDHSession, from the menu through every round until
 * somebody leaves. Game thread only.
 *
 * Command line, for tests: -netlag=, -netjitter= (ms each way), -netloss=
 * (percent), -netlocal (this PC only), -code= (host with that code, not a new one).
 */
class FDHNet
{
public:
	FDHNet();
	~FDHNet();

	/** False if the port is taken. */
	bool StartHosting(const FString& Name, const dh::port::Look& Look);
	bool Join(dh::port::Address Address, const FString& Name, const dh::port::Look& Look);
	/** Over the internet. Looks for the host first; if that fails, Trouble says why. */
	bool JoinByCode(const FString& Code, const FString& Name, const dh::port::Look& Look);
	/** Says goodbye. */
	void Leave();
	/** Every frame. */
	void Tick();
	/** Sends what there is, without waiting for the next frame. */
	void Flush();

	dh::port::HostSession* Hosting() const { return Host.get(); }
	dh::port::GuestSession* Visiting() const { return Guest.get(); }
	/** Still looking for the game with that code. */
	bool Searching() const { return Link && !Host && !Guest; }
	bool Online() const { return Host || Guest || Searching(); }

	/** Of the game we're in or looking for, as friends type it. Empty without one. */
	const FString& Code() const { return ItsCode; }
	/** What becomes of it, if we have one. */
	FDHLink::EState LinkState() const { return Link ? Link->State() : FDHLink::EState::Offline; }
	/** Our packets go through somebody else's server, a guest's only. */
	bool Relayed() const { return Guest && Link && Link->Route() == FDHLink::ERoute::Relay; }
	/** Why a guest's game is over. */
	FString Why() const;

	/** What's being played, for as long as it is. */
	std::optional<dh::port::RoundConfig> Round;
	/** Which car of it is ours. */
	int32 MyCar() const;
	/** Why we're not in a game any more, until the menu has said so. */
	FString Trouble;

	/** Asks round the local network; only while somebody's looking. */
	void Seek();
	struct FFound
	{
		dh::port::Found Game;
		double Seen;
	};
	const TArray<FFound>& Found() const { return Games; }

	/** This PC's addresses that others may reach, VPNs first. */
	const TArray<FString>& Addresses();

private:
	bool Open(uint16 Port);
	void Close();
	void Send(const dh::port::Packet& Packet);
	void Take(const dh::port::Packet& Packet, double Now);

	FSocket* Socket = nullptr;
	std::unique_ptr<dh::port::HostSession> Host;
	std::unique_ptr<dh::port::GuestSession> Guest;
	TUniquePtr<FDHLink> Link;
	FString ItsCode;
	FString MyName;  // while searching
	dh::port::Look MyLook;
	bool bWasIn = false;
	dh::port::BadRoad Out, In;
	TArray<FFound> Games;
	double Asked = 0.0;
	TArray<FString> Own;
	double OwnAt = 0.0;
	bool bLocal = false;
};
