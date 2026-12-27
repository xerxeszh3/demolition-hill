// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHMenu.h"

#include "Brushes/SlateColorBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include "DHControls.h"
#include "DHSettings.h"

namespace
{
	const FLinearColor Amber(1.0f, 0.55f, 0.08f);
	const FLinearColor Bright(0.92f, 0.92f, 0.9f);
	const FLinearColor Dim(0.42f, 0.42f, 0.41f);
	constexpr float Wide = 640.0f;
	constexpr float ToTheLeft = 48.0f, ToTheRight = 40.0f;
	constexpr float LeastNote = 66.0f;  // three lines
	constexpr double SliderStep = 0.05;
	constexpr double Patience = 8.0;  // s for a key

	// To spell with a gamepad: rows of letters, and a row of things to do with them.
	const FStringView Keyboard = TEXTVIEW("1234567890QWERTYUIOPASDFGHJKL-ZXCVBNM.:'");
	constexpr int32 KeysAcross = 10;
	enum { Shift, Space, Delete, Done, Chores };
	const TCHAR* const ChoreNames[Chores] = {TEXT("Shift"), TEXT("Space"), TEXT("Delete"), TEXT("Done")};

	const FSlateBrush* White()
	{
		static const FSlateColorBrush Brush(FLinearColor::White);
		return &Brush;
	}
	/** What's small on a screen on the desk is too small on one in the hand. */
	float Small()
	{
		return UDHUserSettings::OnDeck() ? 1.2f : 1.0f;
	}
	FSlateFontInfo Font(const TCHAR* Face, float Size)
	{
		return FCoreStyle::GetDefaultFontStyle(Face, Size < 16.0f ? Size * Small() : Size);
	}
}

