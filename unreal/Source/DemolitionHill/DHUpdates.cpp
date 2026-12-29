// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHUpdates.h"

#include "GeneralProjectSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "DHSettings.h"
#include "DemolitionHill.h"

namespace
{
	constexpr float Patience = 15.0f;  // s, for the list, and without a sign of life when loading

	FString Text(std::string_view From)
	{
		return FString(UTF8_TO_TCHAR(std::string(From).c_str()));
	}

	/** Keeps what comes in, and its checksum. Never more than it should be. */
	class FDHKeeper : public FArchive
	{
	public:
		FDHKeeper(const FString& File, int64 InMost) : Most(InMost), To(IFileManager::Get().CreateFileWriter(*File))
		{
			SetIsSaving(true);
			if (!To)
			{
				SetError();
			}
		}
		virtual void Serialize(void* Data, int64 Size) override
		{
			if (IsError() || Size <= 0)
			{
				return;
			}
			if (Came + Size > Most)
			{
				SetError();
				return;
			}
			Came += Size;
			Sum.add(static_cast<const uint8*>(Data), size_t(Size));
			To->Serialize(Data, Size);
			if (To->IsError())
			{
				SetError();
			}
		}
		virtual int64 Tell() override { return Came; }
		virtual int64 TotalSize() override { return Came; }
		virtual FString GetArchiveName() const override { return TEXT("DHUpdate"); }
		/** Whether all of it is there and as it was published. */
		bool Finish(const std::string& Sha256)
		{
			const bool bClosed = To && To->Close();
			To.Reset();
			return bClosed && !IsError() && Came == Most && Sum.hex() == Sha256;
		}
		/** The disk is full, or it can't write there. */
		bool Stuck() const { return !To || To->IsError(); }

	private:
		const int64 Most;
		int64 Came = 0;
		TUniquePtr<FArchive> To;
		dh::port::Sha256 Sum;
	};

	TSharedRef<IHttpRequest> Ask(const FString& Url)
	{
		const TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
		Request->SetVerb(TEXT("GET"));
		Request->SetURL(Url);
		Request->SetHeader(TEXT("User-Agent"), TEXT("demolition-hill"));
		Request->SetActivityTimeout(Patience);
		return Request;
	}
}

FDHUpdates::~FDHUpdates()
{
	if (Request)
	{
		Request->OnProcessRequestComplete().Unbind();
		Request->OnRequestProgress64().Unbind();
		Request->CancelRequest();
	}
}

FString FDHUpdates::Running()
{
	FString Version = GetDefault<UGeneralProjectSettings>()->ProjectVersion;
#if !UE_BUILD_SHIPPING
	FParse::Value(FCommandLine::Get(), TEXT("-updates="), Version);
#endif
	return Version;
}

bool FDHUpdates::Wanted()
{
#if WITH_EDITOR || !UE_BUILD_SHIPPING
	FString Version;
	return FParse::Value(FCommandLine::Get(), TEXT("-updates="), Version);
#else
	return dh::port::is_version(TCHAR_TO_UTF8(*Running())) && !UDHUserSettings::Testing();
#endif
}

FString FDHUpdates::Home()
{
	FString Folder = FPaths::ConvertRelativePathToFull(FPaths::RootDir());
	FPaths::NormalizeDirectoryName(Folder);
	return Folder;
}

FString FDHUpdates::Folder()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Update"));
}

bool FDHUpdates::CanInstall()
{
#if PLATFORM_WINDOWS && UE_BUILD_SHIPPING
	// The way package.bat lays it out, and somewhere that needs no administrator.
	IFileManager& Files = IFileManager::Get();
	if (!Files.FileExists(*(Home() / TEXT("DemolitionHill.exe"))) || !Files.DirectoryExists(*(Home() / TEXT("DemolitionHill/Content/Paks"))))
	{
		return false;
	}
	const FString Trial = Home() / TEXT("update-trial.tmp");
	const TUniquePtr<FArchive> Can(Files.CreateFileWriter(*Trial, FILEWRITE_Silent));
	const bool bCan = Can && Can->Close();
	Files.Delete(*Trial, false, false, true);
	return bCan;
#else
	return Wanted();  // as far as it goes, for tests
#endif
}

