// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHControls.h"

#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "DHGamepad.h"
#include "DHSettings.h"

using dh::port::PadKind;

namespace
{
	constexpr int32 kActions = int32(EDHAction::Count);

	struct FAction
	{
		const TCHAR* Id;  // in the settings file
		const TCHAR* Title;
		const TCHAR* Note;
		FKey Key;
		FKey Other;
		FKey Pad;
	};
	const FAction& Of(EDHAction What)
	{
		static const FAction All[kActions] = {
			{TEXT("Throttle"), TEXT("Throttle"), TEXT(""), EKeys::W, EKeys::Up, EKeys::Gamepad_RightTrigger},
			{TEXT("Brake"), TEXT("Brake"), TEXT("With the automatic also reverse: hold it once you've stopped."), EKeys::S, EKeys::Down, EKeys::Gamepad_LeftTrigger},
			{TEXT("Left"), TEXT("Steer left"), TEXT(""), EKeys::A, EKeys::Left, EKeys::Gamepad_LeftStick_Left},
			{TEXT("Right"), TEXT("Steer right"), TEXT(""), EKeys::D, EKeys::Right, EKeys::Gamepad_LeftStick_Right},
			{TEXT("Handbrake"), TEXT("Handbrake"), TEXT("Locks the rear wheels, to get the tail round."), EKeys::SpaceBar, FKey(), EKeys::Gamepad_FaceButton_Bottom},
			{TEXT("ShiftUp"), TEXT("Shift up"), TEXT("With the manual gearbox. The gear turns red when it's time."), EKeys::E, FKey(), EKeys::Gamepad_RightShoulder},
			{TEXT("ShiftDown"), TEXT("Shift down"), TEXT("Below first are neutral and reverse."), EKeys::Q, FKey(), EKeys::Gamepad_LeftShoulder},
			{TEXT("Gearbox"), TEXT("Change gearbox"), TEXT("From automatic to manual and back, while you drive."), EKeys::G, FKey(), EKeys::Gamepad_DPad_Up},
			{TEXT("Reset"), TEXT("Back on the track"), TEXT(""), EKeys::R, FKey(), EKeys::Gamepad_FaceButton_Top},
			{TEXT("Horn"), TEXT("Horn"), TEXT("For as long as you hold it. Everybody hears it."), EKeys::H, FKey(), EKeys::Gamepad_FaceButton_Left},
			{TEXT("View"), TEXT("Change view"), TEXT("From behind the car to the driver's seat and back. The right stick looks around in both."), EKeys::V, FKey(), EKeys::Gamepad_RightThumbstick},
			{TEXT("LookBack"), TEXT("Look back"), TEXT("For as long as you hold it."), EKeys::C, FKey(), EKeys::Gamepad_LeftThumbstick},
			{TEXT("Use"), TEXT("Use item"), TEXT("What you got out of a crate, in an arcade race. With Ctrl held, or the left stick pulled back, it goes behind you."), EKeys::F, FKey(), EKeys::Gamepad_FaceButton_Right},
		};
		return All[FMath::Clamp(int32(What), 0, kActions - 1)];
	}

	// Sticks and triggers come as buttons to the menu, and as axes to whoever wants to know how far.
	struct FAxis
	{
		FKey Button;
		FKey Axis;
		double Way;
		double DeadZone;
	};
	const FAxis* AxisOf(const FKey& Button)
	{
		constexpr double Stick = 0.15, Trigger = 0.02;
		static const FAxis All[] = {
			{EKeys::Gamepad_RightTrigger, EKeys::Gamepad_RightTriggerAxis, 1.0, Trigger}, {EKeys::Gamepad_LeftTrigger, EKeys::Gamepad_LeftTriggerAxis, 1.0, Trigger},
			{EKeys::Gamepad_LeftStick_Left, EKeys::Gamepad_LeftX, -1.0, Stick}, {EKeys::Gamepad_LeftStick_Right, EKeys::Gamepad_LeftX, 1.0, Stick},
			{EKeys::Gamepad_LeftStick_Up, EKeys::Gamepad_LeftY, 1.0, Stick}, {EKeys::Gamepad_LeftStick_Down, EKeys::Gamepad_LeftY, -1.0, Stick},
			{EKeys::Gamepad_RightStick_Left, EKeys::Gamepad_RightX, -1.0, Stick}, {EKeys::Gamepad_RightStick_Right, EKeys::Gamepad_RightX, 1.0, Stick},
			{EKeys::Gamepad_RightStick_Up, EKeys::Gamepad_RightY, 1.0, Stick}, {EKeys::Gamepad_RightStick_Down, EKeys::Gamepad_RightY, -1.0, Stick},
		};
		return Algo::FindBy(All, Button, &FAxis::Button);
	}