/** Draws one row and takes the mouse for it. */
class SDHMenuLine : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDHMenuLine) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, SDHMenu* InMenu, int32 InIndex)
	{
		Menu = InMenu;
		Index = InIndex;
		const FDHMenuRow& Row = Menu->Page.Rows[Index];
		const auto Lit = [this] { return Menu->Selected == Index; };
		TSharedRef<SHorizontalBox> Parts = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(5.0f)[SNew(SImage).Image(White()).ColorAndOpacity_Lambda([Lit] { return Lit() ? FSlateColor(Amber) : FSlateColor(FLinearColor::Transparent); })]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(18.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock).Text(FText::FromString(Row.Name)).Font(Font(TEXT("Bold"), Row.Step || Row.Level || Row.Type || Row.Catch ? 17.0f : 19.0f))
				.ColorAndOpacity_Lambda([Lit] { return FSlateColor(Lit() ? Amber : Bright); })
			];
		if (Row.Level)
		{
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[
				SAssignNew(Bar, SBox).WidthOverride(220.0f).HeightOverride(10.0f)
				[
					SNew(SOverlay)
					+ SOverlay::Slot()[SNew(SImage).Image(White()).ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.14f))]
					+ SOverlay::Slot().HAlign(HAlign_Left)
					[
						SNew(SBox).WidthOverride_Lambda([this] { return FOptionalSize(float(220.0 * Mine().Level())); })
						[
							SNew(SImage).Image(White()).ColorAndOpacity_Lambda([Lit] { return FSlateColor(Lit() ? Amber : Bright); })
						]
					]
				]
			];
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(64.0f).HAlign(HAlign_Right)
				[
					SNew(STextBlock).Font(Font(TEXT("Regular"), 15.0f)).ColorAndOpacity(FSlateColor(Bright))
					.Text_Lambda([this] { return FText::FromString(FString::Printf(TEXT("%.0f%%"), Mine().Level() * 100.0)); })
				]
			];
		}
		else if (Row.Type)
		{
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(330.0f).HeightOverride(32.0f)
				[
					SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.08f)).Padding(FMargin(10.0f, 0.0f)).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Font(Font(TEXT("Regular"), 17.0f)).ColorAndOpacity(FSlateColor(Bright))
						.Text_Lambda([this, Lit] { return FText::FromString(Mine().Value() + (Lit() && FMath::Frac(FPlatformTime::Seconds()) < 0.5 ? TEXT("|") : TEXT(""))); })
					]
				]
			];
		}
		else if (Row.Catch)
		{
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(330.0f).HAlign(HAlign_Right)
				[
					SNew(STextBlock).Font(Font(TEXT("Regular"), 16.0f))
					.ColorAndOpacity_Lambda([this, Lit] { return FSlateColor(Lit() && Menu->Listening() ? Amber : Bright); })
					.Text_Lambda([this, Lit] { return FText::FromString(Lit() && Menu->Listening() ? FString(TEXT("Press a key or button")) : Mine().Value()); })
				]
			];
		}
		else if (Row.Go && Row.Value)
		{
			if (Row.Bar)
			{
				constexpr float Long = 130.0f;
				Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(Long).HeightOverride(8.0f)
					[
						SNew(SOverlay)
						+ SOverlay::Slot()[SNew(SImage).Image(White()).ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, 0.14f))]
						+ SOverlay::Slot().HAlign(HAlign_Left)
						[
							SNew(SBox).WidthOverride_Lambda([this] { return FOptionalSize(float(Long * Mine().Bar())); })
							[
								SNew(SImage).Image(White()).ColorAndOpacity_Lambda([this] { return FSlateColor(FMath::Lerp(FLinearColor(0.8f, 0.09f, 0.03f), FLinearColor(0.32f, 0.6f, 0.12f), float(FMath::Clamp(Mine().Bar() * 1.3 - 0.15, 0.0, 1.0)))); })
							]
						]
					]
				];
			}
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).MinDesiredWidth(110.0f).HAlign(HAlign_Right)
				[
					SNew(STextBlock).Font(Font(TEXT("Regular"), 17.0f)).ColorAndOpacity(FSlateColor(Bright))
					.Text_Lambda([this] { return FText::FromString(Mine().Value()); })
				]
			];
		}
		else if (Row.Step)
		{
			const auto Arrow = [Lit](const TCHAR* Which) {
				return SNew(STextBlock).Text(FText::FromString(Which)).Font(Font(TEXT("Bold"), 17.0f))
					.ColorAndOpacity_Lambda([Lit] { return FSlateColor(Lit() ? Amber : FLinearColor::Transparent); });
			};
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)[Arrow(TEXT("<"))];
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(270.0f).HAlign(HAlign_Center)
				[
					SNew(STextBlock).Font(Font(TEXT("Regular"), 17.0f)).ColorAndOpacity(FSlateColor(Bright))
					.Text_Lambda([this] { return FText::FromString(Mine().Value()); })
				]
			];
			Parts->AddSlot().AutoWidth().VAlign(VAlign_Center)[Arrow(TEXT(">"))];
		}
		ChildSlot
		[
			SNew(SBox).HeightOverride(Menu->RowHeight())
			[
				SNew(SBorder).BorderImage(White()).Padding(FMargin(0.0f, 0.0f, 16.0f, 0.0f))
				.BorderBackgroundColor_Lambda([Lit] { return FSlateColor(Lit() ? FLinearColor(1.0f, 1.0f, 1.0f, 0.07f) : FLinearColor::Transparent); })
				[Parts]
			]
		];
	}

	virtual void OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		// Not when a page opens under a mouse that isn't being used.
		if (!Event.GetCursorDelta().IsNearlyZero())
		{
			Menu->Select(Index);
		}
	}
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		// Nor when it's the page that moved.
		if (!Event.GetCursorDelta().IsNearlyZero())
		{
			Menu->Select(Index);
		}
		if (HasMouseCapture())
		{
			Slide(Event);
		}
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return FReply::Unhandled();
		}
		if (Menu->Listening())
		{
			Menu->ListensTill = 0.0;
			return FReply::Handled();
		}
		Menu->Select(Index);
		if (Mine().Level)
		{
			Slide(Event);
			return FReply::Handled().CaptureMouse(AsShared()).SetUserFocus(StaticCastSharedRef<SWidget>(Menu->AsShared()));
		}
		if (Mine().Step)
		{
			// Left of the middle of what's chosen goes back, anywhere else goes on.
			const double At = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X;
			const double Middle = Geometry.GetLocalSize().X - 16.0 - 145.0;
			Menu->Step(Index, At > Middle - 160.0 && At < Middle ? -1 : 1);
		}
		else if (Mine().Type)
		{
			// A finger on the Deck's screen.
			Menu->Spell(DHControls::OnGamepad());
		}
		else
		{
			Menu->Activate(Index);  // this may be the end of us
		}
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
	}

