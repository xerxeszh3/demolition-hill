// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHMods.h"

#include "Async/Async.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/CommandLine.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Tasks/Task.h"
#include "TextureResource.h"

#include "dh/port/json.hpp"
#include "dh/port/paint_sheet.hpp"
#include "dh/port/zip.hpp"

#include "DHSettings.h"
#include "DHTracks.h"
#include "DemolitionHill.h"

using dh::port::Json;
using dh::port::ModKind;

namespace
{
	constexpr int32 MostMods = 200;
	constexpr int32 MostFiles = 256;  // of one mod
	constexpr int64 MostZip = 64 * 1024 * 1024;
	constexpr int64 MostPicture = 16 * 1024 * 1024;
	constexpr int32 MostDots = 4096;  // of a picture, each way
	constexpr int32 MostTroubles = 40;  // of one mod
	const TCHAR* const Kinds[] = {TEXT("cars"), TEXT("tracks"), TEXT("accessories"), TEXT("paint")};

	FString Text(const std::string& From) { return UTF8_TO_TCHAR(From.c_str()); }

	/** The files of one mod, wherever they are. */
	class FModFiles
	{
	public:
		/** Empty if it can't be read. */
		static TSharedPtr<FModFiles> Open(const FString& Path, FString& Trouble)
		{
			const TSharedRef<FModFiles> It = MakeShared<FModFiles>();
			It->Path = Path;
			IFileManager& Files = IFileManager::Get();
			if (Files.DirectoryExists(*Path))
			{
				const auto List = [&](const FString& In) {
					TArray<FString> Found;
					Files.FindFiles(Found, *(Path / In / TEXT("*")), true, false);
					Found.Sort();
					for (const FString& Each : Found)
					{
						It->Names.Add(In.IsEmpty() ? Each : In / Each);
					}
				};
				List(FString());
				for (const TCHAR* Kind : Kinds)
				{
					List(Kind);
				}
				if (It->Names.Num() > MostFiles)
				{
					Trouble = FString::Printf(TEXT("it holds more than %d files"), MostFiles);
					return nullptr;
				}
				return It;
			}
			if (Files.FileSize(*Path) > MostZip)
			{
				Trouble = TEXT("it's bigger than 64 MB");
				return nullptr;
			}
			std::string Why = "it can't be read";
			if (!FFileHelper::LoadFileToArray(It->Zip, *Path) || !dh::port::read_zip(It->Zip.GetData(), size_t(It->Zip.Num()), MostFiles, It->Packed, Why))
			{
				Trouble = Text(Why);
				return nullptr;
			}
			// People zip the folder as often as what's in it.
			for (const dh::port::ZipEntry& Each : It->Packed)
			{
				const FString Name = Text(Each.name);
				if (FPaths::GetCleanFilename(Name) == TEXT("mod.json"))
				{
					It->Root = Name.LeftChop(8);
					break;
				}
			}
			for (const dh::port::ZipEntry& Each : It->Packed)
			{
				const FString Name = Text(Each.name);
				if (Name.StartsWith(It->Root))
				{
					It->Names.Add(Name.Mid(It->Root.Len()));
				}
			}
			It->Names.Sort();
			return It;
		}

		bool Read(const FString& Name, int64 Most, TArray<uint8>& Into) const
		{
			if (!Names.Contains(Name))
			{
				return false;
			}
			if (Zip.IsEmpty())
			{
				const FString File = Path / Name;
				const int64 Size = IFileManager::Get().FileSize(*File);
				return Size > 0 && Size <= Most && FFileHelper::LoadFileToArray(Into, *File);
			}
			const FString Whole = Root + Name;
			for (const dh::port::ZipEntry& Each : Packed)
			{
				if (Text(Each.name) == Whole)
				{
					if (Each.unpacked == 0 || int64(Each.unpacked) > Most)
					{
						return false;
					}
					Into.SetNumUninitialized(int32(Each.unpacked));
					if (!Each.deflated)
					{
						FMemory::Memcpy(Into.GetData(), Zip.GetData() + Each.from, Each.unpacked);
						return true;
					}
					// A zip has it without the head and tail that zlib's own files have.
					return FCompression::UncompressMemory(NAME_Zlib, Into.GetData(), int64(Each.unpacked), Zip.GetData() + Each.from, int64(Each.packed), COMPRESS_NoFlags, uintptr_t(-15));
				}
			}
			return false;
		}