	const FDHBinding& Bound(EDHAction What)
	{
		return UDHUserSettings::Get()->Bindings[int32(What)];
	}

	/** Until something has been used, a Deck is all gamepad. */
	bool& LastOnPad()
	{
		static bool bPad = UDHUserSettings::OnDeck();
		return bPad;
	}

	/** Whose names the gamepad's buttons go by: the last one's that was used, or the one that's plugged in. */
	PadKind& Brand()
	{
		static PadKind Its = FParse::Param(FCommandLine::Get(), TEXT("playstation")) ? PadKind::DualShock4 : PadKind::None;
		static bool bKnown = Its != PadKind::None || UDHUserSettings::Testing();
		if (!bKnown && DHGamepad::Attached() != PadKind::None)
		{
			bKnown = true;
			Its = DHGamepad::Attached();
		}
		return Its;
	}
	void Handled(bool bPad, bool bKey)
	{
		if (bPad)
		{
			LastOnPad() = true;
			const PadKind Now = DHGamepad::InUse();
			if (Now != Brand() && !UDHUserSettings::Testing())
			{
				Brand() = Now;
			}
		}
		else if (bKey)
		{
			LastOnPad() = false;
		}
	}
	bool PlayStation() { return !UDHUserSettings::OnDeck() && Brand() != PadKind::None; }
}

const TCHAR* DHControls::Title(EDHAction What) { return Of(What).Title; }
const TCHAR* DHControls::Note(EDHAction What) { return Of(What).Note; }
bool DHControls::OnGamepad() { return LastOnPad(); }
void DHControls::Used(const FKey& Key) { Handled(Key.IsGamepadKey(), true); }
const TCHAR* DHControls::BreakButton()
{
	return UDHUserSettings::OnDeck() ? TEXT("View button") : !PlayStation() ? TEXT("Back") : Brand() == PadKind::DualSense ? TEXT("Create") : TEXT("Share");
}
const TCHAR* DHControls::StartButton() { return UDHUserSettings::OnDeck() ? TEXT("Menu button") : PlayStation() ? TEXT("Options") : TEXT("Start"); }

TArray<FDHBinding> DHControls::Defaults()
{
	TArray<FDHBinding> All;
	for (int32 i = 0; i < kActions; ++i)
	{
		const FAction& Each = Of(EDHAction(i));
		All.Add({Each.Id, Each.Key, Each.Other, Each.Pad});
	}
	return All;
}

bool DHControls::Allowed(const FKey& Key)
{
	for (const FKey& Needed : {EKeys::Escape, EKeys::Enter, EKeys::Tilde, EKeys::Gamepad_Special_Left, EKeys::Gamepad_Special_Right})
	{
		if (Key == Needed)
		{
			return false;
		}
	}
	return Key.IsValid() && Key.IsBindableInBlueprints() && !Key.IsAnalog() && !Key.IsMouseButton() && !Key.IsTouch() && !Key.IsGesture();
}

void DHControls::Clean(TArray<FDHBinding>& Bindings)
{
	TArray<FDHBinding> All = Defaults();
	// Looking back had the button that items want now. Whoever left it there gets the new one.
	const auto Has = [&Bindings](const TCHAR* Action) { return Bindings.FindByPredicate([Action](const FDHBinding& Any) { return Any.Action == Action; }); };
	FDHBinding* Back = Has(TEXT("LookBack"));
	if (Back && !Has(TEXT("Use")) && Back->Pad == EKeys::Gamepad_FaceButton_Right && !Bindings.ContainsByPredicate([](const FDHBinding& Any) { return Any.Pad == EKeys::Gamepad_LeftThumbstick; }))
	{
		Back->Pad = EKeys::Gamepad_LeftThumbstick;
	}
	// What the player chose comes first: something new that wants one of those keys goes without.
	TSet<FKey> Taken;
	const auto Fits = [](const FKey& Key, bool bPad) { return Allowed(Key) && Key.IsGamepadKey() == bPad; };
	for (const FDHBinding& Saved : Bindings)
	{
		if (All.ContainsByPredicate([&Saved](const FDHBinding& Any) { return Any.Action == Saved.Action; }))
		{
			Taken.Append({Saved.Key, Saved.Other, Saved.Pad});
		}
	}
	const auto Free = [&Taken](FKey& Key) { Key = Taken.Contains(Key) ? FKey() : Key; };
	for (FDHBinding& Each : All)
	{
		const FDHBinding* Saved = Bindings.FindByPredicate([&Each](const FDHBinding& Any) { return Any.Action == Each.Action; });
		if (Saved && Fits(Saved->Key, false))
		{
			Each.Key = Saved->Key;
			Each.Other = Fits(Saved->Other, false) ? Saved->Other : FKey();
		}
		else
		{
			Free(Each.Key);
			Free(Each.Other);
		}
		if (Saved && Fits(Saved->Pad, true))
		{
			Each.Pad = Saved->Pad;
		}
		else
		{
			Free(Each.Pad);
		}
	}
	// One key for two things is a file somebody edited.
	TSet<FKey> Seen;
	for (const FDHBinding& Each : All)
	{
		for (const FKey& Key : {Each.Key, Each.Other, Each.Pad})
		{
			bool bTwice = false;
			Seen.Add(Key, &bTwice);
			if (bTwice && Key.IsValid())
			{
				Bindings = Defaults();
				return;
			}
		}
	}
	Bindings = MoveTemp(All);
}

