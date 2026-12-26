// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHNet.h"

#include "IPAddress.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

#include "DHSettings.h"
#include "DemolitionHill.h"

using dh::port::Address;

namespace
{
	constexpr double AskEvery = 1.5;     // s
	constexpr double ForgetAfter = 5.0;  // s
	constexpr uint32 Everybody = 0xffffffffu;
	constexpr uint32 Loopback = 0x7f000001u;

	ISocketSubsystem* Sockets() { return ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM); }

	TSharedRef<FInternetAddr> ToUnreal(Address To)
	{
		const TSharedRef<FInternetAddr> Addr = Sockets()->CreateInternetAddr();
		Addr->SetIp(uint32(To >> 16));
		Addr->SetPort(int32(To & 0xffff));
		return Addr;
	}

	/** IPv4 that another PC could reach. */
	TArray<uint32> Reachable()
	{
		TArray<TSharedPtr<FInternetAddr>> All;
		Sockets()->GetLocalAdapterAddresses(All);
		TArray<uint32> Ips;
		for (const TSharedPtr<FInternetAddr>& Each : All)
		{
			if (Each.IsValid() && Each->GetRawIp().Num() == 4)
			{
				uint32 Ip = 0;
				Each->GetIp(Ip);
				const bool bNowhere = Ip == 0 || Ip >> 24 == 127 || Ip >> 16 == 0xa9fe;
				if (!bNowhere)
				{
					Ips.AddUnique(Ip);
				}
			}
		}
		return Ips;
	}
	/** 100.64.0.0/10, which Tailscale hands out. */
	bool IsTailscale(uint32 Ip) { return Ip >> 22 == 0x6440u >> 6; }
	/**
	 * This PC's there, or 0. Unreal lists no VPNs, so this asks which address
	 * would be used for one of Tailscale's own; that sends nothing.
	 */
	uint32 OnTailscale()
	{
		uint32 Ip = 0;
		if (FSocket* Probe = Sockets()->CreateSocket(NAME_DGram, TEXT("Demolition Hill, way out"), FNetworkProtocolTypes::IPv4))
		{
			const TSharedRef<FInternetAddr> Mine = Sockets()->CreateInternetAddr();
			if (Probe->Connect(*ToUnreal(dh::port::address_of(0x64646464u, 9))))
			{
				Probe->GetAddress(*Mine);
				Mine->GetIp(Ip);
			}
			Probe->Close();
			Sockets()->DestroySocket(Probe);
		}
		return IsTailscale(Ip) ? Ip : 0;
	}
}

FDHNet::FDHNet() : Out(uint32(FPlatformTime::Cycles())), In(uint32(FPlatformTime::Cycles()) * 31u)
{
	const TCHAR* Line = FCommandLine::Get();
	float Lag = 0.0f, Jitter = 0.0f, Loss = 0.0f;
	FParse::Value(Line, TEXT("-netlag="), Lag);
	FParse::Value(Line, TEXT("-netjitter="), Jitter);
	FParse::Value(Line, TEXT("-netloss="), Loss);
	// Each way: whoever is told to have a bad line has it coming and going.
	for (dh::port::BadRoad* Road : {&Out, &In})
	{
		Road->lag = FMath::Clamp(Lag, 0.0f, 2000.0f) * 0.001;
		Road->jitter = FMath::Clamp(Jitter, 0.0f, 1000.0f) * 0.001;
		Road->loss = FMath::Clamp(Loss, 0.0f, 90.0f) * 0.01;
	}
	bLocal = FParse::Param(Line, TEXT("netlocal")) || UDHUserSettings::Testing();
}

FDHNet::~FDHNet()
{
	Leave();
	Close();
	FDHLink::FinishClosing();
}

bool FDHNet::Open(uint16 Port)
{
	Close();
	Socket = Sockets()->CreateSocket(NAME_DGram, TEXT("Demolition Hill"), FNetworkProtocolTypes::IPv4);
	if (!Socket)
	{
		return false;
	}
	int32 Size = 0;
	Socket->SetNonBlocking(true);
	Socket->SetBroadcast(true);
	Socket->SetReceiveBufferSize(1 << 20, Size);
	Socket->SetSendBufferSize(1 << 20, Size);
	if (!Socket->Bind(*ToUnreal(dh::port::address_of(bLocal ? Loopback : 0u, Port))))
	{
		Close();
		return false;
	}
	return true;
}

