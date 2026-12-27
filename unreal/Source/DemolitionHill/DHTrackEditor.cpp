// SPDX-License-Identifier: GPL-3.0-or-later
// Tracks of the player's own: the list of them, the drawing board and the test
// drive. After the track editor of Jim Smith's Demolition Hill, by its ideas.
#include "DHGameMode.h"

#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"

#include "DHControls.h"
#include "DHMenu.h"
#include "DHSettings.h"
#include "DHTrackMap.h"
#include "DHTracks.h"

namespace
{
	using dh::port::OwnTrack;

	constexpr const TCHAR* ListTitle = TEXT("TRACKS");
	constexpr const TCHAR* BoardTitle = TEXT("DRAWING BOARD");
	constexpr double KeepEvery = 4.0;  // s, what's being drawn
	constexpr double SureFor = 5.0;    // s

	FDHMenuRow Does(const TCHAR* Name, const FString& Note, TFunction<void()> Go)
	{
		FDHMenuRow Row;
		Row.Name = Name;
		Row.Note = Note;
		Row.Go = MoveTemp(Go);
		return Row;
	}
	const TCHAR* Landscape(int32 Scenery)
	{
		const TCHAR* const Names[OwnTrack::kSceneries] = {TEXT("Farmland"), TEXT("Desert"), TEXT("Mountains")};
		return Names[Scenery];
	}
}

/** Where all begins: which one to look at, race, change or throw away. */
FDHMenuPage ADHGameMode::TracksPage(const FString& Said, bool bSure)
{
	FDHMenuPage Page;
	Page.Title = ListTitle;
	const TArray<DHTracks::FEntry>& All = DHTracks::All();
	const DHTracks::FEntry* Now = DHTracks::Find(LookingAt);
	Now = Now ? Now : &All[0];  // there are always the ones that come with the game
	const DHTracks::FEntry It = *Now;
	LookingAt = It.Key;
	const auto Again = [this](const FString& Words = FString(), bool bAsked = false) { Menu->Show(TracksPage(Words, bAsked), Menu->Row()); };
	Page.Under = !Said.IsEmpty() ? Said : FString(TEXT("Draw one, race it, and take your friends along"));
	OwnTrack Track;
	FString Key;
	if (DHTracks::Draft(Track, Key))
	{
		Page.Rows.Add(Does(TEXT("Carry on"), FString::Printf(TEXT("\"%s\" was on the drawing board when the game was closed, and not saved."), *DHTracks::Name(Track)), [this, Track, Key] {
			OpenBoard(MakeShared<FDHDrawing>(Track, Key));
			const DHTracks::FEntry* Was = DHTracks::Find(Key);
			Session->Drawing->Saved = Was ? Was->Track : OwnTrack();
		}));
	}
	FDHMenuRow Which;
	Which.Name = TEXT("Track");
	Which.Note = !It.Mod.IsEmpty() ? *FString::Printf(TEXT("This one came with the mod %s. %s"), *It.Mod, *It.Trouble) : It.Ours() ? TEXT("This one comes with the game.") : It.Trouble.IsEmpty() ? TEXT("One of yours, and good to race.") : *(TEXT("It can't be raced yet. ") + It.Trouble);
	Which.Value = [Name = DHTracks::Name(It.Track)] { return Name; };
	Which.Step = [this, Again](int32 By) {
		const TArray<DHTracks::FEntry>& Any = DHTracks::All();
		const int32 At = Any.IndexOfByPredicate([this](const DHTracks::FEntry& Each) { return Each.Key == LookingAt; });
		LookingAt = Any[((At + By) % Any.Num() + Any.Num()) % Any.Num()].Key;
		Again();
	};
	Page.Rows.Add(Which);
	if (It.Trouble.IsEmpty())
	{
		Page.Rows.Add(Does(TEXT("Race it"), TEXT("Puts it down as the circuit, for a race or an arcade race, by yourself or with others."), [this, It] {
			TakeTrack(It.Key);
			Menu->Show(MainPage());
		}));
	}
	Page.Rows.Add(Does(It.Ours() ? TEXT("Draw on a copy") : TEXT("Draw on it"), TEXT("Move its corners, its start line and all the rest."), [this, It] {
		OwnTrack Mine = It.Track;
		if (It.Ours())
		{
			Mine.name = TCHAR_TO_UTF8(*(TEXT("My ") + DHTracks::Name(It.Track)).Left(dh::port::kMostNameLetters));
		}
		OpenBoard(MakeShared<FDHDrawing>(Mine, It.Ours() ? FString() : It.Key));
	}));
	Page.Rows.Add(Does(TEXT("New track"), TEXT("Four corners and an empty field."), [this] { OpenBoard(MakeShared<FDHDrawing>(OwnTrack::fresh("My track"))); }));
	if (!It.Ours())
	{
		Page.Rows.Add(Does(bSure ? TEXT("Sure? Delete it") : TEXT("Delete"), TEXT("Throws its file away, for good."), [this, It, bSure, Again] {
			if (!bSure)
			{
				Again(FString(), true);
				return;
			}
			const bool bGone = DHTracks::Delete(It.Key);
			Session->Choices.Clamp();  // it may have been the circuit
			Session->Remember();
			Again((bGone ? TEXT("Gone: ") : TEXT("Its file can't be deleted: ")) + DHTracks::Name(It.Track));
		}));
	}
	if (!UDHUserSettings::OnDeck())
	{
		Page.Rows.Add(Does(TEXT("Files"), TEXT("Opens the folder with your tracks, one file for each. Give them to your friends, put theirs there, and those of Jim Smith's Demolition Hill too."), [] {
			IFileManager::Get().MakeDirectory(*DHTracks::Folder(), true);
			FPlatformProcess::ExploreFolder(*FPaths::ConvertRelativePathToFull(DHTracks::Folder()));
		}));
	}
	Page.Back = [this] { Menu->Show(MainPage(), TracksRow); };
	Page.Rows.Add(Does(TEXT("Back"), FString(), Page.Back));
	Page.Beside = SNew(SDHTrackMap).Editable(false).Drawing(MakeShared<FDHDrawing>(It.Track));
	return Page;
}

