// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHTrackMap.h"

#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

#include "dh/port/land.hpp"

#include "DHControls.h"
#include "DHSettings.h"

namespace
{
	using dh::port::MapPoint;
	using dh::port::OwnTrack;
	using dh::port::TrackLook;

	const FLinearColor Amber(1.0f, 0.55f, 0.08f);
	const FLinearColor Bright(0.92f, 0.92f, 0.9f);
	const FLinearColor Dim(0.55f, 0.55f, 0.53f);
	const FLinearColor Alarm(1.0f, 0.16f, 0.08f);
	constexpr double Handle = 15.0;     // half a corner's, in pixels
	constexpr double GridStep = 50.0;   // m
	constexpr double KeyStep = 5.0;     // m
	constexpr int32 RadiusStep = 2;     // m
	constexpr int32 TurnStep = 15;      // degrees
	constexpr double LeastThing = 8.0;  // pixels: a bale would be a speck
	constexpr double StickSpeed = 620.0;  // pixels a second
	constexpr double LeastZoom = 0.4, MostZoom = 12.0;
	constexpr double SayFor = 4.0;  // s

	float Small()
	{
		return UDHUserSettings::OnDeck() ? 1.2f : 1.0f;
	}
	FSlateFontInfo Font(const TCHAR* Face, float Size)
	{
		return FCoreStyle::GetDefaultFontStyle(Face, Size * Small());
	}
	const FSlateBrush* White()
	{
		return FCoreStyle::Get().GetBrush("GenericWhiteBox");
	}
	/** What's below the map: how long it is, and what's wrong. */
	double Foot()
	{
		return 132.0 * Small();
	}
	/** Of each of dh::port::props(). */
	const FLinearColor Colors[] = {{0.1f, 0.1f, 0.11f}, {0.7f, 0.45f, 0.1f}, {0.75f, 0.1f, 0.42f}, {0.03f, 0.27f, 0.05f}, {0.12f, 0.27f, 0.7f}, {0.17f, 0.38f, 0.04f}, {0.34f, 0.34f, 0.32f},
		{1.0f, 0.75f, 0.25f}, {0.08f, 0.38f, 0.45f}, {0.36f, 0.13f, 0.04f}, {0.42f, 0.04f, 0.02f}, {0.55f, 0.5f, 0.4f}, {0.3f, 0.42f, 0.5f}};
	static_assert(UE_ARRAY_COUNT(Colors) == int32(dh::port::PropIs::Count));
	/** Those with a front, that looks at the road. */
	bool HasFront(int32 What)
	{
		using dh::port::PropIs;
		const PropIs It = PropIs(What);
		return It == PropIs::Booth || It == PropIs::Car || It == PropIs::Lamp || It == PropIs::House;
	}
	double Curved(double Value)
	{
		const double Past = FMath::Max(FMath::Abs(Value) - 0.18, 0.0) / 0.82;
		return FMath::Sign(Value) * Past * Past;
	}
}

FString FDHDrawing::ToolName(int32 What)
{
	return What < 0 ? FString(TEXT("The road")) : FString(UTF8_TO_TCHAR(dh::port::props()[size_t(What)].name));
}

void FDHDrawing::Choose(int32 What)
{
	Tool = What;
	LastThing = What >= 0 ? What : LastThing;
	Picked = PickedThing = INDEX_NONE;
}

void SDHTrackMap::Construct(const FArguments& Args)
{
	Drawing = Args._Drawing;
	bEditable = Args._Editable;
	Try = Args._OnTry;
	Keep = Args._OnSave;
	Leave = Args._OnLeave;
	SetClipping(EWidgetClipping::ClipToBounds);
}

void SDHTrackMap::Say(const FString& What)
{
	Message = What;
	SaidAt = FPlatformTime::Seconds();
}

// --- Where things are ---------------------------------------------------------------

double SDHTrackMap::Scale(const FGeometry& Geometry) const
{
	const FVector2D Size = Geometry.GetLocalSize();
	const double All = FMath::Max(FMath::Min(Size.X, Size.Y - Foot()), 50.0) / (2.0 * OwnTrack::kPropReach + 16.0);
	return Drawing && Drawing->Zoom > 0.0 ? Drawing->Zoom : All;
}

FVector2D SDHTrackMap::Middle(const FGeometry& Geometry) const
{
	const FVector2D Size = Geometry.GetLocalSize();
	return FVector2D(Size.X * 0.5, (Size.Y - Foot()) * 0.5);
}

FVector2D SDHTrackMap::ToScreen(const FGeometry& Geometry, double X, double Z) const
{
	return Middle(Geometry) + FVector2D(X - Drawing->MiddleX, Z - Drawing->MiddleZ) * Scale(Geometry);
}

FVector2D SDHTrackMap::Spot(double X, double Z) const
{
	return FVector2D(GetCachedGeometry().LocalToAbsolute(FVector2f(ToScreen(GetCachedGeometry(), X, Z))));
}

void SDHTrackMap::PointAt(const FGeometry& Geometry, const FVector2D& Local)
{
	const FVector2D At = (Local - Middle(Geometry)) / Scale(Geometry);
	Drawing->CursorX = Drawing->MiddleX + At.X;
	Drawing->CursorZ = Drawing->MiddleZ + At.Y;
}

double SDHTrackMap::Reach(const FGeometry& Geometry) const
{
	return Handle * 1.3 / Scale(Geometry);
}

int32 SDHTrackMap::ThingUnder(const FGeometry& Geometry) const
{
	return Drawing->It.prop_near(Drawing->CursorX, Drawing->CursorZ, Handle * 0.8 / Scale(Geometry));
}

int32 SDHTrackMap::Under(const FGeometry& Geometry) const
{
	return Drawing->It.corner_near(Drawing->CursorX, Drawing->CursorZ, Reach(Geometry));
}

bool SDHTrackMap::OverStart(const FGeometry& Geometry) const
{
	const TrackLook& Seen = Drawing->It.look();
	return Seen.straight >= 0 && FMath::Sqrt(FMath::Square(Seen.line_at.x - Drawing->CursorX) + FMath::Square(Seen.line_at.z - Drawing->CursorZ)) < FMath::Max(Reach(Geometry), 9.0);
}

int32 SDHTrackMap::Meant(const FGeometry& Geometry) const
{
	if (OnThings())
	{
		const int32 Thing = ThingUnder(Geometry);
		return Thing >= 0 ? Thing : Drawing->PickedThing < int32(Drawing->It.track().props.size()) ? Drawing->PickedThing : INDEX_NONE;
	}
	const int32 Here = Under(Geometry);
	return Here >= 0 ? Here : Drawing->Picked < int32(Drawing->It.track().corners.size()) ? Drawing->Picked : INDEX_NONE;
}

