// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHLink.h"

#include "Async/Async.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"

#include "DemolitionHill.h"

namespace
{
	constexpr float Goodbye = 0.3f;  // s

	/** The library's functions, all or none. */
	struct FLibrary
	{
		bool (*NewCode)(char* Out) = nullptr;
		void* (*Host)(const char* Code, uint16 Port) = nullptr;
		void* (*Join)(const char* Code) = nullptr;
		int32 (*State)(const void* Link) = nullptr;
		uint16 (*Port)(const void* Link) = nullptr;
		int32 (*Route)(const void* Link) = nullptr;
		void (*Close)(void* Link) = nullptr;
		bool bThere = false;

		FLibrary()
		{
#if PLATFORM_LINUX
			const TCHAR* Name = TEXT("Binaries/Linux/libdh_link.so");
#else
			const TCHAR* Name = TEXT("Binaries/Win64/dh_link.dll");
#endif
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / Name);
			void* Handle = FPaths::FileExists(File) ? FPlatformProcess::GetDllHandle(*File) : nullptr;
			if (!Handle)
			{
				UE_LOG(LogDemolitionHill, Display, TEXT("No joining by code: there's no %s"), *File);
				return;
			}
			const auto Find = [Handle](auto& Function, const TCHAR* Name) {
				Function = reinterpret_cast<std::remove_reference_t<decltype(Function)>>(FPlatformProcess::GetDllExport(Handle, Name));
				return Function != nullptr;
			};
			bThere = Find(NewCode, TEXT("dh_link_new_code")) && Find(Host, TEXT("dh_link_host")) && Find(Join, TEXT("dh_link_join")) && Find(State, TEXT("dh_link_state"))
				&& Find(Port, TEXT("dh_link_port")) && Find(Route, TEXT("dh_link_route")) && Find(Close, TEXT("dh_link_close"));
			// Stays loaded: its threads may be at work until the very end.
		}
	};
	const FLibrary& Library()
	{
		static const FLibrary It;
		return It;
	}

	TArray<TFuture<void>> Closing;
}

bool FDHLink::Available()
{
	return Library().bThere;
}

FString FDHLink::NewCode()
{
	char Letters[11] = {};
	return Available() && Library().NewCode(Letters) ? FString(ANSI_TO_TCHAR(Letters)) : FString();
}

TUniquePtr<FDHLink> FDHLink::Host(const FString& Code, uint16 Port)
{
	void* New = Available() ? Library().Host(TCHAR_TO_ANSI(*Code), Port) : nullptr;
	return TUniquePtr<FDHLink>(New ? new FDHLink(New) : nullptr);
}

TUniquePtr<FDHLink> FDHLink::Join(const FString& Code)
{
	void* New = Available() ? Library().Join(TCHAR_TO_ANSI(*Code)) : nullptr;
	return TUniquePtr<FDHLink>(New ? new FDHLink(New) : nullptr);
}

FDHLink::~FDHLink()
{
	Closing.RemoveAll([](const TFuture<void>& Each) { return Each.IsReady(); });
	Closing.Add(Async(EAsyncExecution::Thread, [Old = Link] {
		FPlatformProcess::Sleep(Goodbye);
		Library().Close(Old);
	}));
}

void FDHLink::FinishClosing()
{
	for (const TFuture<void>& Each : Closing)
	{
		Each.Wait();
	}
	Closing.Reset();
}

FDHLink::EState FDHLink::State() const
{
	return static_cast<EState>(Library().State(Link));
}

FDHLink::ERoute FDHLink::Route() const
{
	return static_cast<ERoute>(Library().Route(Link));
}

uint16 FDHLink::Port() const
{
	return Library().Port(Link);
}