void FDHNet::Close()
{
	if (Socket)
	{
		Socket->Close();
		Sockets()->DestroySocket(Socket);
		Socket = nullptr;
	}
}

bool FDHNet::StartHosting(const FString& Name, const dh::port::Look& Look)
{
	Leave();
	if (!Open(dh::port::kNetPort))
	{
		return false;
	}
	Host = std::make_unique<dh::port::HostSession>(TCHAR_TO_UTF8(*Name), Look);
	FString Given;
	FParse::Value(FCommandLine::Get(), TEXT("-code="), Given);
	const std::string Known = dh::port::read_code(TCHAR_TO_UTF8(*Given));
	if (!bLocal || !Known.empty())
	{
		const FString New = Known.empty() ? FDHLink::NewCode() : FString(Known.c_str());
		Link = FDHLink::Host(New, dh::port::kNetPort);
		ItsCode = Link ? FString(dh::port::write_code(TCHAR_TO_UTF8(*New)).c_str()) : FString();
	}
	return true;
}

bool FDHNet::JoinByCode(const FString& Code, const FString& Name, const dh::port::Look& Look)
{
	Leave();
	Link = FDHLink::Join(Code);
	if (!Link)
	{
		Trouble = TEXT("This copy of the game can't join by code. Ask the host for an address.");
		return false;
	}
	ItsCode = dh::port::write_code(TCHAR_TO_UTF8(*Code)).c_str();
	MyName = Name;
	MyLook = Look;
	return true;
}

FString FDHNet::Why() const
{
	if (!Guest)
	{
		return Trouble;
	}
	const FString Said = UTF8_TO_TCHAR(Guest->why().c_str());
	// It would name a port on this PC.
	return Link && Said.StartsWith(TEXT("No answer from")) ? FString::Printf(TEXT("The game with the code %s doesn't answer."), *ItsCode) : Said;
}

bool FDHNet::Join(Address To, const FString& Name, const dh::port::Look& Look)
{
	Leave();
	if (!Open(0))
	{
		return false;
	}
	Guest = std::make_unique<dh::port::GuestSession>(To, TCHAR_TO_UTF8(*Name), Look, FPlatformTime::Seconds());
	return true;
}

void FDHNet::Leave()
{
	if (Host)
	{
		Host->close();
	}
	if (Guest)
	{
		Guest->leave();
	}
	Flush();
	Host.reset();
	Guest.reset();
	Link.Reset();
	ItsCode.Reset();
	bWasIn = false;
	Round.reset();
	Close();
}

int32 FDHNet::MyCar() const
{
	return Round ? Round->car_of(Guest ? Guest->id() : 0) : INDEX_NONE;
}

void FDHNet::Send(const dh::port::Packet& Packet)
{
	int32 Sent = 0;
	if (Socket)
	{
		Socket->SendTo(Packet.data.data(), int32(Packet.data.size()), Sent, *ToUnreal(Packet.peer));
	}
}

void FDHNet::Flush()
{
	std::vector<dh::port::Packet> All = Host ? Host->take() : Guest ? Guest->take() : std::vector<dh::port::Packet>();
	const double Now = FPlatformTime::Seconds();
	for (dh::port::Packet& Each : All)
	{
		if (Out.bad())
		{
			Out.put(std::move(Each), Now);
		}
		else
		{
			Send(Each);
		}
	}
	for (const dh::port::Packet& Each : Out.take(Now))
	{
		Send(Each);
	}
}

void FDHNet::Take(const dh::port::Packet& Packet, double Now)
{
	if (Host)
	{
		Host->receive(Packet, Now);
	}
	else if (Guest)
	{
		Guest->receive(Packet, Now);
	}
	else
	{
		dh::port::Found Game;
		if (dh::port::read_found(Packet, Game) && Games.Num() < 32)
		{
			FFound* Known = Games.FindByPredicate([&Game](const FFound& Each) { return Each.Game.at == Game.at; });
			(Known ? *Known : Games.AddDefaulted_GetRef()) = {Game, Now};
		}
	}
}