		bool Read(const FString& Name, std::string& Into) const
		{
			TArray<uint8> Bytes;
			if (!Read(Name, int64(dh::port::kMostRecipe) * 8, Bytes))
			{
				return false;
			}
			Into.assign(reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num()));
			return true;
		}

		TArray<FString> Names;

	private:
		FString Path;
		TArray<uint8> Zip;
		std::vector<dh::port::ZipEntry> Packed;
		FString Root;
	};

	bool bRead = false;
	TArray<DHMods::FMod> Mods;
	TMap<int32, FString> Homes;  // where a paint job's mod is, for its pictures

	void Complain(DHMods::FMod& Mod, const FString& About, const FString& What)
	{
		if (Mod.Troubles.Num() < MostTroubles)
		{
			Mod.Troubles.Add(About + TEXT(": ") + What);
			UE_LOG(LogDemolitionHill, Warning, TEXT("Mod %s, %s: %s"), *Mod.Key, *About, *What);
		}
	}

	/** Kind: "cars" and so on. File: what to call it if there's trouble. */
	void Take(DHMods::FMod& Mod, const FString& Kind, const FString& File, const std::string& Recipe, const FString& Path)
	{
		const FString Id = Mod.Key / Text(dh::port::tidy_id(TCHAR_TO_UTF8(*FPaths::GetBaseFilename(File))));
		if (Kind == TEXT("tracks"))
		{
			dh::port::OwnTrack Track;
			if (DHTracks::Read(Text(Recipe), Track))
			{
				Mod.Tracks.Add({Id, Track});
				const dh::port::TrackLook Seen = dh::port::look_over(Track);
				if (!Seen.good())
				{
					Complain(Mod, File, Text(Seen.troubles[0].text));
				}
			}
			else
			{
				Complain(Mod, File, TEXT("it isn't a track"));
			}
			return;
		}
		const ModKind What = Kind == TEXT("cars") ? ModKind::Car : Kind == TEXT("accessories") ? ModKind::Gear : ModKind::Paint;
		dh::port::Troubles Troubles;
		const int32 Number = dh::port::admit(What, TCHAR_TO_UTF8(*Id), Recipe, Troubles);
		for (const std::string& Each : Troubles)
		{
			Complain(Mod, File, Text(Each));
		}
		if (Number < 0)
		{
			return;
		}
		Mod.Things.Add({What, Id, Number});
		if (What != ModKind::Paint)
		{
			for (const std::string& Each : What == ModKind::Car ? dh::port::mod_car(Number)->notes : dh::port::gear(Number)->notes)
			{
				Mod.Notes.Add(File + TEXT(": ") + Text(Each));
			}
		}
		if (What == ModKind::Paint)
		{
			Homes.Add(Number, Path);
		}
	}

	/** Its name and who made it, from mod.json. */
	void Introduce(DHMods::FMod& Mod, const FModFiles& Box)
	{
		std::string Recipe, Why;
		Json It;
		if (!Box.Read(TEXT("mod.json"), Recipe))
		{
			return;
		}
		if (!dh::port::read_json(Recipe, It, Why) || !It.is_map())
		{
			Complain(Mod, TEXT("mod.json"), Why.empty() ? FString(TEXT("the file must hold one { ... }")) : Text(Why));
			return;
		}
		const auto Say = [&It](const char* Key, int32 Most, FString& To) {
			const Json* Found = It.find(Key);
			const std::string Words = Found && Found->is_text() ? dh::port::clean_text(Found->text, Most) : "";
			To = Words.empty() ? To : Text(Words);
		};
		Say("name", dh::port::kMostModName, Mod.Name);
		Say("version", 16, Mod.Version);
		Say("author", dh::port::kMostModName, Mod.Author);
		Say("about", dh::port::kMostAbout, Mod.About);
	}

	DHMods::FMod ReadMod(const FString& Name)
	{
		const FString Path = DHMods::Folder() / Name;
		DHMods::FMod Mod;
		Mod.Name = FPaths::GetBaseFilename(Name);
		Mod.Key = Text(dh::port::tidy_id(TCHAR_TO_UTF8(*Mod.Name)));
		if (Name.EndsWith(TEXT(".json")))
		{
			// One thing by itself: what it is shows in what it has.
			TArray<uint8> Bytes;
			const int64 Size = IFileManager::Get().FileSize(*Path);
			if (Size <= 0 || Size > int64(dh::port::kMostRecipe) * 8 || !FFileHelper::LoadFileToArray(Bytes, *Path))
			{
				Complain(Mod, Name, TEXT("it can't be read"));
				return Mod;
			}
			const std::string Recipe(reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num()));
			std::string Why;
			Json It;
			if (!dh::port::read_json(Recipe, It, Why))
			{
				Complain(Mod, Name, Text(Why));
				return Mod;
			}
			if (const Json* Called = It.find("name"); Called && Called->is_text() && !dh::port::clean_text(Called->text, dh::port::kMostModName).empty())
			{
				Mod.Name = Text(dh::port::clean_text(Called->text, dh::port::kMostModName));
			}
			Take(Mod, It.find("corners") ? TEXT("tracks") : It.find("mount") ? TEXT("accessories") : It.find("parts") ? TEXT("paint") : TEXT("cars"), Name, Recipe, FPaths::GetPath(Path));
			return Mod;
		}
		FString Trouble;
		const TSharedPtr<FModFiles> Box = FModFiles::Open(Path, Trouble);
		if (!Box)
		{
			Complain(Mod, Name, Trouble);
			return Mod;
		}
		Introduce(Mod, *Box);
		for (const TCHAR* Kind : Kinds)
		{
			for (const FString& File : Box->Names)
			{
				std::string Recipe;
				if (FPaths::GetPath(File) != Kind || !File.EndsWith(TEXT(".json")))
				{
					continue;
				}
				if (Box->Read(File, Recipe))
				{
					Take(Mod, Kind, File, Recipe, Path);
				}
				else
				{
					Complain(Mod, File, TEXT("it can't be read"));
				}
			}
		}
		if (Mod.Things.IsEmpty() && Mod.Tracks.IsEmpty() && Mod.Troubles.IsEmpty() && Mod.Notes.IsEmpty())
		{
			Complain(Mod, Name, TEXT("there's nothing in its folders \"cars\", \"paint\" or \"tracks\""));
		}
		return Mod;
	}

	// --- Paint jobs ------------------------------------------------------------------

	/** Any thread. Empty if it isn't one, or is too big. */
	dh::port::Picture Decode(const TArray<uint8>& Bytes, IImageWrapperModule& Module)
	{
		dh::port::Picture Out;
		const EImageFormat Format = Module.DetectImageFormat(Bytes.GetData(), Bytes.Num());
		if (Format != EImageFormat::PNG && Format != EImageFormat::JPEG)
		{
			return Out;
		}
		const TSharedPtr<IImageWrapper> Image = Module.CreateImageWrapper(Format);
		TArray64<uint8> Dots;
		if (!Image || !Image->SetCompressed(Bytes.GetData(), Bytes.Num()) || Image->GetWidth() <= 0 || Image->GetHeight() <= 0 || Image->GetWidth() > MostDots || Image->GetHeight() > MostDots
			|| !Image->GetRaw(ERGBFormat::RGBA, 8, Dots))
		{
			return Out;
		}
		Out.width = int32(Image->GetWidth());
		Out.height = int32(Image->GetHeight());
		Out.rgba.assign(Dots.GetData(), Dots.GetData() + Dots.Num());
		return Out;
	}

	UTexture2D* MakeTexture(const std::vector<dh::port::Picture>& Levels)
	{
		UTexture2D* Made = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
		FTexturePlatformData* Data = new FTexturePlatformData();
		Data->SizeX = Levels[0].width;
		Data->SizeY = Levels[0].height;
		Data->SetNumSlices(1);
		Data->PixelFormat = PF_R8G8B8A8;
		for (const dh::port::Picture& Level : Levels)
		{
			FTexture2DMipMap* Mip = new FTexture2DMipMap(Level.width, Level.height, 1);
			Data->Mips.Add(Mip);
			Mip->BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Mip->BulkData.Realloc(int64(Level.rgba.size())), Level.rgba.data(), Level.rgba.size());
			Mip->BulkData.Unlock();
		}
		Made->SetPlatformData(Data);
		Made->SRGB = true;
		Made->NeverStream = true;
		Made->Filter = TF_Trilinear;
		Made->UpdateResource();
		return Made;
	}

	TMap<uint64, TWeakObjectPtr<UTexture2D>> Drawn;  // kept by the cars that wear them
	TMap<uint64, TArray<TFunction<void(UTexture2D*)>>> Waiting;

	const TCHAR* const ExampleKey = TEXT("example-mod");
	// Yours to take apart: change a number, press Look again.
	const TCHAR* const ExampleMod = TEXT(R"({
    "name": "Example mod",
    "version": "1",
    "author": "Demolition Hill",
    "about": "A van that's sold its last cone, what it was painted with, and the cone."
}
)");
	const TCHAR* const ExampleCar = TEXT(R"({
    "comment": "Every line but the name may be left out; it's a sedan then. unreal/MODDING.md says what else there is.",
    "name": "Whippy",
    "base": "van",
    "about": "Still plays the tune when it's hit.",
    "price": 1300,
    "engine": "worn_four",
    "size": {"length": 5.1, "width": 1.9, "wheel_radius": 0.32},
    "shape": {"cabin": {"height": 1.25}},
    "drive": {"mass": 2050, "power": 0.8, "body": 0.9, "lean": 0.8, "height": 0.14}
}
)");
	const TCHAR* const ExampleGear = TEXT(R"({
    "comment": "Drawn from the middle of the roof in metres: x to the right, y up, z to the back. There are boxes, balls, cylinders, pipes, plates and text, matte, chrome, lamp or paint, which is the colour of the car.",
    "name": "Last cone",
    "mount": "roof",
    "about": "It isn't melting. It's fibreglass.",
    "price": 65,
    "effect": {"weight": 18, "drag": 0.1},
    "loosens": 50,
    "parts": [
        {"is": "box", "at": [0, 0.02, 0], "size": [0.34, 0.05, 0.34], "color": "#3a3a3a"},
        {"is": "cylinder", "at": [0, 0.37, 0], "radius": 0.05, "top": 0.19, "height": 0.7, "color": "#c98a3d"},
        {"is": "cylinder", "at": [0, 0.73, 0], "radius": 0.2, "top": 0.215, "height": 0.06, "color": "#b5762d"},
        {"is": "ball", "at": [0, 0.82, 0], "size": [0.44, 0.24, 0.44], "color": "#fff7e6"},
        {"is": "ball", "at": [0, 0.95, 0], "size": [0.32, 0.2, 0.32], "color": "#fff7e6"},
        {"is": "ball", "at": [0, 1.06, 0], "size": [0.18, 0.18, 0.18], "color": "#fff7e6"},
        {"is": "cylinder", "at": [0.12, 1.08, 0.04], "turn": [0, 0, -25], "radius": 0.035, "height": 0.34, "color": "#5b3118"},
        {"is": "pipe", "points": [[0.5, 0, 0.5], [0.08, 0.3, 0.08]], "radius": 0.012, "look": "chrome", "mirror": true},
        {"is": "pipe", "points": [[0.5, 0, -0.5], [0.08, 0.3, -0.08]], "radius": 0.012, "look": "chrome", "mirror": true}
    ]
}
)");
	const TCHAR* const ExamplePaint = TEXT(R"({
    "comment": "Drawn for a car 5.4 m long, 1.7 high and 2 wide, and stretched to any other. On the sides x goes back from the nose and y up from its lowest edge; on top x is right of the middle and y back from the nose.",
    "name": "Ninety-nine",
    "about": "One flake or two?",
    "price": 60,
    "parts": [
        {"is": "shape", "points": [[0, 0.62], [5.4, 0.62], [5.4, 1.8], [0, 1.8]], "color": "#f6e9d2"},
        {"is": "shape", "on": "top", "points": [[-1.1, 0], [1.1, 0], [1.1, 5.4], [-1.1, 5.4]], "color": "#f6e9d2"},
        {"is": "line", "points": [[0, 0.62], [5.4, 0.62]], "width": 0.05, "color": "#d1477a"},
        {"is": "text", "say": "ICES", "at": [3.2, 0.9], "height": 0.32, "color": "#d1477a", "edge": "white"},
        {"is": "shape", "points": [[1.58, 0.85], [1.92, 0.85], [1.75, 0.45]], "color": "#c98a3d"},
        {"is": "disc", "at": [1.75, 0.92], "radius": 0.17, "color": "#fff7e6"},
        {"is": "line", "points": [[1.81, 1.0], [1.9, 1.16]], "width": 0.05, "color": "#5b3118"},
        {"is": "number", "at": [4.7, 0.9], "height": 0.3, "color": "white", "edge": "#d1477a"},
        {"is": "number", "on": "top", "at": [0, 3.0], "height": 0.7, "color": "#d1477a"}
    ]
}
)");
}

