// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "Input/Reply.h"
#include "Widgets/SLeafWidget.h"

#include "dh/port/own_track.hpp"

/** A track on the drawing board. It outlasts the levels: a test drive loads another. */
struct FDHDrawing
{
	explicit FDHDrawing(const dh::port::OwnTrack& Track, const FString& InKey = FString()) : It(Track), Key(InKey), Saved(It.track()) {}

	dh::port::TrackDrawing It;
	FString Key;  // of its file, or empty
	dh::port::OwnTrack Saved;
	bool Changed() const { return !(It.track() == Saved); }

	// What's to be seen of it.
	double MiddleX = 0.0, MiddleZ = 0.0;  // m
	double Zoom = 0.0;                    // pixels a metre, or 0 for all of it
	double CursorX = 0.0, CursorZ = 0.0;  // m
	int32 Picked = INDEX_NONE;

	// What a click puts down: something beside the road (dh::port::PropIs), or the road's corners if it's -1.
	int32 Tool = INDEX_NONE;
	int32 LastThing = 0;
	int32 PickedThing = INDEX_NONE;
	void Choose(int32 What);
	/** Its name in the menu. */
	static FString ToolName(int32 What);
};

/**
 * The map a track is drawn on, with the mouse, the keys or a gamepad. What can
 * be done to it is dh::port::TrackDrawing's business. The way it works follows
 * the track editor of Jim Smith's Demolition Hill (track_editor.gd, track_map.gd).
 */
class SDHTrackMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDHTrackMap) : _Editable(true) {}
		SLATE_ARGUMENT(TSharedPtr<FDHDrawing>, Drawing)
		SLATE_ARGUMENT(bool, Editable)
		SLATE_EVENT(FSimpleDelegate, OnTry)
		SLATE_EVENT(FSimpleDelegate, OnSave)
		SLATE_EVENT(FSimpleDelegate, OnLeave)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	/** Another one to look at. */
	void Put(const TSharedPtr<FDHDrawing>& New) { Drawing = New; }
	/** Undo, save and so on, which work from the menu too. */
	bool Shortcut(const FKeyEvent& Event);
	/** Tells the player, for a moment. */
	void Say(const FString& What);
	const FString& Said() const { return Message; }
	void Undo(bool bAgain);
	bool Holding() const { return Grab != EGrab::Nothing; }
	/** Where that is on the desktop. For tests. */
	FVector2D Spot(double X, double Z) const;

	virtual bool SupportsKeyboardFocus() const override { return bEditable; }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(400.0, 400.0); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event) override;
	virtual FReply OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event) override;
	virtual void OnFocusLost(const FFocusEvent& Event) override;
	virtual void Tick(const FGeometry& Geometry, const double Now, const float DeltaSeconds) override;

private:
	enum class EGrab : uint8 { Nothing, Corner, Start, Thing, Map };

	double Scale(const FGeometry& Geometry) const;
	FVector2D Middle(const FGeometry& Geometry) const;
	FVector2D ToScreen(const FGeometry& Geometry, double X, double Z) const;
	/** Puts the cursor there. */
	void PointAt(const FGeometry& Geometry, const FVector2D& Local);
	double Reach(const FGeometry& Geometry) const;
	/** The corner under the cursor, or -1. */
	int32 Under(const FGeometry& Geometry) const;
	/** The same for what's beside the road. */
	int32 ThingUnder(const FGeometry& Geometry) const;
	bool OverStart(const FGeometry& Geometry) const;
	bool OnThings() const { return Drawing && Drawing->Tool >= 0; }
	void SwitchTool(int32 To);
	/** What the fair puts there by itself, once nothing's being moved. */
	void LookRound();
	/** Under the cursor, or else the last one that was touched. */
	int32 Meant(const FGeometry& Geometry) const;

	void Take(const FGeometry& Geometry, bool bKeepHold);
	void Drag(bool bRound);
	void LetGo(bool bKeep);
	void RemoveHere(const FGeometry& Geometry);
	void Widen(const FGeometry& Geometry, int32 By);
	void ZoomBy(const FGeometry& Geometry, double Factor);
	void MoveCursor(const FGeometry& Geometry, double X, double Z);
	void Fit(const FGeometry& Geometry);
	void NextCorner(const FGeometry& Geometry, int32 By);
	TArray<FString> Help() const;

	TSharedPtr<FDHDrawing> Drawing;
	bool bEditable = true;
	FSimpleDelegate Try, Keep, Leave;
	EGrab Grab = EGrab::Nothing;
	dh::port::OwnTrack Before;  // what was grabbed
	FVector2D Hold = FVector2D::ZeroVector;  // m, from the cursor to the middle of it

	struct FSpot
	{
		TArray<FVector2D> Corners;  // m
		const TCHAR* Name;
	};
	TArray<FSpot> Fair;
	dh::port::OwnTrack FairOf;
	FVector2D LastMouse = FVector2D::ZeroVector;
	bool bPointer = true;  // the mouse was last, not the keys or the gamepad
	FVector2D Left = FVector2D::ZeroVector, Right = FVector2D::ZeroVector;  // the sticks
	double In = 0.0, Away = 0.0;  // the triggers
	FString Message;
	double SaidAt = -100.0;
};