/** Outlines, in case somebody wants something there: what the fair has makes way. */
void SDHTrackMap::LookRound()
{
	using dh::port::Land;
	using dh::port::OvalTrack;
	using dh::port::Vec3;
	if (Grab != EGrab::Nothing && Grab != EGrab::Map)
	{
		return;
	}
	OwnTrack Now = Drawing->It.track();
	Now.name.clear();
	if (Now == FairOf)
	{
		return;
	}
	FairOf = Now;
	Fair.Reset();
	const TrackLook& Seen = Drawing->It.look();
	if (!Seen.good())
	{
		return;
	}
	const OvalTrack Track = OvalTrack::own(Drawing->It.track());
	const dh::port::TrackLay Lay(Seen);
	const auto Add = [&](const TCHAR* Name, double FromX, double ToX, double FromZ, double ToZ) {
		FSpot Spot;
		Spot.Name = Name;
		for (const FVector2D& Each : {FVector2D(FromX, FromZ), FVector2D(ToX, FromZ), FVector2D(ToX, ToZ), FVector2D(FromX, ToZ)})
		{
			const MapPoint On = Lay.to_map({Each.X, Each.Y});
			Spot.Corners.Add(FVector2D(On.x, On.z));
		}
		Fair.Add(Spot);
	};
	for (const OvalTrack::Stand& Stand : Track.stands())
	{
		if (Stand.length > 0.0)
		{
			const Vec3 Near = Stand.at.to_world({Track.track_width * 0.5 + 3.0, 0.0, Stand.length * 0.5}), Far = Stand.at.to_world({Track.track_width * 0.5 + 11.0, 0.0, -Stand.length * 0.5});
			Add(TEXT("Stand"), Near.x, Far.x, Near.z, Far.z);
		}
	}
	const double Out = Land::parking(Track);
	Add(TEXT("Visitors' cars"), Out - 3.0, Out + (Land::kParkingRows - 1) * Land::kParkingRow + 3.0, Land::kParkingFrom, Land::kParkingTo);
	if (Drawing->It.track().scenery == 0)
	{
		const Vec3 Wheel = Land::wheel(Track);
		Add(TEXT("Big wheel"), Wheel.x - 17.0, Wheel.x + 17.0, Wheel.z - 4.0, Wheel.z + 4.0);
	}
}

// --- What's done to it --------------------------------------------------------------

void SDHTrackMap::SwitchTool(int32 To)
{
	LetGo(true);
	Drawing->Choose(To);
	Say(FString());
}

/** Whatever is under the cursor, or a new corner. */
void SDHTrackMap::Take(const FGeometry& Geometry, bool bKeepHold)
{
	Before = Drawing->It.track();
	Hold = FVector2D::ZeroVector;
	if (OnThings())
	{
		Drawing->It.remember();
		int32 Thing = ThingUnder(Geometry);
		const bool bPut = Thing < 0;
		if (bPut)
		{
			Thing = Drawing->It.add_prop(Drawing->Tool, Drawing->CursorX, Drawing->CursorZ);
			if (Thing < 0)
			{
				Drawing->It.take_back();
				Say(FString::Printf(TEXT("%d things is the most there can be."), OwnTrack::kMostProps));
				return;
			}
		}
		Drawing->PickedThing = Thing;
		if (!bPut || bKeepHold)
		{
			Grab = EGrab::Thing;
			const OwnTrack::Prop& It = Drawing->It.track().props[Thing];
			Hold = bPut ? FVector2D::ZeroVector : FVector2D(It.x - Drawing->CursorX, It.z - Drawing->CursorZ);
		}
		return;
	}
	int32 Corner = Under(Geometry);
	Drawing->It.remember();
	if (Corner < 0 && OverStart(Geometry))
	{
		Grab = EGrab::Start;
		return;
	}
	const bool bNew = Corner < 0;
	if (bNew)
	{
		Corner = Drawing->It.add(Drawing->CursorX, Drawing->CursorZ);
		if (Corner < 0)
		{
			Drawing->It.take_back();
			Say(FString::Printf(TEXT("%d corners is the most there can be."), OwnTrack::kMostCorners));
			return;
		}
	}
	Drawing->Picked = Corner;
	if (!bNew || bKeepHold)
	{
		Grab = EGrab::Corner;
	}
}

void SDHTrackMap::Drag(bool bRound)
{
	const double Step = Grab == EGrab::Thing ? 5.0 : 10.0;
	const auto Even = [bRound, Step](double Value) { return bRound ? FMath::RoundToDouble(Value / Step) * Step : Value; };
	if (Grab == EGrab::Thing)
	{
		Drawing->It.move_prop(Drawing->PickedThing, Even(Drawing->CursorX + Hold.X), Even(Drawing->CursorZ + Hold.Y));
		return;
	}
	if (Grab == EGrab::Corner)
	{
		Drawing->It.move(Drawing->Picked, Even(Drawing->CursorX), Even(Drawing->CursorZ));
	}
	else if (Grab == EGrab::Start)
	{
		Drawing->It.start_near(Drawing->CursorX, Drawing->CursorZ);
	}
}

void SDHTrackMap::LetGo(bool bKeep)
{
	if ((Grab == EGrab::Corner || Grab == EGrab::Start || Grab == EGrab::Thing) && (!bKeep || Drawing->It.track() == Before))
	{
		Drawing->It.take_back();
	}
	Drawing->It.settle();
	// The road ends before the map does. A cursor that went on without what it
	// carried comes back to it, or the next button would find nothing there.
	const OwnTrack& Now = Drawing->It.track();
	if (!bPointer && Grab == EGrab::Corner && Drawing->Picked >= 0 && Drawing->Picked < int32(Now.corners.size()))
	{
		Drawing->CursorX = Now.corners[Drawing->Picked].x;
		Drawing->CursorZ = Now.corners[Drawing->Picked].z;
	}
	else if (!bPointer && Grab == EGrab::Thing && Drawing->PickedThing >= 0 && Drawing->PickedThing < int32(Now.props.size()))
	{
		Drawing->CursorX = Now.props[Drawing->PickedThing].x;
		Drawing->CursorZ = Now.props[Drawing->PickedThing].z;
	}
	Grab = EGrab::Nothing;
}