FString DHMods::Folder()
{
	FString Given;
	if (UDHUserSettings::Testing() && FParse::Value(FCommandLine::Get(), TEXT("-mods="), Given))
	{
		return Given;
	}
	FString Name;
	FParse::Value(FCommandLine::Get(), TEXT("-name="), Name);
	return FPaths::ProjectSavedDir() / (UDHUserSettings::Testing() ? TEXT("Test") / FPaths::MakeValidFileName(Name) / TEXT("Mods") : FString(TEXT("Mods")));
}

const TArray<DHMods::FMod>& DHMods::All()
{
	if (bRead)
	{
		return Mods;
	}
	bRead = true;
	Mods.Reset();
	TArray<FString> Names, Files;
	IFileManager::Get().FindFiles(Names, *(Folder() / TEXT("*")), false, true);
	IFileManager::Get().FindFiles(Files, *(Folder() / TEXT("*")), true, false);
	Files.RemoveAll([](const FString& Each) { return !Each.EndsWith(TEXT(".zip")) && !Each.EndsWith(TEXT(".json")); });
	Names.Append(Files);
	Names.RemoveAll([](const FString& Each) { return Each.StartsWith(TEXT(".")); });
	Names.Sort();
	const TArray<FString>& Off = UDHUserSettings::Get()->ModsOff;
	for (const FString& Name : Names)
	{
		if (Mods.Num() >= MostMods)
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("More than %d mods: the rest is left out"), MostMods);
			break;
		}
		const FString Key = Text(dh::port::tidy_id(TCHAR_TO_UTF8(*FPaths::GetBaseFilename(Name))));
		if (Mods.ContainsByPredicate([&](const FMod& Each) { return Each.Key == Key; }))
		{
			UE_LOG(LogDemolitionHill, Warning, TEXT("Mod %s is there twice: %s is left out"), *Key, *Name);
			continue;
		}
		Mods.Add(ReadMod(Name));
		Mods.Last().bOn = !Off.Contains(Key);
	}
	return Mods;
}