/** For the next race. */
void ADHGameMode::TakeTrack(const FString& Key)
{
	FDHChoices& It = Session->Choices;
	It.Drawn = Key;
	It.Game = int32(It.Arcade() ? EDHGame::Arcade : EDHGame::Race);
	It.TakeUsualLaps();
	Session->Remember();
}

void ADHGameMode::OpenBoard(const TSharedRef<FDHDrawing>& Drawing)
{
	Session->Drawing = Drawing;
	KeptDraft = Drawing->It.track();
	Board = SNew(SDHTrackMap).Drawing(Drawing)
		.OnTry_Lambda([this] { TryTrack(); })
		.OnSave_Lambda([this] { SaveTrack(); })
		.OnLeave_Lambda([this] { FSlateApplication::Get().SetAllUserFocus(Menu, EFocusCause::SetDirectly); });
	Menu->Show(BoardPage());
}

FDHMenuPage ADHGameMode::BoardPage()
{
	FDHMenuPage Page;
	Page.Title = BoardTitle;
	Page.Under = TEXT("Drag the corners about: the road follows");
	const TSharedPtr<FDHDrawing> On = Session->Drawing;
	// One of the numbers, one up or down.
	const auto Number = [On](const TCHAR* Name, const TCHAR* Note, const char* Kind, int32 OwnTrack::*Which, TFunction<FString(int32)> Say) {
		FDHMenuRow Row;
		Row.Name = Name;
		Row.Note = Note;
		Row.Value = [On, Which, Say] { return Say(On->It.track().*Which); };
		Row.Step = [On, Which, Kind](int32 By) {
			OwnTrack New = On->It.track();
			New.*Which += By;
			if (Which == &OwnTrack::scenery)
			{
				New.scenery = (New.scenery + OwnTrack::kSceneries) % OwnTrack::kSceneries;
			}
			On->It.remember(Kind);
			On->It.set(New.name, New.width, New.banking, New.scenery);
		};
		return Row;
	};
	Page.Rows.Add(Does(TEXT("Draw"), TEXT("Over to the map, for the keys and the gamepad. Esc comes back here. With a mouse just go ahead."), [this] {
		FSlateApplication::Get().SetAllUserFocus(Board, EFocusCause::SetDirectly);
	}));
	FDHMenuRow Name;
	Name.Name = TEXT("Name");
	Name.Note = TEXT("What it's called on the list, and in your friends' lobby.");
	Name.Value = [On] { return DHTracks::Name(On->It.track()); };
	Name.Type = [On](const FString& New) {
		const OwnTrack Track = On->It.track();
		On->It.remember("name");
		On->It.set(TCHAR_TO_UTF8(*New.Left(dh::port::kMostNameLetters)), Track.width, Track.banking, Track.scenery);
	};
	Page.Rows.Add(Name);
	Page.Rows.Add(Number(TEXT("Width"), TEXT("Wide ones have room to pass. Narrow ones have tighter bends."), "width", &OwnTrack::width, [](int32 Value) { return FString::Printf(TEXT("%d m"), Value); }));
	Page.Rows.Add(Number(TEXT("Banking"), TEXT("How far the bends lean, on clay. On asphalt and snow it's as much less as on the other tracks. Tight ones lean the most."), "banking", &OwnTrack::banking, [](int32 Value) { return Value == 0 ? FString(TEXT("Flat")) : FString::Printf(TEXT("%d degrees"), Value); }));
	Page.Rows.Add(Number(TEXT("Landscape"), TEXT("What it lies in."), "scenery", &OwnTrack::scenery, [](int32 Value) { return FString(Landscape(Value)); }));
	FDHMenuRow Tool;
	Tool.Name = TEXT("Put down");
	Tool.Note = TEXT("What a click on the map does: the road's corners, or scenery beside it, from tyres and hay to barns. Nobody can crash into that, so it has to stand clear of the walls. On the map T and N change it too.");
	Tool.Value = [On] { return FDHDrawing::ToolName(On->Tool); };
	Tool.Step = [On](int32 By) {
		const int32 All = int32(dh::port::PropIs::Count) + 1;
		On->Choose((On->Tool + 1 + By + All) % All - 1);
	};
	Page.Rows.Add(Tool);
	Page.Rows.Add(Does(TEXT("Test drive"), TEXT("Round it, with some others, for as long as you like. On the ground and in the weather that the main menu has."), [this] { TryTrack(); }));
	Page.Rows.Add(Does(TEXT("Save"), TEXT("To its own file. Then it's there to race, as a circuit."), [this] { SaveTrack(); }));
	Page.Rows.Add(Does(TEXT("Undo"), TEXT("The last thing you changed, and the one before. Ctrl+Z does it too."), [this] { Board->Undo(false); }));
	Page.Rows.Add(Does(TEXT("Do it again"), TEXT("What was undone. Ctrl+Y does it too."), [this] { Board->Undo(true); }));
	Page.Back = [this] { LeaveBoard(); };
	Page.Rows.Add(Does(TEXT("Back"), TEXT("To the list."), Page.Back));
	Page.Beside = Board;
	Page.Shortcut = [this](const FKeyEvent& Event) { return Board && Board->Shortcut(Event); };
	return Page;
}