void SDHTrackMap::RemoveHere(const FGeometry& Geometry)
{
	LetGo(true);
	if (OnThings())
	{
		const int32 Thing = ThingUnder(Geometry);
		if (Thing < 0)
		{
			Say(TEXT("There's nothing here to take away. T goes over to the road."));
			return;
		}
		Drawing->It.remember();
		Drawing->It.remove_prop(Thing);
		Drawing->PickedThing = INDEX_NONE;
		return;
	}
	const int32 Corner = Under(Geometry);
	if (Corner < 0)
	{
		Say(TEXT("There's no corner here to take away."));
		return;
	}
	Drawing->It.remember();
	if (!Drawing->It.remove(Corner))
	{
		Drawing->It.take_back();
		Say(FString::Printf(TEXT("A track takes at least %d corners."), OwnTrack::kLeastCorners));
	}
	Drawing->Picked = INDEX_NONE;
}

void SDHTrackMap::Widen(const FGeometry& Geometry, int32 By)
{
	if (OnThings())
	{
		const int32 Thing = Grab == EGrab::Thing ? Drawing->PickedThing : Meant(Geometry);
		if (Thing < 0)
		{
			Say(TEXT("Point at whatever you want to turn."));
			return;
		}
		if (Grab == EGrab::Nothing)
		{
			Drawing->It.remember(TCHAR_TO_UTF8(*FString::Printf(TEXT("turn %d"), Thing)));
		}
		Drawing->PickedThing = Thing;
		Drawing->It.turn_prop(Thing, By > 0 ? TurnStep : -TurnStep);
		return;
	}
	const int32 Corner = Grab == EGrab::Corner ? Drawing->Picked : Meant(Geometry);
	if (Corner < 0)
	{
		Say(TEXT("Point at the corner whose bend it's about."));
		return;
	}
	if (Grab == EGrab::Nothing)
	{
		Drawing->It.remember(TCHAR_TO_UTF8(*FString::Printf(TEXT("radius %d"), Corner)));
	}
	Drawing->Picked = Corner;
	Drawing->It.widen_bend(Corner, By);
}

/** What's under the cursor stays there. */
void SDHTrackMap::ZoomBy(const FGeometry& Geometry, double Factor)
{
	const FVector2D At = ToScreen(Geometry, Drawing->CursorX, Drawing->CursorZ);
	Drawing->Zoom = FMath::Clamp(Scale(Geometry) * Factor, LeastZoom, MostZoom);
	const FVector2D Off = (At - Middle(Geometry)) / Drawing->Zoom;
	const double Most = OwnTrack::kPropReach;
	Drawing->MiddleX = FMath::Clamp(Drawing->CursorX - Off.X, -Most, Most);
	Drawing->MiddleZ = FMath::Clamp(Drawing->CursorZ - Off.Y, -Most, Most);
}

void SDHTrackMap::MoveCursor(const FGeometry& Geometry, double X, double Z)
{
	const double Most = OwnTrack::kPropReach;
	Drawing->CursorX = FMath::Clamp(X, -Most, Most);
	Drawing->CursorZ = FMath::Clamp(Z, -Most, Most);
	bPointer = false;
	// The map comes along at its edges.
	const FVector2D Half = (Middle(Geometry) - FVector2D(40.0, 40.0)) / Scale(Geometry);
	Drawing->MiddleX = FMath::Clamp(Drawing->MiddleX, Drawing->CursorX - Half.X, Drawing->CursorX + Half.X);
	Drawing->MiddleZ = FMath::Clamp(Drawing->MiddleZ, Drawing->CursorZ - Half.Y, Drawing->CursorZ + Half.Y);
	Drag(false);
}

void SDHTrackMap::Undo(bool bAgain)
{
	LetGo(true);
	if (!(bAgain ? Drawing->It.redo() : Drawing->It.undo()))
	{
		Say(bAgain ? TEXT("There's nothing to do again.") : TEXT("There's nothing more to undo."));
	}
	Drawing->Picked = Drawing->PickedThing = INDEX_NONE;
}

/** Close enough that it fills the map. */
void SDHTrackMap::Fit(const FGeometry& Geometry)
{
	FBox2D All(ForceInit);
	for (const MapPoint& Each : Drawing->It.look().line)
	{
		All += FVector2D(Each.x, Each.z);
	}
	for (const OwnTrack::Corner& Each : Drawing->It.track().corners)
	{
		All += FVector2D(Each.x, Each.z);
	}
	for (const OwnTrack::Prop& Each : Drawing->It.track().props)
	{
		All += FVector2D(Each.x, Each.z);
	}
	const FVector2D Size = All.GetSize() + FVector2D(60.0, 60.0), Room = Middle(Geometry) * 2.0;
	const double Zoom = FMath::Clamp(FMath::Min(Room.X / Size.X, Room.Y / Size.Y), LeastZoom, MostZoom);
	const bool bThere = FMath::IsNearlyEqual(Zoom, Drawing->Zoom, 1e-6);  // then all of the ground
	Drawing->Zoom = bThere ? 0.0 : Zoom;
	Drawing->MiddleX = bThere ? 0.0 : All.GetCenter().X;
	Drawing->MiddleZ = bThere ? 0.0 : All.GetCenter().Y;
}

void SDHTrackMap::NextCorner(const FGeometry& Geometry, int32 By)
{
	LetGo(true);
	if (OnThings())
	{
		const int32 All = int32(Drawing->It.track().props.size());
		if (All == 0)
		{
			Say(TEXT("There's nothing beside the road yet."));
			return;
		}
		int32& Which = Drawing->PickedThing;
		Which = Which < 0 ? (By > 0 ? 0 : All - 1) : ((Which + By) % All + All) % All;
		const OwnTrack::Prop& There = Drawing->It.track().props[Which];
		MoveCursor(Geometry, There.x, There.z);
		return;
	}
	const int32 Count = int32(Drawing->It.track().corners.size());
	Drawing->Picked = Drawing->Picked < 0 ? (By > 0 ? 0 : Count - 1) : ((Drawing->Picked + By) % Count + Count) % Count;
	const OwnTrack::Corner& To = Drawing->It.track().corners[Drawing->Picked];
	MoveCursor(Geometry, To.x, To.z);
}

// --- With what ----------------------------------------------------------------------

FReply SDHTrackMap::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bEditable || !Drawing)
	{
		return FReply::Unhandled();
	}
	const FReply Mine = FReply::Handled().CaptureMouse(AsShared()).SetUserFocus(AsShared(), EFocusCause::Mouse);
	LetGo(true);
	bPointer = true;
	LastMouse = FVector2D(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	if (LastMouse.Y > Geometry.GetLocalSize().Y - Foot())
	{
		return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
	}
	PointAt(Geometry, LastMouse);
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		Take(Geometry, true);
		return Mine;
	}
	if (Event.GetEffectingButton() == EKeys::RightMouseButton && (OnThings() ? ThingUnder(Geometry) : Under(Geometry)) >= 0)
	{
		RemoveHere(Geometry);
		return Mine;
	}
	Grab = EGrab::Map;
	return Mine;
}

