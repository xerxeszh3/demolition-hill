// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHTracks.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "DHMods.h"
#include "DHSettings.h"
#include "DemolitionHill.h"

namespace
{
	using dh::port::OwnTrack;

	constexpr int32 MostFiles = 300;
	constexpr int64 MostBytes = 256 * 1024;
	constexpr int32 TheirMostCorners = 64;
	constexpr int32 TheirMostText = 32000;
	const TCHAR* const Sceneries[OwnTrack::kSceneries] = {TEXT("farmland"), TEXT("desert"), TEXT("mountains")};
	// The other game won't have a file that says anything it doesn't know. A comment may say what it likes.
	const FString Landscape = TEXT("Landscape: ");
	// So do the things that only we have, as "[things boulder 10 -20 90, barn ...]": what, x, z and degrees.
	const FString ThingsFrom = TEXT("[things ");

	const char* KeyOf(int32 What)
	{
		return dh::port::props()[size_t(What)].key;
	}
	int32 WhatIs(const FString& Key)
	{
		for (int32 i = 0; i < int32(dh::port::PropIs::Count); ++i)
		{
			if (Key == UTF8_TO_TCHAR(KeyOf(i)))
			{
				return i;
			}
		}
		return INDEX_NONE;
	}
	/** Takes them out of it, and returns them. */
	FString CutThings(FString& Comment)
	{
		const int32 From = Comment.Find(ThingsFrom, ESearchCase::CaseSensitive);
		const int32 To = From >= 0 ? Comment.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, From) : INDEX_NONE;
		if (To < 0)
		{
			return FString();
		}
		const FString Things = Comment.Mid(From + ThingsFrom.Len(), To - From - ThingsFrom.Len());
		Comment = Comment.Left(From).TrimEnd() + TEXT(" ") + Comment.Mid(To + 1).TrimStart();
		return Things;
	}

	void ReadProps(const FJsonObject& From, FString Comment, OwnTrack& Track)
	{
		struct FOne
		{
			int32 What;
			double X, Z, Turn;
		};
		TArray<FOne> All;
		const TArray<TSharedPtr<FJsonValue>>* Props = nullptr;
		if (From.TryGetArrayField(TEXT("props"), Props))
		{
			for (const TSharedPtr<FJsonValue>& Each : *Props)
			{
				const TSharedPtr<FJsonObject>* It = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* At = nullptr;
				FString Is;
				FOne One = {INDEX_NONE, 0.0, 0.0, 0.0};
				if (Each && Each->TryGetObject(It) && (*It)->TryGetStringField(TEXT("is"), Is) && (*It)->TryGetArrayField(TEXT("at"), At) && At->Num() == 2 && (*At)[0] && (*At)[1] &&
					(*At)[0]->TryGetNumber(One.X) && (*At)[1]->TryGetNumber(One.Z))
				{
					(*It)->TryGetNumberField(TEXT("turn"), One.Turn);
					One.What = WhatIs(Is);
					All.Add(One);
				}
			}
		}
		TArray<FString> Ours;
		CutThings(Comment).ParseIntoArray(Ours, TEXT(","));
		for (const FString& Each : Ours)
		{
			TArray<FString> Words;
			Each.ParseIntoArrayWS(Words);
			if (Words.Num() == 4)
			{
				All.Add({WhatIs(Words[0]), FCString::Atod(*Words[1]), FCString::Atod(*Words[2]), FCString::Atod(*Words[3])});
			}
		}
		const double Most = OwnTrack::kPropReach;
		const dh::port::TrackLook Seen = All.IsEmpty() ? dh::port::TrackLook() : dh::port::look_over(Track);
		for (const FOne& Each : All)
		{
			if (Each.What >= 0 && FMath::Abs(Each.X) <= Most && FMath::Abs(Each.Z) <= Most && FMath::Abs(Each.Turn) < 1e6 && Track.props.size() < size_t(OwnTrack::kMostProps))
			{
				Track.props.push_back(dh::port::whole_prop(Seen, Track.width, Each.What, Each.X, Each.Z, Each.Turn));
			}
		}
	}

	/** Theirs where they look for them. Whatever neither of us knows stays where it was. */
	void WriteProps(FJsonObject& To, FString& Comment, const OwnTrack& Track)
	{
		TArray<TSharedPtr<FJsonValue>> All;
		const TArray<TSharedPtr<FJsonValue>>* Were = nullptr;
		if (To.TryGetArrayField(TEXT("props"), Were))
		{
			for (const TSharedPtr<FJsonValue>& Each : *Were)
			{
				const TSharedPtr<FJsonObject>* It = nullptr;
				FString Is;
				if (Each && Each->TryGetObject(It) && (*It)->TryGetStringField(TEXT("is"), Is) && WhatIs(Is) < 0)
				{
					All.Add(Each);
				}
			}
		}
		FString Ours;
		for (const OwnTrack::Prop& Each : Track.props)
		{
			if (Each.what >= dh::port::kTheirProps)
			{
				Ours += FString::Printf(TEXT("%s%s %d %d %d"), Ours.IsEmpty() ? TEXT("") : TEXT(", "), UTF8_TO_TCHAR(KeyOf(Each.what)), Each.x, Each.z, Each.turn);
				continue;
			}
			const TSharedRef<FJsonObject> It = MakeShared<FJsonObject>();
			It->SetStringField(TEXT("is"), UTF8_TO_TCHAR(KeyOf(Each.what)));
			It->SetArrayField(TEXT("at"), {MakeShared<FJsonValueNumber>(Each.x), MakeShared<FJsonValueNumber>(Each.z)});
			if (Each.turn != 0)
			{
				It->SetNumberField(TEXT("turn"), Each.turn);
			}
			All.Add(MakeShared<FJsonValueObject>(It));
		}
		To.RemoveField(TEXT("props"));
		if (!All.IsEmpty())
		{
			To.SetArrayField(TEXT("props"), All);
		}
		CutThings(Comment);
		Comment.TrimStartAndEndInline();
		if (!Ours.IsEmpty())
		{
			Comment += TEXT(" ") + ThingsFrom + Ours + TEXT("]");
		}
	}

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
		ReadProps(From, Comment, Track);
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
		WriteProps(*It, Comment, Track);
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
		if (Text.Len() > TheirMostText)
		{
			// Without its lines and tabs, or the other game would find it too long.
			Text.Reset();
			FJsonSerializer::Serialize(It.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text));
		}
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
	FString Given;
	if (UDHUserSettings::Testing() && FParse::Value(FCommandLine::Get(), TEXT("-tracks="), Given))
	{
		return Given;
	}
	return FPaths::ProjectSavedDir() / (UDHUserSettings::Testing() ? TEXT("Test") / FPaths::MakeValidFileName(Name) / TEXT("Tracks") : FString(TEXT("Tracks")));
}

bool DHTracks::Read(const FString& Text, OwnTrack& Track)
{
	TSharedPtr<FJsonObject> It;
	return FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), It) && It && ReadTrack(*It, Track);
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
	for (const DHMods::FMod& Mod : DHMods::All())
	{
		for (const TPair<FString, OwnTrack>& Each : Mod.Tracks)
		{
			if (Mod.bOn && Entries.Num() < MostFiles)
			{
				Add(TEXT("*") + Each.Key, Each.Value);
				Entries.Last().Mod = Mod.Name;
			}
		}
	}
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
