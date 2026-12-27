// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHTracks.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "DHSettings.h"
#include "DemolitionHill.h"

namespace
{
	using dh::port::OwnTrack;

	constexpr int32 MostFiles = 300;
	constexpr int64 MostBytes = 256 * 1024;
	constexpr int32 TheirMostCorners = 64;
	const TCHAR* const Sceneries[OwnTrack::kSceneries] = {TEXT("farmland"), TEXT("desert"), TEXT("mountains")};
	// The other game won't have a file that says anything it doesn't know. A comment may say what it likes.
	const FString Landscape = TEXT("Landscape: ");

	bool bRead = false;
	TArray<DHTracks::FEntry> Entries;

	FString FileOf(const FString& Key)
	{
		return DHTracks::Folder() / Key + TEXT(".json");
	}
	FString DraftFile()
	{
		return DHTracks::Folder() / TEXT("Draft") / TEXT("draft.json");
	}

	TSharedPtr<FJsonObject> ReadFile(const FString& File)
	{
		FString Text;
		TSharedPtr<FJsonObject> It;
		const int64 Size = IFileManager::Get().FileSize(*File);
		if (Size <= 0 || Size > MostBytes || !FFileHelper::LoadFileToString(Text, *File))
		{
			return nullptr;
		}
		return FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), It) ? It : nullptr;
	}

	/** Anybody may have written it: nothing in it is taken for granted. */
	bool ReadTrack(const FJsonObject& From, OwnTrack& Track)
	{
		const auto Whole = [](double Value) { return FMath::IsFinite(Value) ? FMath::RoundToInt32(FMath::Clamp(Value, -10000.0, 10000.0)) : 0; };
		const auto Number = [&](const TCHAR* Name, int32 Otherwise) {
			double Value = 0.0;
			return From.TryGetNumberField(Name, Value) ? Whole(Value) : Otherwise;
		};
		FString Text;
		From.TryGetStringField(TEXT("name"), Text);
		Track = OwnTrack();
		Track.name = TCHAR_TO_UTF8(*Text);
		Track.width = Number(TEXT("width"), 16);
		Track.banking = Number(TEXT("banking"), Track.banking);
		Track.start = Number(TEXT("start"), 0);
		FString Comment;
		From.TryGetStringField(TEXT("comment"), Comment);
		for (int32 i = 0; i < OwnTrack::kSceneries; ++i)
		{
			Track.scenery = Comment.Contains(Landscape + Sceneries[i]) ? i : Track.scenery;
		}
		const TArray<TSharedPtr<FJsonValue>>* Corners = nullptr;
		if (!From.TryGetArrayField(TEXT("corners"), Corners) || Corners->Num() < OwnTrack::kLeastCorners || Corners->Num() > OwnTrack::kMostCorners)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Each : *Corners)
		{
			const TArray<TSharedPtr<FJsonValue>>* Three = nullptr;
			double Of[3] = {};
			if (!Each || !Each->TryGetArray(Three) || Three->Num() != 3)
			{
				return false;
			}
			for (int32 i = 0; i < 3; ++i)
			{
				if (!(*Three)[i] || !(*Three)[i]->TryGetNumber(Of[i]))
				{
					return false;
				}
			}
			Track.corners.push_back({Whole(Of[0]), Whole(Of[1]), Whole(Of[2])});
		}
		Track.tidy();
		return true;
	}

	bool WriteFile(const FString& File, const OwnTrack& Track, const FString& Of = FString())
	{
		TSharedPtr<FJsonObject> It = ReadFile(File);
		if (!It)
		{
			It = MakeShared<FJsonObject>();
		}
		It->SetStringField(TEXT("name"), DHTracks::Name(Track));
		It->SetNumberField(TEXT("width"), Track.width);
		It->SetNumberField(TEXT("banking"), Track.banking);
		It->RemoveField(TEXT("start"));
		if (Track.start > 0)
		{
			It->SetNumberField(TEXT("start"), Track.start);
		}
		It->RemoveField(TEXT("stand"));  // it goes by the numbers of the corners there were
		FString Comment;
		It->TryGetStringField(TEXT("comment"), Comment);
		for (const TCHAR* Each : Sceneries)
		{
			Comment.ReplaceInline(*(Landscape + Each), TEXT(""));
		}
		It->SetStringField(TEXT("comment"), (Comment.TrimStartAndEnd() + TEXT(" ") + Landscape + Sceneries[Track.scenery]).TrimStart());
		if (!Of.IsEmpty())
		{
			It->SetStringField(TEXT("file"), Of);
		}
		TArray<TSharedPtr<FJsonValue>> Corners;
		for (const OwnTrack::Corner& Each : Track.corners)
		{
			TArray<TSharedPtr<FJsonValue>> Three;
			for (const int32 One : {Each.x, Each.z, Each.radius})
			{
				Three.Add(MakeShared<FJsonValueNumber>(One));
			}
			Corners.Add(MakeShared<FJsonValueArray>(Three));
		}
		It->SetArrayField(TEXT("corners"), Corners);
		FString Text;
		FJsonSerializer::Serialize(It.ToSharedRef(), TJsonWriterFactory<>::Create(&Text));
		// Whatever happens in the middle of it, one of the two is whole.
		const FString New = File + TEXT(".new");
		return FFileHelper::SaveStringToFile(Text, *New, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) && IFileManager::Get().Move(*File, *New, true);
	}

	FString Stripped(const FString& Name)
	{
		return Name.Replace(TEXT(" "), TEXT("")).Replace(TEXT("*"), TEXT("")).ToLower();
	}
}