FReply SDHTrackMap::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bEditable || !Drawing || Event.GetCursorDelta().IsNearlyZero())
	{
		return FReply::Unhandled();
	}
	const FVector2D Now = FVector2D(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	if (!HasMouseCapture() && Grab != EGrab::Nothing)
	{
		return FReply::Handled();  // it's the keys' or the gamepad's, and the mouse got nudged
	}
	bPointer = true;
	if (Grab == EGrab::Map)
	{
		const FVector2D By = (Now - LastMouse) / Scale(Geometry);
		const double Most = OwnTrack::kPropReach;
		Drawing->Zoom = Scale(Geometry);
		Drawing->MiddleX = FMath::Clamp(Drawing->MiddleX - By.X, -Most, Most);
		Drawing->MiddleZ = FMath::Clamp(Drawing->MiddleZ - By.Y, -Most, Most);
	}
	LastMouse = Now;
	PointAt(Geometry, Now);
	if (HasMouseCapture())
	{
		Drag(Event.IsControlDown());
	}
	return FReply::Handled();
}

FReply SDHTrackMap::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!HasMouseCapture())
	{
		return FReply::Unhandled();
	}
	LetGo(true);
	return FReply::Handled().ReleaseMouseCapture();
}

void SDHTrackMap::OnMouseCaptureLost(const FCaptureLostEvent& Event)
{
	if (Drawing)
	{
		LetGo(true);
	}
}

FReply SDHTrackMap::OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bEditable || !Drawing)
	{
		return FReply::Unhandled();
	}
	if (Event.IsShiftDown() || Grab == EGrab::Corner || Grab == EGrab::Thing)
	{
		Widen(Geometry, Event.GetWheelDelta() > 0.0f ? RadiusStep : -RadiusStep);
	}
	else
	{
		ZoomBy(Geometry, FMath::Pow(1.2, double(Event.GetWheelDelta())));
	}
	return FReply::Handled();
}

bool SDHTrackMap::Shortcut(const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (!bEditable || !Drawing || Event.IsAltDown())
	{
		return false;
	}
	if (Key == EKeys::F5 && !Event.IsRepeat())
	{
		LetGo(true);
		Try.ExecuteIfBound();
		return true;
	}
	if (!Event.IsControlDown())
	{
		return false;
	}
	if (Key == EKeys::S && !Event.IsRepeat())
	{
		LetGo(true);
		Keep.ExecuteIfBound();
	}
	else if (Key == EKeys::Z || Key == EKeys::Y)
	{
		Undo(Key == EKeys::Y || Event.IsShiftDown());
	}
	else
	{
		return false;
	}
	return true;
}

FReply SDHTrackMap::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (!bEditable || !Drawing || Event.IsAltDown())
	{
		return FReply::Unhandled();
	}
	DHControls::Used(Key);
	if (Shortcut(Event))
	{
		return FReply::Handled();
	}
	const auto Is = [&Key](std::initializer_list<FKey> Any) { return std::find(Any.begin(), Any.end(), Key) != Any.end(); };
	const int32 Aside = Is({EKeys::Right}) - Is({EKeys::Left}), Down = Is({EKeys::Down}) - Is({EKeys::Up});
	if (Aside != 0 || Down != 0)
	{
		const double By = Event.IsShiftDown() ? 1.0 : KeyStep;
		MoveCursor(Geometry, FMath::RoundToDouble(Drawing->CursorX) + Aside * By, FMath::RoundToDouble(Drawing->CursorZ) + Down * By);
	}
	else if (Is({EKeys::Q, EKeys::Gamepad_LeftShoulder}))
	{
		Widen(Geometry, -RadiusStep);
	}
	else if (Is({EKeys::E, EKeys::Gamepad_RightShoulder}))
	{
		Widen(Geometry, RadiusStep);
	}
	else if (Is({EKeys::Add, EKeys::Equals, EKeys::PageUp}))
	{
		ZoomBy(Geometry, 1.15);
	}
	else if (Is({EKeys::Subtract, EKeys::Hyphen, EKeys::PageDown}))
	{
		ZoomBy(Geometry, 1.0 / 1.15);
	}
	else if (Is({EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right}))
	{
		Undo(Key == EKeys::Gamepad_DPad_Right);
	}
	else if (Event.IsRepeat())
	{
	}
	else if (Is({EKeys::SpaceBar, EKeys::Enter, EKeys::Gamepad_FaceButton_Bottom}))
	{
		bPointer = false;
		if (Grab != EGrab::Nothing)
		{
			LetGo(true);
		}
		else
		{
			Take(Geometry, false);
			if (Grab == EGrab::Corner)
			{
				// Onto its middle, or it would jump.
				const OwnTrack::Corner& It = Drawing->It.track().corners[Drawing->Picked];
				Drawing->CursorX = It.x;
				Drawing->CursorZ = It.z;
			}
			else if (Grab == EGrab::Thing)
			{
				const OwnTrack::Prop& It = Drawing->It.track().props[Drawing->PickedThing];
				Drawing->CursorX = It.x;
				Drawing->CursorZ = It.z;
				Hold = FVector2D::ZeroVector;
			}
		}
	}
	else if (Is({EKeys::Delete, EKeys::BackSpace, EKeys::Gamepad_FaceButton_Top}))
	{
		RemoveHere(Geometry);
	}
	else if (Is({EKeys::T, EKeys::Gamepad_LeftThumbstick}))
	{
		SwitchTool(OnThings() ? INDEX_NONE : Drawing->LastThing);
	}
	else if (Is({EKeys::N, EKeys::Gamepad_RightThumbstick}))
	{
		const int32 All = int32(dh::port::PropIs::Count);
		SwitchTool(!OnThings() ? Drawing->LastThing : (Drawing->Tool + (Event.IsShiftDown() ? All - 1 : 1)) % All);
	}
	else if (Is({EKeys::L, EKeys::Gamepad_DPad_Up}) && OnThings())
	{
		Say(TEXT("The start line is part of the road: T goes over to it."));
	}
	else if (Is({EKeys::L, EKeys::Gamepad_DPad_Up}))
	{
		LetGo(true);
		Drawing->It.remember();
		Drawing->It.start_near(Drawing->CursorX, Drawing->CursorZ);
	}
	else if (Is({EKeys::F, EKeys::Gamepad_DPad_Down}))
	{
		Fit(Geometry);
	}
	else if (Is({EKeys::Tab}))
	{
		NextCorner(Geometry, Event.IsShiftDown() ? -1 : 1);
	}
	else if (Is({EKeys::Gamepad_FaceButton_Left}))
	{
		LetGo(true);
		Try.ExecuteIfBound();
	}
	else if (Is({EKeys::Gamepad_Special_Right}))
	{
		LetGo(true);
		Keep.ExecuteIfBound();
	}
	else if (Is({EKeys::Escape, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_Special_Left}))
	{
		if (Grab != EGrab::Nothing)
		{
			LetGo(false);  // back to where it was
		}
		else
		{
			Leave.ExecuteIfBound();
		}
	}
	else if (!Key.IsGamepadKey())
	{
		// Nothing for the menu either, or a letter would do something there.
		return Key.IsModifierKey() || Is({EKeys::F11}) ? FReply::Unhandled() : FReply::Handled();
	}
	return FReply::Handled();
}