private:
	const FDHMenuRow& Mine() const { return Menu->Page.Rows[Index]; }
	void Slide(const FPointerEvent& Event)
	{
		const FGeometry& Where = Bar->GetCachedGeometry();
		const double Share = Where.AbsoluteToLocal(Event.GetScreenSpacePosition()).X / FMath::Max(Where.GetLocalSize().X, 1.0);
		if (Share > -0.1 || HasMouseCapture())
		{
			Mine().SetLevel(FMath::Clamp(FMath::RoundToDouble(Share / SliderStep) * SliderStep, 0.0, 1.0));
		}
	}

	SDHMenu* Menu = nullptr;
	int32 Index = 0;
	TSharedPtr<SBox> Bar;
};

void SDHMenu::Construct(const FArguments& Args)
{
	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(Wide)
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.006f, 0.006f, 0.008f, 0.82f)).Padding(FMargin(ToTheLeft, 56.0f, ToTheRight, 36.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SAssignNew(Heading, STextBlock).Font(Font(TEXT("Black"), 52.0f)).ColorAndOpacity(FSlateColor(Amber))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(2.0f, 0.0f, 0.0f, 30.0f)
					[
						SAssignNew(Under, STextBlock).AutoWrapText(true).Font(Font(TEXT("Regular"), 15.0f)).ColorAndOpacity(FSlateColor(Bright))
					]
					+ SVerticalBox::Slot().FillHeight(1.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().FillHeight(1.0f)
						[
							SAssignNew(Reading, SScrollBox)
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(Lines, SVerticalBox)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 22.0f, 0.0f, 0.0f)
						[
							Letters()
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(2.0f, 18.0f, 0.0f, 0.0f)
					[
						SAssignNew(NoteRoom, SBox).HeightOverride(LeastNote).VAlign(VAlign_Bottom)
						[
							SAssignNew(Note, STextBlock).Font(Font(TEXT("Regular"), 13.0f)).ColorAndOpacity(FSlateColor(Dim)).WrapTextAt(Wide - ToTheLeft - ToTheRight - 4.0f)
						]
					]
				]
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f)
		[
			SAssignNew(Beside, SBox)
		]
	];
	Beside->SetVisibility(EVisibility::SelfHitTestInvisible);
}

