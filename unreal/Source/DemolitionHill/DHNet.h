// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"

#include <memory>
#include <optional>
#include <vector>

#include "dh/port/session.hpp"

class FSocket;

/**
 * The socket under dh::port's HostSession and GuestSession, which do the
 * talking. Lives in UDHSession, from the menu through every round until
 * somebody leaves. Game thread only.
 *
 * Command line, for tests: -netlag=, -netjitter= (ms each way), -netloss=
 * (percent), -netlocal (this PC only).
 */
class FDHNet
{
public:
	FDHNet();
	~FDHNet();

	/** False if the port is taken. */
	bool StartHosting(const FString& Name, const dh::port::Look& Look);
	bool Join(dh::port::Address Address, const FString& Name, const dh::port::Look& Look);
	/** Says goodbye. */
	void Leave();
	/** Every frame. */
	void Tick();
	/** Sends what there is, without waiting for the next frame. */
	void Flush();

	dh::port::HostSession* Hosting() const { return Host.get(); }
	dh::port::GuestSession* Visiting() const { return Guest.get(); }
	bool Online() const { return Host || Guest; }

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
	dh::port::BadRoad Out, In;
	TArray<FFound> Games;
	double Asked = 0.0;
	TArray<FString> Own;
	double OwnAt = 0.0;
	bool bLocal = false;
};