FReply SDHTrackMap::OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Drawing && Grab == EGrab::Nothing && (Key == EKeys::Q || Key == EKeys::E || Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder))
	{
		Drawing->It.settle();
	}
	return FReply::Unhandled();
}

FReply SDHTrackMap::OnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event)
{
	const FKey Key = Event.GetKey();
	const TPair<FKey, double*> Sticks[] = {{EKeys::Gamepad_LeftX, &Left.X}, {EKeys::Gamepad_LeftY, &Left.Y}, {EKeys::Gamepad_RightX, &Right.X}, {EKeys::Gamepad_RightY, &Right.Y}, {EKeys::Gamepad_LeftTriggerAxis, &Away}, {EKeys::Gamepad_RightTriggerAxis, &In}};
	for (const TPair<FKey, double*>& Each : Sticks)
	{
		if (Key == Each.Key)
		{
			*Each.Value = Event.GetAnalogValue();
			return FReply::Handled();
		}
	}
	return FReply::Unhandled();
}

FReply SDHTrackMap::OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event)
{
	return FReply::Handled();
}

void SDHTrackMap::OnFocusLost(const FFocusEvent& Event)
{
	Left = Right = FVector2D::ZeroVector;
	In = Away = 0.0;
	if (Drawing && !HasMouseCapture())
	{
		LetGo(true);
	}
}

void SDHTrackMap::Tick(const FGeometry& Geometry, const double Now, const float DeltaSeconds)
{
	if (Drawing)
	{
		LookRound();
	}
	if (!bEditable || !Drawing || !HasAnyUserFocus())
	{
		return;
	}
	const double Step = FMath::Min(double(DeltaSeconds), 0.05);
	const double By = StickSpeed * Step / Scale(Geometry);
	const FVector2D Go(Curved(Left.X), -Curved(Left.Y)), Slide(Curved(Right.X), -Curved(Right.Y));
	if (!Go.IsNearlyZero())
	{
		MoveCursor(Geometry, Drawing->CursorX + Go.X * By, Drawing->CursorZ + Go.Y * By);
	}
	if (!Slide.IsNearlyZero())
	{
		const double Most = OwnTrack::kPropReach;
		Drawing->Zoom = Scale(Geometry);
		Drawing->MiddleX = FMath::Clamp(Drawing->MiddleX + Slide.X * By, -Most, Most);
		Drawing->MiddleZ = FMath::Clamp(Drawing->MiddleZ + Slide.Y * By, -Most, Most);
	}
	const double Pull = (In > 0.15 ? In : 0.0) - (Away > 0.15 ? Away : 0.0);
	if (Pull != 0.0)
	{
		bPointer = false;
		ZoomBy(Geometry, FMath::Pow(4.0, Pull * Step));
	}
}

// --- To look at ---------------------------------------------------------------------

TArray<FString> SDHTrackMap::Help() const
{
	if (!HasAnyUserFocus() && !bPointer)
	{
		return {TEXT("Choose \"Draw\" to change the map.")};
	}
	const auto Pad = [](const FKey& Key) { return DHControls::Name(Key); };
	if (DHControls::OnGamepad() && OnThings())
	{
		return {FString::Printf(TEXT("%s puts it down, or picks one up. %s takes it away, %s and %s turn it. Press the right stick for the next sort of thing, the left one for the road."), *Pad(EKeys::Gamepad_FaceButton_Bottom), *Pad(EKeys::Gamepad_FaceButton_Top), *Pad(EKeys::Gamepad_LeftShoulder), *Pad(EKeys::Gamepad_RightShoulder)),
			FString::Printf(TEXT("Right stick and triggers: the map. D-pad: undo, redo, fit. %s test drive, %s save, %s to the menu."), *Pad(EKeys::Gamepad_FaceButton_Left), DHControls::StartButton(), *Pad(EKeys::Gamepad_FaceButton_Right))};
	}
	if (OnThings())
	{
		return {TEXT("Click to put it down, drag to move one, right click takes it away. Q and E, or Shift and the wheel, turn it. N: the next sort of thing. T: the road."),
			TEXT("Wheel zooms, right drag moves the map, F fits it. Ctrl+Z undo, Ctrl+Y redo, Ctrl+S save, F5 test drive. Or arrows, Space, Tab, Delete.")};
	}
	if (DHControls::OnGamepad())
	{
		return {FString::Printf(TEXT("Left stick moves the cursor. %s picks up a corner, puts it down or adds one, %s takes it away, %s and %s make its bend tighter or wider."), *Pad(EKeys::Gamepad_FaceButton_Bottom), *Pad(EKeys::Gamepad_FaceButton_Top), *Pad(EKeys::Gamepad_LeftShoulder), *Pad(EKeys::Gamepad_RightShoulder)),
			FString::Printf(TEXT("Right stick and triggers: the map. Press the left stick for scenery. D-pad: undo, redo, start line here, fit. %s test drive, %s save, %s to the menu."), *Pad(EKeys::Gamepad_FaceButton_Left), DHControls::StartButton(), *Pad(EKeys::Gamepad_FaceButton_Right))};
	}
	return {TEXT("Drag corners and the start line. Click for a new corner, right click takes one away. Q and E, or Shift and the wheel: its bend. T: scenery."),
		TEXT("Wheel zooms, right drag moves the map, F fits it. Ctrl+Z undo, Ctrl+Y redo, Ctrl+S save, F5 test drive. Or arrows, Space, Tab, Delete, L.")};
}