void ADHGameMode::SaveTrack()
{
	FDHDrawing& On = *Session->Drawing;
	const FString Trouble = DHTracks::Save(On.It.track(), On.Key);
	if (!Trouble.IsEmpty())
	{
		Board->Say(Trouble);
		return;
	}
	On.Saved = On.It.track();
	DHTracks::DropDraft();
	LookingAt = On.Key;
	if (On.It.look().good())
	{
		TakeTrack(On.Key);
		Board->Say(TEXT("Saved, and it's the circuit of your next race."));
	}
	else
	{
		Session->Choices.Clamp();
		Board->Say(TEXT("Saved, but it can't be raced as it is."));
	}
}

void ADHGameMode::LeaveBoard()
{
	FDHDrawing& On = *Session->Drawing;
	const double Now = FPlatformTime::Seconds();
	if (On.Changed() && Now - AskedAt > SureFor)
	{
		AskedAt = Now;
		Board->Say(TEXT("It isn't saved. Once more drops what you've changed."));
		return;
	}
	AskedAt = -100.0;
	LookingAt = On.Key.IsEmpty() ? LookingAt : On.Key;
	DHTracks::DropDraft();
	Session->Drawing.Reset();
	Menu->Show(TracksPage());
	Board.Reset();
}

void ADHGameMode::TryTrack()
{
	FDHDrawing& On = *Session->Drawing;
	if (!On.It.look().good())
	{
		Board->Say(TEXT("Not yet: ") + FString(UTF8_TO_TCHAR(On.It.look().troubles[0].text.c_str())));
		return;
	}
	KeepBoard();
	Session->bTrying = true;
	Session->bInMenu = false;
	LoadAgain(TEXT("Loading..."));
}

/** Back from the test drive. */
void ADHGameMode::EndTry()
{
	Session->bTrying = false;
	Session->bAtBoard = true;
	Session->bInMenu = true;
	LoadAgain(TEXT("Back to the drawing board..."));
}

/** Whatever becomes of the game, what's been drawn is there next time. */
void ADHGameMode::KeepBoard()
{
	if (Session && Session->Drawing && Session->Drawing->Changed() && !(Session->Drawing->It.track() == KeptDraft))
	{
		KeptDraft = Session->Drawing->It.track();
		DHTracks::KeepDraft(KeptDraft, Session->Drawing->Key);
	}
}

void ADHGameMode::RunBoard()
{
	const double Now = FPlatformTime::Seconds();
	if (Board && Now - KeptAt > KeepEvery && !Board->Holding())
	{
		KeptAt = Now;
		KeepBoard();
	}
}
