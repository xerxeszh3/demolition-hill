// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;
class STextBlock;
class SVerticalBox;

/** One line of a menu: something to do, something to choose, or something to turn up and down. */
struct FDHMenuRow
{
	FString Name;
	FString Note;               // shown while it's selected
	TFunction<FString()> Value;  // what's chosen now
	TFunction<void(int32)> Step;  // one to the left (-1) or right (+1)
	TFunction<double()> Level;    // 0..1, for a slider...
	TFunction<void(double)> SetLevel;
	bool bCode = false;  // it's all capitals, and what's pasted takes the place of what's there
	TFunction<void(const FString&)> Type;  // or a row to type in; Value says what's there
	TFunction<bool(const FKey&)> Catch;  // or a row that waits for a key once it's chosen; false if that one won't do
	TFunction<void()> Go;         // Value goes with this as well
	TFunction<double()> Bar;      // 0..1, how much is left of whatever Go would mend
	TFunction<void()> Look;       // each time it's selected
};

struct FDHMenuPage
{
	FString Title;
	FString Under;  // small, below the title
	TArray<FDHMenuRow> Rows;
	TArray<FString> Text;  // to read, above the rows; a line that starts with # is a heading
	TFunction<void()> Back;
	TSharedPtr<SWidget> Beside;  // fills the rest of the screen
	TFunction<bool(const FKeyEvent&)> Shortcut;  // whether it was one
};

/**
 * Shows one page at a time down the left of the screen. Works by keyboard,
 * gamepad and mouse alike. What the rows do is up to ADHGameMode.
 */
class SBox;

class SDHMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDHMenu) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	void Show(const FDHMenuPage& NewPage, int32 Row = 0);
	/** Only this, until the next page. */
	void Wait(const FString& Message);
	int32 Row() const { return Selected; }
	int32 Rows() const { return Page.Rows.Num(); }
	/** A long page has lower ones, to leave room for the note and for what's to be read. */
	float RowHeight() const;
	FString RowName() const { return Page.Rows.IsValidIndex(Selected) ? Page.Rows[Selected].Name : FString(); }
	/** Waiting for the key a row is to have. */
	bool Listening() const { return ListensTill > 0.0; }
	/** Letters to choose from are up, for whoever has no keys. */
	bool Spelling() const { return bSpelling; }
	const FString& Title() const { return Page.Title; }
	/** Somewhere on a row, on the desktop: 0 is its left end, 1 its right. For tests. */
	FVector2D Spot(int32 Row, double Share) const;

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyChar(const FGeometry& Geometry, const FCharacterEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void Tick(const FGeometry& Geometry, const double Now, const float DeltaSeconds) override;

private:
	friend class SDHMenuLine;
	void Select(int32 Row);
	void Step(int32 Row, int32 By);
	void Activate(int32 Row);
	void Read(float By);
	void Spell(bool bOn);
	/** One of the letters, or what's below them. */
	void Press(int32 Cell);
	bool SpellKey(const FKey& Key);
	/** Capitals at the start of a word. */
	void Capitals();
	TSharedRef<SWidget> Letters();

	FDHMenuPage Page;
	int32 Selected = 0;
	double ListensTill = 0.0;  // s
	bool bSpelling = false;
	bool bCapital = true;
	int32 Cell = 0;
	TSharedPtr<SVerticalBox> Lines;
	TSharedPtr<SBox> Beside;
	TSharedPtr<SScrollBox> Reading;
	TSharedPtr<STextBlock> Heading;
	TSharedPtr<STextBlock> Under;
	TSharedPtr<STextBlock> Note;
	/** Room for the longest note on the page: if it changed with the row, the rows would move away from the mouse. */
	TSharedPtr<SBox> NoteRoom;
	float NoteHigh = 0.0f;
};