FString DHTracks::Folder()
{
	FString Name;
	FParse::Value(FCommandLine::Get(), TEXT("-name="), Name);
	return FPaths::ProjectSavedDir() / (UDHUserSettings::Testing() ? TEXT("Test") / FPaths::MakeValidFileName(Name) / TEXT("Tracks") : FString(TEXT("Tracks")));
}

FString DHTracks::Name(const OwnTrack& Track)
{
	return UTF8_TO_TCHAR(Track.name.c_str());
}

void DHTracks::Look()
{
	bRead = false;
}

const TArray<DHTracks::FEntry>& DHTracks::All()
{
	if (bRead)
	{
		return Entries;
	}
	bRead = true;
	Entries.Reset();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder() / TEXT("*.json")), true, false);
	Files.Sort();
	const auto Add = [](const FString& Key, const OwnTrack& Track) {
		const dh::port::TrackLook Seen = dh::port::look_over(Track);
		Entries.Add({Key, Track, Seen.good() ? FString() : FString(UTF8_TO_TCHAR(Seen.troubles[0].text.c_str()))});
	};
	for (const FString& File : Files)
	{
		if (Entries.Num() >= MostFiles)
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("More than %d tracks: the rest is left out"), MostFiles);
			break;
		}
		OwnTrack Track;
		const TSharedPtr<FJsonObject> From = ReadFile(Folder() / File);
		if (From && ReadTrack(*From, Track))
		{
			Add(FPaths::GetBaseFilename(File), Track);
		}
		else
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("Can't read the track %s: it takes a \"name\" and %d to %d \"corners\""), *File, OwnTrack::kLeastCorners, OwnTrack::kMostCorners);
		}
	}
	Entries.StableSort([](const FEntry& A, const FEntry& B) { return Name(A.Track) < Name(B.Track); });
	for (const OwnTrack& Each : OwnTrack::examples())
	{
		Add(TEXT("*") + Name(Each), Each);
	}
	return Entries;
}

const DHTracks::FEntry* DHTracks::Find(const FString& Key)
{
	if (Key.IsEmpty())
	{
		return nullptr;
	}
	const FEntry* It = All().FindByPredicate([&](const FEntry& Each) { return Each.Key == Key; });
	return It ? It : All().FindByPredicate([&](const FEntry& Each) { return Stripped(Each.Key) == Stripped(Key) || Stripped(Name(Each.Track)) == Stripped(Key); });
}

FString DHTracks::Save(const OwnTrack& Track, FString& Key)
{
	FString To = Key;
	if (To.IsEmpty() || To.StartsWith(TEXT("*")))
	{
		To = FPaths::MakeValidFileName(Name(Track)).TrimStartAndEnd().Replace(TEXT("*"), TEXT("")).Replace(TEXT("."), TEXT(""));
		const FString Stem = To.IsEmpty() ? FString(TEXT("Track")) : To;
		To = Stem;
		// Never over somebody else's.
		for (int32 i = 2; IFileManager::Get().FileExists(*FileOf(To)); ++i)
		{
			To = FString::Printf(TEXT("%s %d"), *Stem, i);
		}
	}
	if (!WriteFile(FileOf(To), Track))
	{
		return FString::Printf(TEXT("It can't be written to %s"), *FPaths::ConvertRelativePathToFull(Folder()));
	}
	Key = To;
	Look();
	return FString();
}

bool DHTracks::Delete(const FString& Key)
{
	const FEntry* It = Find(Key);
	const bool bGone = It && !It->Ours() && IFileManager::Get().Delete(*FileOf(It->Key));
	Look();
	return bGone;
}

void DHTracks::KeepDraft(const OwnTrack& Track, const FString& Key)
{
	WriteFile(DraftFile(), Track, Key.IsEmpty() ? FString(TEXT("*")) : Key);
}

bool DHTracks::Draft(OwnTrack& Track, FString& Key)
{
	const TSharedPtr<FJsonObject> From = ReadFile(DraftFile());
	if (!From || !ReadTrack(*From, Track))
	{
		return false;
	}
	From->TryGetStringField(TEXT("file"), Key);
	// Only a file that's there, and in that folder.
	if (!All().ContainsByPredicate([&](const FEntry& Each) { return !Each.Ours() && Each.Key == Key; }))
	{
		Key.Reset();
	}
	return true;
}

void DHTracks::DropDraft()
{
	IFileManager::Get().Delete(*DraftFile(), false, false, true);
}