EDHAction DHControls::Bind(TArray<FDHBinding>& Bindings, EDHAction What, const FKey& Key)
{
	FDHBinding& Mine = Bindings[int32(What)];
	if (Key == Mine.Key || Key == Mine.Other || Key == Mine.Pad)
	{
		return EDHAction::Count;
	}
	EDHAction From = EDHAction::Count;
	for (int32 i = 0; i < Bindings.Num(); ++i)
	{
		FDHBinding& Its = Bindings[i];
		if (Its.Pad == Key)
		{
			Its.Pad = Mine.Pad;
		}
		else if (Its.Other == Key)
		{
			Its.Other = FKey();
		}
		else if (Its.Key == Key)
		{
			Its.Key = Its.Other.IsValid() ? Its.Other : Mine.Key;
			Its.Other = FKey();
		}
		else
		{
			continue;
		}
		From = EDHAction(i);
	}
	if (Key.IsGamepadKey())
	{
		Mine.Pad = Key;
	}
	else
	{
		Mine.Key = Key;
		Mine.Other = FKey();
	}
	return From;
}

double DHControls::Pull(const APlayerController& Player, EDHAction What)
{
	const FDHBinding& Its = Bound(What);
	if ((Its.Key.IsValid() && Player.IsInputKeyDown(Its.Key)) || (Its.Other.IsValid() && Player.IsInputKeyDown(Its.Other)))
	{
		Handled(false, true);
		return 1.0;
	}
	double Far = 0.0;
	if (const FAxis* Axis = AxisOf(Its.Pad))
	{
		const double At = Player.GetInputAnalogKeyState(Axis->Axis) * Axis->Way;
		// From nothing, not with a jump, where the dead zone ends.
		Far = At > Axis->DeadZone ? FMath::Min((At - Axis->DeadZone) / (1.0 - Axis->DeadZone), 1.0) : 0.0;
	}
	else if (Its.Pad.IsValid())
	{
		Far = Player.IsInputKeyDown(Its.Pad) ? 1.0 : 0.0;
	}
	Handled(Far > 0.0, false);
	return Far;
}

bool DHControls::Tapped(const APlayerController& Player, EDHAction What)
{
	const FDHBinding& Its = Bound(What);
	const auto Just = [&Player](const FKey& Key) { return Key.IsValid() && Player.WasInputKeyJustPressed(Key); };
	const bool bPad = Just(Its.Pad);
	const bool bKey = Just(Its.Key) || Just(Its.Other);
	Handled(bPad, bKey);
	return bPad || bKey;
}

bool DHControls::Backwards(const APlayerController& Player)
{
	return Player.IsInputKeyDown(EKeys::LeftControl) || Player.IsInputKeyDown(EKeys::RightControl) || Player.GetInputAnalogKeyState(EKeys::Gamepad_LeftY) < -0.5f;
}

double DHControls::Look(const APlayerController& Player)
{
	for (const FDHBinding& Each : UDHUserSettings::Get()->Bindings)
	{
		const FAxis* Axis = AxisOf(Each.Pad);
		if (Axis && (Axis->Axis == EKeys::Gamepad_RightX || Axis->Axis == EKeys::Gamepad_RightY))
		{
			return 0.0;
		}
	}
	const FVector2D Stick(Player.GetInputAnalogKeyState(EKeys::Gamepad_RightX), Player.GetInputAnalogKeyState(EKeys::Gamepad_RightY));
	return FMath::RadiansToDegrees(FMath::Atan2(Stick.X, Stick.Y)) * FMath::SmoothStep(0.25, 0.7, Stick.Size());
}