bool FDHUpdates::Betas()
{
	const FString& Channel = UDHUserSettings::Get()->UpdateChannel;
	return Channel.IsEmpty() ? dh::port::is_beta(TCHAR_TO_UTF8(*Running())) : Channel == TEXT("beta");
}

void FDHUpdates::SetBetas(bool bBetas)
{
	UDHUserSettings::Get()->UpdateChannel = bBetas ? TEXT("beta") : TEXT("release");
	UDHUserSettings::Get()->SaveSettings();
	Choose();
}

void FDHUpdates::Clean() const
{
	IFileManager::Get().DeleteDirectory(*Folder(), false, true);
}

void FDHUpdates::Turn(EState To, const FString& Why)
{
	Now = To;
	Wrong = Why;
	++Changes;
	if (!Why.IsEmpty())
	{
		UE_LOG(LogDemolitionHill, Warning, TEXT("Update: %s"), *Why);
	}
}

void FDHUpdates::Choose()
{
	if (Now != EState::Known && Now != EState::Failed && Now != EState::Ready)
	{
		return;  // it isn't known yet, or it's on its way
	}
	const std::string Was = Offer ? Offer->version : std::string();
	Offer = dh::port::offer(All, Betas(), TCHAR_TO_UTF8(*Running()));
	const bool bSame = Now == EState::Ready && Offer && Offer->version == Was;
	Turn(bSame ? EState::Ready : EState::Known);
}

void FDHUpdates::Look()
{
	if (Now == EState::Looking || Now == EState::Loading || Now == EState::Handed)
	{
		return;
	}
	Turn(EState::Looking);
	Request = Ask(Text(dh::port::kReleases));
	Request->SetHeader(TEXT("Accept"), TEXT("application/vnd.github+json"));
	Request->SetTimeout(Patience);
	Request->OnProcessRequestComplete().BindLambda([Weak = AsWeak()](FHttpRequestPtr, FHttpResponsePtr Response, bool bWorked) {
		const TSharedPtr<FDHUpdates> This = Weak.Pin();
		if (!This)
		{
			return;
		}
		std::optional<dh::port::Channels> Found;
		if (bWorked && Response && Response->GetResponseCode() == 200)
		{
			const TArray<uint8>& Body = Response->GetContent();
			Found = dh::port::pick_channels(std::string_view(reinterpret_cast<const char*>(Body.GetData()), size_t(Body.Num())));
		}
		if (!Found)
		{
			This->Turn(EState::Failed, TEXT("Couldn't ask GitHub for the newest version. Is there internet?"));
			return;
		}
		This->All = MoveTemp(*Found);
		This->Now = EState::Known;
		This->Choose();
	});
	if (!Request->ProcessRequest())
	{
		Turn(EState::Failed, TEXT("Couldn't ask GitHub for the newest version."));
	}
}

void FDHUpdates::Load()
{
	if (!Offer || !CanInstall() || (Now != EState::Known && Now != EState::Failed))
	{
		return;
	}
	Clean();
	IFileManager::Get().MakeDirectory(*Folder(), true);
	uint64 Whole = 0, Free = 0;
	// The installer, and what it unpacks beside the old version.
	if (FPlatformMisc::GetDiskTotalAndFreeSpace(Folder(), Whole, Free) && Free < uint64(Offer->size) * 3)
	{
		Turn(EState::Failed, FString::Printf(TEXT("There isn't enough room on the disk: it takes %.1f GB."), double(Offer->size) * 3e-9));
		return;
	}
	Setup = Folder() / FString::Printf(TEXT("DemolitionHill-%s-Setup.exe"), *Newer());
	const TSharedRef<FDHKeeper> Keeper = MakeShared<FDHKeeper>(Setup + TEXT(".part"), Offer->size);
	std::string Sum = Offer->sha256;
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("badsum")))
	{
		Sum.assign(64, '0');
	}