void FDHNet::Tick()
{
	const double Now = FPlatformTime::Seconds();
	if (Socket)
	{
		uint8 Data[2048];
		int32 Size = 0;
		const TSharedRef<FInternetAddr> From = Sockets()->CreateInternetAddr();
		// Windows reports a port that nobody listens on as an error of ours; read on.
		for (int32 i = 0; i < 4000; ++i)
		{
			uint32 Pending = 0;
			if (!Socket->HasPendingData(Pending))
			{
				break;
			}
			if (!Socket->RecvFrom(Data, sizeof(Data), Size, *From) || Size <= 0)
			{
				continue;
			}
			uint32 Ip = 0;
			From->GetIp(Ip);
			dh::port::Packet Packet{dh::port::address_of(Ip, uint16(From->GetPort())), dh::port::Bytes(Data, Data + Size)};
			if (In.bad())
			{
				In.put(std::move(Packet), Now);
			}
			else
			{
				Take(Packet, Now);
			}
		}
		for (const dh::port::Packet& Each : In.take(Now))
		{
			Take(Each, Now);
		}
	}
	if (Searching())
	{
		const FDHLink::EState State = Link->State();
		if (State == FDHLink::EState::Ready)
		{
			if (Open(0))
			{
				Guest = std::make_unique<dh::port::GuestSession>(dh::port::address_of(Loopback, Link->Port()), TCHAR_TO_UTF8(*MyName), MyLook, Now);
			}
		}
		else if (State != FDHLink::EState::Starting)
		{
			const FString Which = ItsCode;
			Leave();
			Trouble = State == FDHLink::EState::Nobody ? FString::Printf(TEXT("Nobody's hosting a game with the code %s. Every lobby has a new one: ask for the latest."), *Which)
				: State == FDHLink::EState::Lost ? FString(TEXT("The way to the host broke off. Try again.")) : FString(TEXT("Can't reach the internet to look for that code."));
		}
	}
	if (Host)
	{
		Host->update(Now);
	}
	if (Guest)
	{
		Guest->update(Now);
		bWasIn |= Guest->in();
		// What the host said last has been read by now.
		if (Link && Link->State() == FDHLink::EState::Lost && !Guest->over())
		{
			Guest->lose("The connection to the host is gone.");
		}
	}
	Flush();
	Games.RemoveAll([Now](const FFound& Each) { return Now - Each.Seen > ForgetAfter; });
}

void FDHNet::Seek()
{
	const double Now = FPlatformTime::Seconds();
	if (Online() || Now - Asked < AskEvery || (!Socket && !Open(0)))
	{
		return;
	}
	Asked = Now;
	const dh::port::Bytes Question = dh::port::ask_who_hosts();
	if (bLocal)
	{
		Send({dh::port::address_of(Loopback, dh::port::kNetPort), Question});
		return;
	}
	Send({dh::port::address_of(Everybody, dh::port::kNetPort), Question});
	// That goes out by one door only; knock on the others as well.
	for (const uint32 Ip : Reachable())
	{
		if (!IsTailscale(Ip))
		{
			Send({dh::port::address_of(Ip | 0xffu, dh::port::kNetPort), Question});
		}
	}
}

const TArray<FString>& FDHNet::Addresses()
{
	const double Now = FPlatformTime::Seconds();
	if (OwnAt > 0.0 && Now - OwnAt < ForgetAfter)
	{
		return Own;
	}
	OwnAt = Now;
	Own.Reset();
	TArray<uint32> Ips = Reachable();
	if (const uint32 Ip = OnTailscale())
	{
		Ips.Remove(Ip);
		Ips.Insert(Ip, 0);
	}
	for (const uint32 Ip : Ips)
	{
		Own.Add(FString(dh::port::write_address(dh::port::address_of(Ip, dh::port::kNetPort)).c_str()) + (IsTailscale(Ip) ? TEXT(" (Tailscale)") : TEXT("")));
	}
	return Own;
}