FString DHControls::Name(const FKey& Key)
{
	static const TMap<FKey, const TCHAR*> Short = {
		{EKeys::SpaceBar, TEXT("Space")},
		{EKeys::Gamepad_FaceButton_Bottom, TEXT("A")}, {EKeys::Gamepad_FaceButton_Right, TEXT("B")}, {EKeys::Gamepad_FaceButton_Left, TEXT("X")}, {EKeys::Gamepad_FaceButton_Top, TEXT("Y")},
		{EKeys::Gamepad_LeftShoulder, TEXT("LB")}, {EKeys::Gamepad_RightShoulder, TEXT("RB")}, {EKeys::Gamepad_LeftTrigger, TEXT("LT")}, {EKeys::Gamepad_RightTrigger, TEXT("RT")},
		{EKeys::Gamepad_LeftThumbstick, TEXT("Left stick in")}, {EKeys::Gamepad_RightThumbstick, TEXT("Right stick in")},
		{EKeys::Gamepad_LeftStick_Left, TEXT("Left stick left")}, {EKeys::Gamepad_LeftStick_Right, TEXT("Left stick right")}, {EKeys::Gamepad_LeftStick_Up, TEXT("Left stick up")}, {EKeys::Gamepad_LeftStick_Down, TEXT("Left stick down")},
		{EKeys::Gamepad_RightStick_Left, TEXT("Right stick left")}, {EKeys::Gamepad_RightStick_Right, TEXT("Right stick right")}, {EKeys::Gamepad_RightStick_Up, TEXT("Right stick up")}, {EKeys::Gamepad_RightStick_Down, TEXT("Right stick down")},
		{EKeys::Gamepad_DPad_Up, TEXT("D-pad up")}, {EKeys::Gamepad_DPad_Down, TEXT("D-pad down")}, {EKeys::Gamepad_DPad_Left, TEXT("D-pad left")}, {EKeys::Gamepad_DPad_Right, TEXT("D-pad right")},
	};
	// As they're marked on a Steam Deck.
	static const TMap<FKey, const TCHAR*> Deck = {
		{EKeys::Gamepad_LeftShoulder, TEXT("L1")}, {EKeys::Gamepad_RightShoulder, TEXT("R1")}, {EKeys::Gamepad_LeftTrigger, TEXT("L2")}, {EKeys::Gamepad_RightTrigger, TEXT("R2")},
		{EKeys::Gamepad_LeftThumbstick, TEXT("L3")}, {EKeys::Gamepad_RightThumbstick, TEXT("R3")},
	};
	// And as people say them on a PlayStation; its shoulders and sticks are the Deck's.
	static const TMap<FKey, const TCHAR*> Shapes = {
		{EKeys::Gamepad_FaceButton_Bottom, TEXT("Cross")}, {EKeys::Gamepad_FaceButton_Right, TEXT("Circle")}, {EKeys::Gamepad_FaceButton_Left, TEXT("Square")}, {EKeys::Gamepad_FaceButton_Top, TEXT("Triangle")},
	};
	if (!Key.IsValid())
	{
		return TEXT("none");
	}
	const bool bShapes = PlayStation();
	const TCHAR* const* Its = bShapes && Shapes.Contains(Key) ? Shapes.Find(Key) : bShapes || UDHUserSettings::OnDeck() ? Deck.Find(Key) : nullptr;
	const TCHAR* const* Ours = Its ? Its : Short.Find(Key);
	return Ours ? FString(*Ours) : Key.GetDisplayName(false).ToString();
}

FString DHControls::Keys(EDHAction What, bool bPad)
{
	const FDHBinding& Its = Bound(What);
	return bPad ? Name(Its.Pad) : Its.Other.IsValid() ? Name(Its.Key) + TEXT(" or ") + Name(Its.Other) : Name(Its.Key);
}

FString DHControls::Hint(EDHAction What)
{
	return LastOnPad() ? Name(Bound(What).Pad) : Name(Bound(What).Key);
}

FString DHControls::Summary()
{
	const auto All = [](bool bPad) {
		const auto Key = [bPad](EDHAction What) { return Name(bPad ? Bound(What).Pad : Bound(What).Key); };
		const FString Left = Key(EDHAction::Left), Right = Key(EDHAction::Right);
		// "Left stick" will do for "Left stick left and left stick right".
		const FString Both = Left.EndsWith(TEXT(" left")) ? Left.LeftChop(5) : FString();
		const FString Steer = !Both.IsEmpty() && Right == Both + TEXT(" right") ? Both : Left + TEXT(" and ") + (Right.Len() > 1 ? Right.ToLower() : Right);
		return FString::Printf(TEXT("%s throttle, %s brake, %s to steer, %s handbrake, %s and %s to shift, %s back on the track, %s horn, %s changes the view, %s uses an item, %s for a break."),
			*Key(EDHAction::Throttle), *Key(EDHAction::Brake), *Steer, *Key(EDHAction::Handbrake),
			*Key(EDHAction::ShiftUp), *Key(EDHAction::ShiftDown), *Key(EDHAction::Reset), *Key(EDHAction::Horn), *Key(EDHAction::View), *Key(EDHAction::Use), bPad ? BreakButton() : TEXT("Esc"));
	};
	return UDHUserSettings::OnDeck() ? All(true) : All(false) + TEXT("\nGamepad: ") + All(true);
}