#endif
	Loaded = 0;
	Request = Ask(Text(Offer->url));
	Request->SetHeader(TEXT("Accept"), TEXT("application/octet-stream"));
	Request->ClearTimeout();
	Request->SetActivityTimeout(Patience);
	if (!Request->SetResponseBodyReceiveStream(Keeper))
	{
		Turn(EState::Failed, TEXT("Couldn't start the download."));
		return;
	}
	Request->OnRequestProgress64().BindLambda([Weak = AsWeak()](FHttpRequestPtr, uint64, uint64 Received) {
		if (const TSharedPtr<FDHUpdates> This = Weak.Pin())
		{
			This->Loaded = int64(Received);
		}
	});
	Request->OnProcessRequestComplete().BindLambda([Weak = AsWeak(), Keeper, Sum](FHttpRequestPtr, FHttpResponsePtr Response, bool bWorked) {
		const TSharedPtr<FDHUpdates> This = Weak.Pin();
		if (!This)
		{
			return;
		}
		const bool bStuck = Keeper->Stuck();
		const bool bGood = Keeper->Finish(Sum);
		const FString Part = This->Setup + TEXT(".part");
		if (bGood && bWorked && Response && Response->GetResponseCode() == 200 && IFileManager::Get().Move(*This->Setup, *Part))
		{
			This->Turn(EState::Ready);
			return;
		}
		UE_LOG(LogDemolitionHill, Warning, TEXT("Update: %lld of %lld bytes came, answer %d"), int64(Keeper->Tell()), This->Offer ? int64(This->Offer->size) : 0, Response ? Response->GetResponseCode() : 0);
		IFileManager::Get().Delete(*Part, false, false, true);
		This->Turn(EState::Failed, bStuck ? TEXT("Couldn't write the download to the disk.") : bWorked ? TEXT("What was downloaded isn't what was published, so it's thrown away. Try again.") : TEXT("The download broke off. Try again."));
	});
	Turn(EState::Loading);
	if (!Request->ProcessRequest())
	{
		Turn(EState::Failed, TEXT("Couldn't start the download."));
	}
}

void FDHUpdates::Install()
{
	if (Now != EState::Ready)
	{
		return;
	}
	FString Where = Home();
	FPaths::MakePlatformFilename(Where);
	// installer.iss waits for this process, and leaves Windows' lists alone if there's nothing of ours in them.
	const bool bInstalled = IFileManager::Get().FileExists(*(Home() / TEXT("unins000.exe")));
	const FString Arguments = FString::Printf(TEXT("/SILENT /SP- /NORESTART /update=%lld%s /DIR=\"%s\""), int64(FPlatformProcess::GetCurrentProcessId()), bInstalled ? TEXT("") : TEXT(" /onlyfiles=yes"), *Where);
#if PLATFORM_WINDOWS && UE_BUILD_SHIPPING
	FProcHandle Installer = FPlatformProcess::CreateProc(*Setup, *Arguments, true, false, false, nullptr, 0, nullptr, nullptr);
	if (!Installer.IsValid())
	{
		Turn(EState::Failed, TEXT("Windows didn't let the installer start."));
		return;
	}
	FPlatformProcess::CloseProc(Installer);
	Turn(EState::Handed);
	FPlatformMisc::RequestExit(false);
#else
	UE_LOG(LogDemolitionHill, Display, TEXT("Update: would run \"%s\" %s"), *Setup, *Arguments);
	Turn(EState::Handed);
#endif
}

bool FDHUpdates::Back() const
{
	return Offer && !dh::port::is_newer(Offer->version, TCHAR_TO_UTF8(*Running()));
}

double FDHUpdates::Share() const
{
	return Offer ? FMath::Clamp(double(Loaded) / double(Offer->size), 0.0, 1.0) : 0.0;
}

FString FDHUpdates::Says() const
{
	switch (Now)
	{
	case EState::Looking: return TEXT("Looking...");
	case EState::Loading: return FString::Printf(TEXT("%d%%"), FMath::FloorToInt32(Share() * 100.0));
	case EState::Ready: return TEXT("Ready to install");
	case EState::Handed: return TEXT("Installing...");
	case EState::Failed: return TEXT("Didn't work");
	case EState::Known: return Offer ? (Back() ? TEXT("Back to ") : TEXT("Get ")) + Newer() : FString(TEXT("You have the newest"));
	default: return FString();
	}
}

const TCHAR* FDHUpdates::Name() const
{
	const TCHAR* const Names[] = {TEXT("unknown"), TEXT("looking"), TEXT("known"), TEXT("loading"), TEXT("ready"), TEXT("handed"), TEXT("failed")};
	return Names[int32(Now)];
}