void DHMods::Look()
{
	bRead = false;
	DHTracks::Look();
}

void DHMods::Switch(const FString& Key, bool bOn)
{
	UDHUserSettings* Settings = UDHUserSettings::Get();
	Settings->ModsOff.Remove(Key);
	if (!bOn)
	{
		Settings->ModsOff.Add(Key);
	}
	Settings->SaveSettings();
	for (FMod& Each : Mods)
	{
		Each.bOn = Each.Key == Key ? bOn : Each.bOn;
	}
	DHTracks::Look();
}

FString DHMods::AddExample()
{
	const FString To = Folder() / ExampleKey;
	const TPair<const TCHAR*, const TCHAR*> Files[] = {{TEXT("mod.json"), ExampleMod}, {TEXT("cars/whippy.json"), ExampleCar}, {TEXT("paint/ninety-nine.json"), ExamplePaint}, {TEXT("accessories/last-cone.json"), ExampleGear}};
	for (const auto& [Name, What] : Files)
	{
		const FString File = To / Name;
		// Whatever has been done to it stays.
		if (!IFileManager::Get().FileExists(*File) && !FFileHelper::SaveStringToFile(What, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			return FString::Printf(TEXT("It can't be written to %s"), *FPaths::ConvertRelativePathToFull(Folder()));
		}
	}
	Look();
	return FString();
}

TArray<DHMods::FThing> DHMods::Cars()
{
	TArray<FThing> Out;
	for (const FMod& Mod : All())
	{
		for (const FThing& Each : Mod.Things)
		{
			if (Mod.bOn && Each.Kind == ModKind::Car)
			{
				Out.Add(Each);
			}
		}
	}
	return Out;
}

TArray<DHMods::FThing> DHMods::PaintJobs()
{
	TArray<FThing> Out;
	for (int32 i = 0; i < dh::port::own_paint_jobs(); ++i)
	{
		Out.Add({ModKind::Paint, Text(dh::port::paint_job(i)->id), i});
	}
	for (const FMod& Mod : All())
	{
		for (const FThing& Each : Mod.Things)
		{
			if (Mod.bOn && Each.Kind == ModKind::Paint)
			{
				Out.Add(Each);
			}
		}
	}
	return Out;
}

TArray<DHMods::FThing> DHMods::Gear(dh::port::Mount Mount)
{
	TArray<FThing> Out;
	for (int32 i = 0; i < dh::port::own_gear(); ++i)
	{
		if (dh::port::gear(i)->mount == Mount)
		{
			Out.Add({ModKind::Gear, Text(dh::port::gear(i)->id), i});
		}
	}
	for (const FMod& Mod : All())
	{
		for (const FThing& Each : Mod.Things)
		{
			if (Mod.bOn && Each.Kind == ModKind::Gear && dh::port::gear(Each.Number)->mount == Mount)
			{
				Out.Add(Each);
			}
		}
	}
	return Out;
}

DHMods::FWardrobe::FWardrobe(bool bModCars) : Jobs(PaintJobs()), ModCars(bModCars ? Cars() : TArray<FThing>())
{
	for (int32 i = 0; i < dh::port::kMounts; ++i)
	{
		Bolts[i] = Gear(static_cast<dh::port::Mount>(i));
	}
}

dh::port::GearSet DHMods::FWardrobe::AnyGear(FRandomStream& Dice) const
{
	constexpr float HaveGear = 0.14f;  // of each mount
	dh::port::GearSet Out = dh::port::kNoGear;
	for (int32 i = 0; i < dh::port::kMounts; ++i)
	{
		const bool bHas = Dice.FRand() < HaveGear;
		const int32 Its = Dice.RandRange(0, Bolts[i].Num() - 1);
		Out[i] = bHas ? Bolts[i][Its].Number : INDEX_NONE;
	}
	return Out;
}

int32 DHMods::FWardrobe::AnyCar(FRandomStream& Dice, int32 Otherwise) const
{
	constexpr float BringMods = 0.25f;
	const bool bMod = Dice.FRand() < BringMods && !ModCars.IsEmpty();
	return bMod ? ModCars[Dice.RandRange(0, ModCars.Num() - 1)].Number : Otherwise;
}

int32 DHMods::FWardrobe::AnyJob(FRandomStream& Dice) const
{
	constexpr float HaveJobs = 0.35f;
	return Dice.FRand() < HaveJobs ? Jobs[Dice.RandRange(0, Jobs.Num() - 1)].Number : INDEX_NONE;
}

int32 DHMods::Find(ModKind Kind, const FString& Id)
{
	if (Id.IsEmpty())
	{
		return INDEX_NONE;
	}
	TArray<FThing> Any = Kind == ModKind::Car ? Cars() : Kind == ModKind::Paint ? PaintJobs() : TArray<FThing>();
	for (int32 i = 0; Kind == ModKind::Gear && i < dh::port::kMounts; ++i)
	{
		Any.Append(Gear(static_cast<dh::port::Mount>(i)));
	}
	const FThing* It = Any.FindByPredicate([&](const FThing& Each) { return Each.Id == Id; });
	return It ? It->Number : INDEX_NONE;
}

void DHMods::Draw(int32 Job, int32 Number, TFunction<void(UTexture2D*)> Then)
{
	const dh::port::PaintJob* It = dh::port::paint_job(Job);
	if (!It)
	{
		return;
	}
	const uint64 Key = uint64(Job) << 32 | uint32(It->numbered ? Number : 0);
	if (const TWeakObjectPtr<UTexture2D>* Known = Drawn.Find(Key); Known && Known->IsValid())
	{
		Then(Known->Get());
		return;
	}
	if (TArray<TFunction<void(UTexture2D*)>>* Others = Waiting.Find(Key))
	{
		Others->Add(MoveTemp(Then));
		return;
	}
	Waiting.Add(Key).Add(MoveTemp(Then));
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const int32 Size = UDHUserSettings::OnDeck() ? 1024 : 2048;
	UE::Tasks::Launch(UE_SOURCE_LOCATION, [It, Key, Number, Size, Home = Homes.FindRef(Job), &Module] {
		TMap<FString, dh::port::Picture> Pictures;
		if (!Home.IsEmpty())
		{
			FString Trouble;
			TSharedPtr<FModFiles> Box;
			for (const dh::port::PaintPart& Part : It->parts)
			{
				const FString Name = Text(Part.file);
				TArray<uint8> Bytes;
				if (Name.IsEmpty() || Pictures.Contains(Name))
				{
					continue;
				}
				Box = Box ? Box : FModFiles::Open(Home, Trouble);
				dh::port::Picture& Picture = Pictures.Add(Name);
				if (Box && (Box->Read(TEXT("paint") / Name, MostPicture, Bytes) || Box->Read(Name, MostPicture, Bytes)))
				{
					Picture = Decode(Bytes, Module);
				}
				if (!Picture.good())
				{
					UE_LOG(LogDemolitionHill, Warning, TEXT("No picture %s for the paint job %s, or it's bigger than %d dots"), *Name, *Text(It->id), MostDots);
				}
			}
		}
		std::vector<dh::port::Picture> Levels = dh::port::draw_job(*It, Number, Size, Size / 2, [&Pictures](const std::string& File) -> const dh::port::Picture* {
			const dh::port::Picture* Found = Pictures.Find(Text(File));
			return Found && Found->good() ? Found : nullptr;
		});
		AsyncTask(ENamedThreads::GameThread, [Key, Levels = MoveTemp(Levels)] {
			TArray<TFunction<void(UTexture2D*)>> All;
			if (Waiting.RemoveAndCopyValue(Key, All) && !IsEngineExitRequested())
			{
				UTexture2D* Made = MakeTexture(Levels);
				Drawn.Add(Key, Made);
				for (const TFunction<void(UTexture2D*)>& Each : All)
				{
					Each(Made);
				}
			}
		});
	});
}