int32 SDHTrackMap::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
	if (!Drawing)
	{
		return Layer;
	}
	const FVector2D Size = Geometry.GetLocalSize();
	const OwnTrack& Track = Drawing->It.track();
	const TrackLook& Seen = Drawing->It.look();
	const double Zoom = Scale(Geometry);
	const auto At = [&](double X, double Z) { return ToScreen(Geometry, X, Z); };
	const auto Box = [&](const FVector2D& From, const FVector2D& Wide, const FLinearColor& Color) {
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Wide), FSlateLayoutTransform(FVector2f(From))), White(), ESlateDrawEffect::None, Color);
	};
	const auto Lines = [&](const TArray<FVector2f>& Points, const FLinearColor& Color, float Thick) {
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thick);
	};
	const auto Text = [&](const FVector2D& From, const FString& What, const TCHAR* Face, float High, const FLinearColor& Color) {
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(From))), What, Font(Face, High), ESlateDrawEffect::None, Color);
	};

	// The ground, and as far as it goes.
	const FLinearColor Grounds[] = {{0.05f, 0.075f, 0.022f}, {0.19f, 0.105f, 0.055f}, {0.042f, 0.062f, 0.03f}};
	const FLinearColor Ground = Grounds[Track.scenery];
	Box(FVector2D::ZeroVector, Size, FLinearColor(Ground.R * 0.35f, Ground.G * 0.35f, Ground.B * 0.35f, 0.97f));
	const double Most = OwnTrack::kPropReach, Lines_ = OwnTrack::kReach;
	++Layer;
	Box(At(-Most, -Most), FVector2D(2.0 * Most, 2.0 * Most) * Zoom, Ground);
	++Layer;
	for (double Line = -Lines_; Line <= Lines_; Line += GridStep)
	{
		const FLinearColor Color(1.0f, 1.0f, 1.0f, Line == 0.0 ? 0.14f : 0.06f);
		Lines({FVector2f(At(Line, -Most)), FVector2f(At(Line, Most))}, Color, 1.0f);
		Lines({FVector2f(At(-Most, Line)), FVector2f(At(Most, Line))}, Color, 1.0f);
	}

	// The road, with its walls.
	TArray<FVector2D> Middle_;
	for (const MapPoint& Each : Seen.line)
	{
		if (Middle_.IsEmpty() || FMath::Square(Each.x - Middle_.Last().X) + FMath::Square(Each.z - Middle_.Last().Y) > 0.04)
		{
			Middle_.Add(FVector2D(Each.x, Each.z));
		}
	}
	const int32 Count = Middle_.Num();
	const bool bRoad = Count > 3;
	const auto Across = [&](int32 i) {
		const FVector2D Way = (Middle_[(i + 1) % Count] - Middle_[(i + Count - 1) % Count]).GetSafeNormal();
		return FVector2D(-Way.Y, Way.X);
	};
	const auto Ribbon = [&](double Wide, const FLinearColor& Color) {
		const FSlateRenderTransform& To = Geometry.GetAccumulatedRenderTransform();
		const FColor Painted = Color.ToFColorSRGB();
		TArray<FSlateVertex> Points;
		TArray<SlateIndex> Corners;
		for (int32 i = 0; i <= Count; ++i)
		{
			const FVector2D& Mid = Middle_[i % Count];
			const FVector2D Side = Across(i % Count) * Wide * 0.5;
			for (const double Hand : {-1.0, 1.0})
			{
				const FVector2D Point = At(Mid.X + Side.X * Hand, Mid.Y + Side.Y * Hand);
				Points.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(To, FVector2f(Point), FVector2f(0.5f, 0.5f), Painted));
			}
			if (i > 0)
			{
				const SlateIndex Last = SlateIndex(Points.Num() - 1);
				Corners.Append({SlateIndex(Last - 3), SlateIndex(Last - 2), SlateIndex(Last - 1), SlateIndex(Last - 1), SlateIndex(Last - 2), Last});
			}
		}
		FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White()), Points, Corners, nullptr, 0, 0);
	};
	++Layer;
	if (bRoad)
	{
		Ribbon(Track.width + 2.0, Seen.good() ? FLinearColor(0.5f, 0.5f, 0.48f) : FLinearColor(0.55f, 0.1f, 0.06f));
		++Layer;
		Ribbon(Track.width, FLinearColor(0.115f, 0.082f, 0.06f));
		++Layer;
		// Which way they go.
		const int32 Every = FMath::Max(1, FMath::RoundToInt(Count * 70.0 / FMath::Max(Seen.lap, 70.0)));
		for (int32 i = Every / 2; i < Count; i += Every)
		{
			const FVector2D Side = Across(i) * 3.0, Ahead = FVector2D(Side.Y, -Side.X) * (Seen.turned_round ? -1.0 : 1.0);
			const FVector2D& Mid = Middle_[i];
			Lines({FVector2f(At(Mid.X + Side.X - Ahead.X, Mid.Y + Side.Y - Ahead.Y)), FVector2f(At(Mid.X + Ahead.X, Mid.Y + Ahead.Y)), FVector2f(At(Mid.X - Side.X - Ahead.X, Mid.Y - Side.Y - Ahead.Y))},
				FLinearColor(1.0f, 1.0f, 1.0f, 0.25f), 2.0f);
		}
	}
	if (Seen.straight >= 0)
	{
		const FVector2D Way(Seen.ahead.x, Seen.ahead.z), Side(-Way.Y, Way.X), Line(Seen.line_at.x, Seen.line_at.z);
		const double Half = Track.width * 0.5;
		const bool bLit = Grab == EGrab::Start || (bEditable && Grab == EGrab::Nothing && Under(Geometry) < 0 && OverStart(Geometry));
		const auto Point = [&](const FVector2D& P) { return FVector2f(At(P.X, P.Y)); };
		Lines({Point(Line - Side * Half), Point(Line + Side * Half)}, bLit ? Amber : FLinearColor::White, float(FMath::Max(2.5 * Zoom, 4.0)));
		const FVector2D Tip = Line + Way * 22.0;
		Lines({Point(Line), Point(Tip)}, Amber, 3.0f);
		Lines({Point(Tip - Way * 6.0 + Side * 4.0), Point(Tip), Point(Tip - Way * 6.0 - Side * 4.0)}, Amber, 3.0f);
	}

	// What the fair puts there, and what the player has.
	++Layer;
	for (const FSpot& Each : Fair)
	{
		TArray<FVector2f> Round;
		FVector2D Mid = FVector2D::ZeroVector;
		for (int32 i = 0; i <= Each.Corners.Num(); ++i)
		{
			const FVector2D On = At(Each.Corners[i % Each.Corners.Num()].X, Each.Corners[i % Each.Corners.Num()].Y);
			Round.Add(FVector2f(On));
			Mid += i > 0 ? On / Each.Corners.Num() : FVector2D::ZeroVector;
		}
		Lines(Round, FLinearColor(1.0f, 1.0f, 1.0f, 0.3f), 1.0f);
		// Its name where there's room, or for whoever points at it.
		const double Wide = (Each.Corners[1] - Each.Corners[0]).GetAbs().ComponentMax((Each.Corners[2] - Each.Corners[1]).GetAbs()).X;
		const FVector2D From = Each.Corners[1] - Each.Corners[0], To = Each.Corners[3] - Each.Corners[0], Here = FVector2D(Drawing->CursorX, Drawing->CursorZ) - Each.Corners[0];
		const double Share = (Here | From) / From.SizeSquared(), Deep = (Here | To) / To.SizeSquared();
		if (Wide * Zoom > FCString::Strlen(Each.Name) * 7.0 * Small() || (bEditable && Share > 0.0 && Share < 1.0 && Deep > 0.0 && Deep < 1.0))
		{
			Text(Mid - FVector2D(FCString::Strlen(Each.Name) * 2.8, 8.0) * Small(), Each.Name, TEXT("Regular"), 9.0f, FLinearColor(1.0f, 1.0f, 1.0f, 0.45f));
		}
	}
	const int32 HereThing = !bEditable || !OnThings() ? INDEX_NONE : Grab == EGrab::Thing ? Drawing->PickedThing : Grab == EGrab::Nothing ? ThingUnder(Geometry) : INDEX_NONE;
	{
		TSet<int32> Bad;
		for (const TrackLook::Trouble& Each : Seen.troubles)
		{
			for (const int Thing : Each.things)
			{
				Bad.Add(Thing);
			}
		}
		// All in one piece: there may be hundreds.
		const FSlateRenderTransform& To = Geometry.GetAccumulatedRenderTransform();
		TArray<FSlateVertex> Points;
		TArray<SlateIndex> Corners;
		const auto Fan = [&](const FVector2D& Mid, double Half, double Long, double Turn, bool bRound, const FLinearColor& Color) {
			const FColor Painted = Color.ToFColorSRGB();
			const SlateIndex First = SlateIndex(Points.Num());
			const int32 Count_ = bRound ? 12 : 4;
			const FVector2D Side(FMath::Cos(Turn), FMath::Sin(Turn)), Down(-Side.Y, Side.X);
			for (int32 i = 0; i < Count_; ++i)
			{
				const double Angle = UE_DOUBLE_TWO_PI * (i + 0.5) / Count_, Out = bRound ? 1.0 : UE_DOUBLE_SQRT_2;
				const FVector2D Point = Mid + Side * (FMath::Cos(Angle) * Out * Half) + Down * (FMath::Sin(Angle) * Out * Long);
				Points.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(To, FVector2f(Point), FVector2f(0.5f, 0.5f), Painted));
			}
			for (int32 i = 2; i < Count_; ++i)
			{
				Corners.Append({First, SlateIndex(First + i - 1), SlateIndex(First + i)});
			}
		};
		const auto Put = [&](const OwnTrack::Prop& It, const FLinearColor& Color, const FLinearColor& Edge, double Rim) {
			const dh::port::PropKind& Kind = dh::port::props()[size_t(It.what)];
			const double Half = FMath::Max(Kind.wide * Zoom, LeastThing) * 0.5, Long = FMath::Max(Kind.deep * Zoom, LeastThing) * 0.5, Turn = FMath::DegreesToRadians(double(It.turn));
			const FVector2D Mid = At(It.x, It.z);
			Fan(Mid, Half + Rim, Long + Rim, Turn, Kind.round, Edge);
			Fan(Mid, Half, Long, Turn, Kind.round, Color);
			if (HasFront(It.what))
			{
				// A light stripe across its front.
				const FVector2D Front(FMath::Sin(Turn), -FMath::Cos(Turn));
				Fan(Mid + Front * (Long * 0.72), Half * 0.8, FMath::Max(Long * 0.14, 1.0), Turn, false, FLinearColor(0.95f, 0.95f, 0.85f, Color.A));
			}
		};
		const auto Which = [&](int32 i) {
			const OwnTrack::Prop& It = Track.props[i];
			const bool bHere = i == HereThing || (bEditable && OnThings() && i == Drawing->PickedThing);
			Put(It, Bad.Contains(i) ? FLinearColor(0.85f, 0.04f, 0.02f) : Colors[It.what], bHere ? Amber : Bad.Contains(i) ? FLinearColor(1.0f, 0.75f, 0.7f) : FLinearColor(0.01f, 0.01f, 0.01f), bHere ? 3.0 : 1.5);
		};
		for (int32 i = 0; i < int32(Track.props.size()); ++i)
		{
			Which(i);
		}
		if (bEditable && OnThings() && HereThing < 0 && Grab == EGrab::Nothing && (IsHovered() || (HasAnyUserFocus() && !bPointer)))
		{
			// What a click would do.
			const OwnTrack::Prop Ghost{Drawing->Tool, FMath::RoundToInt32(Drawing->CursorX), FMath::RoundToInt32(Drawing->CursorZ), Drawing->It.facing(Drawing->CursorX, Drawing->CursorZ)};
			const bool bRoom = Seen.line.empty() || dh::port::to_road(Seen, {double(Ghost.x), double(Ghost.z)}) >= Track.width * 0.5 + 0.75 + dh::port::props()[size_t(Ghost.what)].room;
			FLinearColor Color = bRoom ? Colors[Ghost.what] : FLinearColor(0.85f, 0.04f, 0.02f);
			Color.A = 0.55f;
			Put(Ghost, Color, FLinearColor(1.0f, 1.0f, 1.0f, 0.35f), 1.5);
		}
		++Layer;
		if (Corners.Num() > 0)
		{
			FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White()), Points, Corners, nullptr, 0, 0);
		}
		const int32 Told = HereThing >= 0 ? HereThing : bEditable && OnThings() ? Drawing->PickedThing : INDEX_NONE;
		if (Told >= 0 && Told < int32(Track.props.size()))
		{
			const OwnTrack::Prop& It = Track.props[Told];
			++Layer;
			Text(At(It.x, It.z) + FVector2D(FMath::Max(dh::port::props()[size_t(It.what)].radius() * Zoom, 6.0) + 8.0, -12.0), FDHDrawing::ToolName(It.what), TEXT("Bold"), 13.0f, Amber);
		}
	}

	++Layer;
	if (bEditable && OnThings())
	{
		// Which sort of thing, and which ones there are.
		const double High = 30.0 * Small();
		Box(FVector2D::ZeroVector, FVector2D(Size.X, High), FLinearColor(0.006f, 0.006f, 0.008f, 0.88f));
		++Layer;
		const FVector2D Of(30.0 * Small(), High * 0.5);
		FSlateDrawElement::MakeRotatedBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(14.0f, 14.0f), FSlateLayoutTransform(FVector2f(Of - FVector2D(7.0, 7.0)))), White(), ESlateDrawEffect::None, 0.0f, TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, Colors[Drawing->Tool]);
		Text(FVector2D(46.0 * Small(), 4.0 * Small()), TEXT("To put down: ") + FDHDrawing::ToolName(Drawing->Tool), TEXT("Bold"), 13.0f, Bright);
		const FString Next = DHControls::OnGamepad() ? TEXT("press the right stick for the next") : TEXT("N for the next");
		Text(FVector2D(280.0 * Small(), 6.0 * Small()), FString::Printf(TEXT("%d of %d, %s"), Drawing->Tool + 1, int32(dh::port::PropIs::Count), *Next), TEXT("Regular"), 11.0f, Dim);
	}
	if (bEditable && !OnThings())
	{
		TSet<int32> Bad;
		for (const TrackLook::Trouble& Each : Seen.troubles)
		{
			for (const int Corner : Each.corners)
			{
				Bad.Add(Corner);
			}
		}
		TArray<FVector2f> Round;
		for (const OwnTrack::Corner& Each : Track.corners)
		{
			Round.Add(FVector2f(At(Each.x, Each.z)));
		}
		if (Round.Num() > 1)
		{
			Round.Add(FVector2f(Round[0]));
			Lines(Round, FLinearColor(1.0f, 1.0f, 1.0f, 0.22f), 1.5f);
		}
		++Layer;
		const int32 Here = Grab == EGrab::Corner ? Drawing->Picked : Grab == EGrab::Nothing ? Under(Geometry) : INDEX_NONE;
		for (int32 i = 0; i < int32(Track.corners.size()); ++i)
		{
			const OwnTrack::Corner& Each = Track.corners[i];
			const FVector2D Mid = At(Each.x, Each.z);
			const bool bHere = i == Here, bPicked = i == Drawing->Picked;
			const double Half = bHere ? Handle * 1.15 : Handle * 0.9;
			Box(Mid - FVector2D(Half + 2.0, Half + 2.0), FVector2D(2.0, 2.0) * (Half + 2.0), bHere || bPicked ? Amber : FLinearColor(0.02f, 0.02f, 0.02f));
			++Layer;
			Box(Mid - FVector2D(Half, Half), FVector2D(2.0, 2.0) * Half, Bad.Contains(i) ? FLinearColor(0.75f, 0.06f, 0.03f) : bHere ? FLinearColor(0.5f, 0.24f, 0.02f) : FLinearColor(0.12f, 0.12f, 0.13f));
			++Layer;
			Text(Mid - FVector2D(i < 9 ? 5.5 : 10.0, 11.0), FString::FromInt(i + 1), TEXT("Bold"), 12.0f / Small(), FLinearColor::White);
			if (bHere || bPicked)
			{
				const double Radius = Seen.radii[i];
				const FString Bend = Radius <= 0.0 ? FString(TEXT("no bend")) : Radius < FMath::Max<double>(Each.radius, Seen.narrow) - 0.6 ? FString::Printf(TEXT("%.0f m, there's no room for %d"), Radius, Each.radius) : FString::Printf(TEXT("%.0f m"), Radius);
				Text(Mid + FVector2D(Half + 8.0, -12.0), Bend, TEXT("Bold"), 13.0f, Amber);
			}
			--Layer;
			--Layer;
		}
		Layer += 3;
		for (const TrackLook::Trouble& Each : Seen.troubles)
		{
			if (Each.somewhere)
			{
				TArray<FVector2f> Ring;
				for (int32 i = 0; i <= 32; ++i)
				{
					const double Angle = UE_DOUBLE_TWO_PI * i / 32;
					Ring.Add(FVector2f(At(Each.spot.x, Each.spot.z) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * FMath::Max(26.0 * Zoom, 24.0)));
				}
				Lines(Ring, Alarm, 4.0f);
			}
		}
	}
	if (bEditable)
	{
		if (HasAnyUserFocus() && !bPointer)
		{
			const FVector2D Mid = At(Drawing->CursorX, Drawing->CursorZ);
			const FLinearColor Color = Grab == EGrab::Nothing ? FLinearColor::White : Amber;
			Lines({FVector2f(Mid - FVector2D(26.0, 0.0)), FVector2f(Mid + FVector2D(26.0, 0.0))}, Color, 2.0f);
			Lines({FVector2f(Mid - FVector2D(0.0, 26.0)), FVector2f(Mid + FVector2D(0.0, 26.0))}, Color, 2.0f);
		}
	}

	// How it stands.
	++Layer;
	const double Top = Size.Y - Foot();
	Box(FVector2D(0.0, Top), FVector2D(Size.X, Foot()), FLinearColor(0.006f, 0.006f, 0.008f, 0.94f));
	++Layer;
	int32 Bends = 0;
	for (const double Radius : Seen.radii)
	{
		Bends += Radius > 0.0;
	}
	const int32 Things = int32(Track.props.size());
	const FString Beside = Things == 0 ? FString() : Things == 1 ? FString(TEXT(", 1 thing beside it")) : FString::Printf(TEXT(", %d things beside it"), Things);
	const double Down = 26.0 * Small();
	Text(FVector2D(24.0, Top + 12.0), FString::Printf(TEXT("A lap of %.0f m, %d bends, %d m wide%s"), Seen.lap, Bends, Track.width, *Beside), TEXT("Bold"), 15.0f, Bright);
	const bool bSaid = !Message.IsEmpty() && FPlatformTime::Seconds() - SaidAt < SayFor;
	const FString Rest = Seen.troubles.size() > 1 ? FString::Printf(TEXT("  (and %d more)"), int32(Seen.troubles.size()) - 1) : FString();
	Text(FVector2D(24.0, Top + 12.0 + Down), bSaid ? Message : Seen.good() ? FString(TEXT("It's good to race.")) : UTF8_TO_TCHAR(Seen.troubles[0].text.c_str()) + Rest, TEXT("Regular"), 14.0f,
		bSaid ? Amber : Seen.good() ? FLinearColor(0.35f, 0.75f, 0.2f) : FLinearColor(1.0f, 0.3f, 0.2f));
	if (bEditable)
	{
		const TArray<FString> Keys = Help();
		for (int32 i = 0; i < Keys.Num(); ++i)
		{
			Text(FVector2D(24.0, Top + 16.0 + Down * 2.0 + i * 21.0 * Small()), Keys[i], TEXT("Regular"), 11.0f, Dim);
		}
	}
	return Layer;
}