void SDHMenu::Show(const FDHMenuPage& NewPage, int32 Row)
{
	Lines->ClearChildren();  // they look at the page
	bSpelling &= NewPage.Title == Page.Title && NewPage.Rows.IsValidIndex(Row) && NewPage.Rows[Row].Name == RowName();
	ListensTill = 0.0;
	if (NewPage.Title != Page.Title)
	{
		NoteHigh = LeastNote;
	}
	Page = NewPage;
	for (const FDHMenuRow& Each : Page.Rows)
	{
		Note->SetText(FText::FromString(Each.Note));
		for (const float Scale : {0.5f, 2.0f / 3.0f, 0.8f, 1.0f, 4.0f / 3.0f, 2.0f})  // lines break elsewhere in a smaller window
		{
			Note->SlatePrepass(Scale);
			NoteHigh = FMath::Max(NoteHigh, FMath::CeilToFloat(Note->GetDesiredSize().Y) + 2.0f);
		}
	}
	NoteRoom->SetHeightOverride(NoteHigh);
	Beside->SetContent(Page.Beside ? Page.Beside.ToSharedRef() : SNullWidget::NullWidget);
	Heading->SetText(FText::FromString(Page.Title));
	Under->SetText(FText::FromString(Page.Under));
	Reading->ClearChildren();
	Reading->SetVisibility(Page.Text.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	for (const FString& Line : Page.Text)
	{
		const bool bHeading = Line.StartsWith(TEXT("#"));
		Reading->AddSlot().Padding(0.0f, bHeading ? 14.0f : 1.0f, 14.0f, bHeading ? 3.0f : 1.0f)
		[
			SNew(STextBlock).Text(FText::FromString(bHeading ? Line.Mid(1) : Line)).AutoWrapText(true)
			.Font(Font(bHeading ? TEXT("Bold") : TEXT("Regular"), bHeading ? 16.0f : 13.0f))
			.ColorAndOpacity(FSlateColor(bHeading ? Bright : FLinearColor(0.62f, 0.62f, 0.6f)))
		];
	}
	Reading->ScrollToStart();
	for (int32 i = 0; i < Page.Rows.Num(); ++i)
	{
		Lines->AddSlot().AutoHeight()[SNew(SDHMenuLine, this, i)];
	}
	Selected = FMath::Clamp(Row, 0, FMath::Max(Page.Rows.Num() - 1, 0));
	Select(Selected);
}

FVector2D SDHMenu::Spot(int32 Row, double Share) const
{
	const FGeometry& Where = Lines->GetChildren()->GetChildAt(Row)->GetCachedGeometry();
	return FVector2D(Where.LocalToAbsolute(Where.GetLocalSize() * FVector2f(float(Share), 0.5f)));
}

float SDHMenu::RowHeight() const
{
	float Reads = (Page.Text.IsEmpty() ? 0.0f : 6.0f) + NoteHigh - LeastNote;
	for (const FString& Each : Page.Text)
	{
		Reads += Each.StartsWith(TEXT("#")) ? 42.0f : 22.0f * Small();
	}
	return FMath::Clamp((756.0f - Reads) / FMath::Max(Page.Rows.Num(), 1), 33.0f, 44.0f);
}

void SDHMenu::Wait(const FString& Message)
{
	FDHMenuPage Only;
	Only.Title = Page.Title;
	Only.Under = Message;
	Show(Only);
	Note->SetText(FText::GetEmpty());
}

void SDHMenu::Select(int32 Row)
{
	if (Listening())
	{
		return;  // the mouse got nudged
	}
	bSpelling &= Row == Selected;
	Selected = Row;
	if (Page.Rows.IsValidIndex(Row))
	{
		Note->SetText(FText::FromString(bSpelling ? FString::Printf(TEXT("%s types it, %s takes the last one away, %s is a space, %s when you're done."), *DHControls::Name(EKeys::Gamepad_FaceButton_Bottom), *DHControls::Name(EKeys::Gamepad_FaceButton_Left), *DHControls::Name(EKeys::Gamepad_FaceButton_Top), *DHControls::Name(EKeys::Gamepad_FaceButton_Right)) : Page.Rows[Row].Note));
		if (Page.Rows[Row].Look)
		{
			const TFunction<void()> Look = Page.Rows[Row].Look;
			Look();
		}
	}
}

void SDHMenu::Step(int32 Row, int32 By)
{
	if (!Page.Rows.IsValidIndex(Row))
	{
		return;
	}
	const FDHMenuRow It = Page.Rows[Row];  // a copy: it may put another page in place of this one
	if (It.Level)
	{
		It.SetLevel(FMath::Clamp(FMath::RoundToDouble(It.Level() / SliderStep + By) * SliderStep, 0.0, 1.0));
	}
	else if (It.Step)
	{
		It.Step(By);
	}
}

void SDHMenu::Activate(int32 Row)
{
	if (!Page.Rows.IsValidIndex(Row))
	{
		return;
	}
	if (Page.Rows[Row].Go)
	{
		const TFunction<void()> Go = Page.Rows[Row].Go;  // it may put another page in place of this one
		Go();
	}
	else if (Page.Rows[Row].Catch)
	{
		ListensTill = FPlatformTime::Seconds() + Patience;
	}
	else if (Page.Rows[Row].Step)
	{
		Step(Row, 1);
	}
}

void SDHMenu::Spell(bool bOn)
{
	bSpelling = bOn;
	Capitals();
	Select(Selected);
}

void SDHMenu::Capitals()
{
	const FDHMenuRow& It = Page.Rows[Selected];
	bCapital = It.bCode || It.Value().IsEmpty() || It.Value().EndsWith(TEXT(" "));
}

void SDHMenu::Press(int32 Which)
{
	const FDHMenuRow It = Page.Rows[Selected];
	const int32 Chore = Which - Keyboard.Len();
	if (Chore == Done)
	{
		Spell(false);
		return;
	}
	if (Chore == Shift)
	{
		bCapital = !bCapital;
		return;
	}
	const TCHAR Letter = Chore == Space ? TEXT(' ') : Chore < 0 ? Keyboard[Which] : TEXT('\0');
	It.Type(Chore == Delete ? It.Value().LeftChop(1) : It.Value() + (bCapital ? Letter : FChar::ToLower(Letter)));
	Capitals();
}

/** Whether it was one of the gamepad's; anything else goes on as it would without the letters. */
bool SDHMenu::SpellKey(const FKey& Key)
{
	const int32 Last = Keyboard.Len();
	const auto Is = [&Key](std::initializer_list<FKey> Any) { return std::find(Any.begin(), Any.end(), Key) != Any.end(); };
	const int32 Aside = Is({EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right}) - Is({EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left});
	const int32 Down = Is({EKeys::Gamepad_DPad_Down, EKeys::Gamepad_LeftStick_Down}) - Is({EKeys::Gamepad_DPad_Up, EKeys::Gamepad_LeftStick_Up});
	const bool bBelow = Cell >= Last;
	if (Aside != 0)
	{
		const int32 Row = bBelow ? Last : Cell / KeysAcross * KeysAcross;
		const int32 Count = bBelow ? Chores : KeysAcross;
		Cell = Row + (Cell - Row + Aside + Count) % Count;
	}
	else if (Down != 0)
	{
		const int32 Rows = Last / KeysAcross;
		const int32 Column = bBelow ? ((Cell - Last) * 2 + 1) * KeysAcross / (Chores * 2) : Cell % KeysAcross;
		const int32 Row = ((bBelow ? Rows : Cell / KeysAcross) + Down + Rows + 1) % (Rows + 1);
		Cell = Row == Rows ? Last + Column * Chores / KeysAcross : Row * KeysAcross + Column;
	}
	else if (Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		Press(Cell);
	}
	else if (Key == EKeys::Gamepad_FaceButton_Left)
	{
		Press(Last + Delete);
	}
	else if (Key == EKeys::Gamepad_FaceButton_Top)
	{
		Press(Last + Space);
	}
	else if (Is({EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_Special_Right}))
	{
		Spell(false);
	}
	return Key.IsGamepadKey();
}

TSharedRef<SWidget> SDHMenu::Letters()
{
	TSharedRef<SVerticalBox> All = SNew(SVerticalBox).Visibility_Lambda([this] { return bSpelling ? EVisibility::Visible : EVisibility::Collapsed; });
	for (int32 First = 0; First <= Keyboard.Len(); First += KeysAcross)
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (int32 i = First; i < (First < Keyboard.Len() ? First + KeysAcross : First + Chores); ++i)
		{
			Row->AddSlot().FillWidth(1.0f).Padding(2.0f)
			[
				SNew(SBorder).BorderImage(White()).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(0.0f, 9.0f))
				.BorderBackgroundColor_Lambda([this, i] { return FSlateColor(Cell == i ? Amber : FLinearColor(1.0f, 1.0f, 1.0f, 0.08f)); })
				.OnMouseButtonDown_Lambda([this, i](const FGeometry&, const FPointerEvent&) {
					Cell = i;
					Press(i);
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Font(Font(TEXT("Bold"), 17.0f)).ColorAndOpacity_Lambda([this, i] { return FSlateColor(Cell == i ? FLinearColor::Black : Bright); })
					.Text_Lambda([this, i] {
						const int32 Chore = i - Keyboard.Len();
						return FText::FromString(Chore >= 0 ? FString(ChoreNames[Chore]) : FString::Chr(bCapital ? Keyboard[i] : FChar::ToLower(Keyboard[i])));
					})
				]
			];
		}
		All->AddSlot().AutoHeight()[Row];
	}
	return All;
}

void SDHMenu::Read(float By)
{
	Reading->SetScrollOffset(FMath::Clamp(Reading->GetScrollOffset() + By, 0.0f, Reading->GetScrollOffsetOfEnd()));
}

FReply SDHMenu::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	const auto Is = [&Key](std::initializer_list<FKey> Any) { return std::find(Any.begin(), Any.end(), Key) != Any.end(); };
	const int32 Count = Page.Rows.Num();
	DHControls::Used(Key);
	if (Listening())
	{
		if (Event.IsRepeat())
		{
			return FReply::Handled();  // still the one that chose the row
		}
		const TFunction<bool(const FKey&)> Catch = Page.Rows[Selected].Catch;  // it may put another page in place of this one
		if (Is({EKeys::Escape, EKeys::Gamepad_Special_Left, EKeys::Gamepad_Special_Right}) || Catch(Key))
		{
			ListensTill = 0.0;
		}
		return FReply::Handled();
	}
	if (Spelling() && SpellKey(Key))
	{
		return FReply::Handled();
	}
	if (Page.Shortcut)
	{
		const TFunction<bool(const FKeyEvent&)> Shortcut = Page.Shortcut;  // it may put another page in place of this one
		if (Shortcut(Event))
		{
			return FReply::Handled();
		}
	}
	if (Page.Rows.IsValidIndex(Selected) && Page.Rows[Selected].Type)
	{
		if (Key == EKeys::Gamepad_FaceButton_Bottom)
		{
			Spell(true);
			return FReply::Handled();
		}
		const FDHMenuRow It = Page.Rows[Selected];
		const bool bPaste = Event.IsControlDown() && Key == EKeys::V;
		if (bPaste)
		{
			FString Text;
			FPlatformApplicationMisc::ClipboardPaste(Text);
			It.Type((It.bCode ? FString() : It.Value()) + Text.TrimStartAndEnd());
		}
		else if (Key == EKeys::BackSpace)
		{
			It.Type(It.Value().LeftChop(1));
		}
		if (bPaste || Key == EKeys::BackSpace)
		{
			return FReply::Handled();
		}
		if (!Is({EKeys::Up, EKeys::Down, EKeys::Enter, EKeys::Escape}) && !Key.IsGamepadKey())
		{
			return FReply::Unhandled();  // it comes again, as a letter
		}
	}
	const bool bDown = Is({EKeys::Down, EKeys::S, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_LeftStick_Down});
	const bool bUp = Is({EKeys::Up, EKeys::W, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_LeftStick_Up});
	const bool bNext = Is({EKeys::Right, EKeys::D, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Right});
	const bool bLast = Is({EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Left, EKeys::Gamepad_LeftStick_Left});
	if (bDown || bUp)
	{
		if (Count > 1)
		{
			Select((Selected + (bDown ? 1 : Count - 1)) % Count);
		}
		else
		{
			Read(bDown ? 60.0f : -60.0f);
		}
	}
	else if (Is({EKeys::PageDown, EKeys::PageUp}))
	{
		Read(Key == EKeys::PageDown ? 400.0f : -400.0f);
	}
	else if (bNext || bLast)
	{
		Step(Selected, bNext ? 1 : -1);
	}
	else if (Event.IsRepeat())
	{
	}
	else if (Is({EKeys::Enter, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom}))
	{
		Activate(Selected);
	}
	else if (Is({EKeys::Escape, EKeys::BackSpace, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_Special_Right}))
	{
		if (Page.Back)
		{
			const TFunction<void()> Back = Page.Back;
			Back();
		}
	}
	else
	{
		return FReply::Unhandled();
	}
	return FReply::Handled();
}

FReply SDHMenu::OnKeyChar(const FGeometry& Geometry, const FCharacterEvent& Event)
{
	const TCHAR Letter = Event.GetCharacter();
	if (!Page.Rows.IsValidIndex(Selected) || !Page.Rows[Selected].Type || Letter < 32 || Letter == 127)
	{
		return FReply::Unhandled();
	}
	const FDHMenuRow It = Page.Rows[Selected];
	It.Type(It.Value() + Letter);
	return FReply::Handled();
}

FReply SDHMenu::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return FReply::Handled().SetUserFocus(AsShared());
}

FReply SDHMenu::OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Read(Event.GetWheelDelta() * -60.0f);
	return FReply::Handled();
}

/** The keys are ours for as long as it's up, whatever was clicked. */
void SDHMenu::Tick(const FGeometry& Geometry, const double Now, const float DeltaSeconds)
{
	SCompoundWidget::Tick(Geometry, Now, DeltaSeconds);
	if (Listening() && FPlatformTime::Seconds() > ListensTill)
	{
		ListensTill = 0.0;
	}
	if (!HasAnyUserFocus() && !HasFocusedDescendants())
	{
		FSlateApplication::Get().SetAllUserFocus(AsShared());
	}
}
