// Copyright Nexora project.
#include "UI/NexoraFrontEnd.h"

#include "Activities/NexoraActivity.h"
#include "Brushes/SlateColorBrush.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "NexoraLog.h"
#include "Settings/NexoraGraphicsSubsystem.h"
#include "Settings/NexoraUserSettings.h"
#include "Styling/CoreStyle.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "UI/NexoraPoseHud.h"
#include "Voice/NexoraVoiceSubsystem.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexoraFrontEnd"

namespace NexoraUi
{
	const FLinearColor Accent(0.f, 0.75f, 1.f);
	const FLinearColor Warm(1.f, 0.55f, 0.1f);
	const FLinearColor Good(0.3f, 1.f, 0.45f);
	const FLinearColor Text(0.93f, 0.95f, 0.97f);
	const FLinearColor Dim(0.62f, 0.66f, 0.72f);

	const FSlateBrush* Panel()
	{
		static FSlateRoundedBoxBrush B(FLinearColor(0.012f, 0.016f, 0.028f, 0.90f), 10.f, FLinearColor(0.f, 0.75f, 1.f, 0.35f), 1.5f);
		return &B;
	}
	const FSlateBrush* Row()
	{
		static FSlateRoundedBoxBrush B(FLinearColor(0.05f, 0.06f, 0.09f, 0.85f), 6.f);
		return &B;
	}
	const FSlateBrush* RowFocused()
	{
		static FSlateRoundedBoxBrush B(FLinearColor(0.f, 0.32f, 0.45f, 0.95f), 6.f, FLinearColor(0.f, 0.75f, 1.f, 1.f), 2.f);
		return &B;
	}
	const FSlateBrush* Dimmer()
	{
		static FSlateColorBrush B(FLinearColor(0.f, 0.f, 0.f, 0.55f));
		return &B;
	}
	FSlateFontInfo Font(const char* Style, int32 Size) { return FCoreStyle::GetDefaultFontStyle(Style, Size); }

	bool IsAccept(const FKey& K) { return K == EKeys::Enter || K == EKeys::SpaceBar || K == EKeys::Gamepad_FaceButton_Bottom; }
	bool IsBack(const FKey& K) { return K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right || K == EKeys::BackSpace; }
	bool IsLeft(const FKey& K) { return K == EKeys::Left || K == EKeys::Gamepad_DPad_Left || K == EKeys::Gamepad_LeftStick_Left || K == EKeys::A; }
	bool IsRight(const FKey& K) { return K == EKeys::Right || K == EKeys::Gamepad_DPad_Right || K == EKeys::Gamepad_LeftStick_Right || K == EKeys::D; }
}

/** The player's live stick figure (Pose Stream), for the calibration screen. */
class SNexoraFigure : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SNexoraFigure) {}
		SLATE_ARGUMENT(UPlayerTrackingSubsystem*, Tracking)
	SLATE_END_ARGS()

	void Construct(const FArguments& A)
	{
		Tracking = A._Tracking;
		SetCanTick(false);
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([this](double, float)
		{
			Invalidate(EInvalidateWidgetReason::Paint);
			return EActiveTimerReturnType::Continue;
		}));
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(300.f, 170.f); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FVector2D Size(G.GetLocalSize());
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), NexoraUi::Row(), ESlateDrawEffect::None, NexoraUi::Row()->GetTint(Style));
		const UPlayerTrackingSubsystem* T = Tracking.Get();
		const FNexoraPlayerPose* P = T ? T->GetFreshPose(1.0) : nullptr;
		if (P && P->HasPerson() && P->Figure.Num() == NexoraPose::FigurePoints)
		{
			// The picture is 4:3; keep its shape.
			const double W = FMath::Min(Size.X, Size.Y * 4.0 / 3.0);
			const double X0 = (Size.X - W) * 0.5;
			auto At = [&](int32 I) { return FVector2f(FVector2D(X0 + FMath::Clamp(P->Figure[I].X, 0.0, 1.0) * W, FMath::Clamp(P->Figure[I].Y, 0.0, 1.0) * Size.Y)); };
			auto Bone = [&](int32 A, int32 B, const FLinearColor& C, float Thick)
			{
				if (FMath::Min(P->Figure[A].Z, P->Figure[B].Z) < 0.3) return;
				FSlateDrawElement::MakeLines(Out, Layer + 1, G.ToPaintGeometry(), TArray<FVector2f>{ At(A), At(B) }, ESlateDrawEffect::None, C, true, Thick);
			};
			const FLinearColor Body(0.8f, 0.85f, 0.9f), LeftC(0.2f, 0.75f, 1.f), RightC(1.f, 0.5f, 0.2f);
			Bone(0, 1, Body, 1.5f); Bone(0, 2, Body, 1.5f); Bone(1, 2, Body, 3.f); Bone(1, 7, Body, 2.f); Bone(2, 8, Body, 2.f); Bone(7, 8, Body, 2.f);
			Bone(1, 3, LeftC, 5.f); Bone(3, 5, LeftC, 5.f); Bone(2, 4, RightC, 5.f); Bone(4, 6, RightC, 5.f);
		}
		return Layer + 2;
	}

private:
	TWeakObjectPtr<UPlayerTrackingSubsystem> Tracking;
};

/** A focusable menu entry: a button, or an option row (Left/Right change the value). */
class SNexoraItem : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNexoraItem) : _Accent(NexoraUi::Accent) {}
		SLATE_ARGUMENT(FText, Label)
		SLATE_ARGUMENT(FText, Detail)
		SLATE_ATTRIBUTE(FText, Value)
		SLATE_ARGUMENT(FLinearColor, Accent)
		SLATE_ARGUMENT(TFunction<void()>, OnActivate)
		SLATE_ARGUMENT(TFunction<void(int32)>, OnStep)
		SLATE_ARGUMENT(TFunction<void()>, OnFocus)
	SLATE_END_ARGS()

	void Construct(const FArguments& A)
	{
		OnActivate = A._OnActivate;
		OnStep = A._OnStep;
		OnFocus = A._OnFocus;
		const bool bOption = A._Value.IsSet() || A._Value.IsBound();
		TSharedRef<SVerticalBox> Labels = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(A._Label).Font(NexoraUi::Font("Bold", 17)).ColorAndOpacity(NexoraUi::Text)
			];
		if (!A._Detail.IsEmpty())
		{
			Labels->AddSlot().AutoHeight().Padding(0.f, 3.f, 0.f, 0.f)
			[
				SNew(STextBlock).Text(A._Detail).Font(NexoraUi::Font("Regular", 12)).ColorAndOpacity(NexoraUi::Dim).AutoWrapText(true)
			];
		}
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[Labels];
		if (bOption)
		{
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("<"))).Font(NexoraUi::Font("Bold", 16)).ColorAndOpacity(A._Accent)
			];
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f)
			[
				SNew(SBox).MinDesiredWidth(150.f).HAlign(HAlign_Center)
				[
					SNew(STextBlock).Text(A._Value).Font(NexoraUi::Font("Bold", 16)).ColorAndOpacity(NexoraUi::Text)
				]
			];
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT(">"))).Font(NexoraUi::Font("Bold", 16)).ColorAndOpacity(A._Accent)
			];
		}
		ChildSlot
		[
			SNew(SBorder)
			.BorderImage_Lambda([this]() { return HasKeyboardFocus() || IsHovered() ? NexoraUi::RowFocused() : NexoraUi::Row(); })
			.Padding(FMargin(18.f, 11.f))
			[
				Row
			]
		];
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
	{
		const FKey K = Event.GetKey();
		if (NexoraUi::IsAccept(K))
		{
			if (OnActivate) OnActivate(); else if (OnStep) OnStep(+1);
			return FReply::Handled();
		}
		if (OnStep && NexoraUi::IsLeft(K)) { OnStep(-1); return FReply::Handled(); }
		if (OnStep && NexoraUi::IsRight(K)) { OnStep(+1); return FReply::Handled(); }
		return FReply::Unhandled();
	}

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (OnStep)
		{
			// Left third steps down, the rest steps up; right click steps down.
			const float X = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X / FMath::Max(1.f, Geometry.GetLocalSize().X);
			OnStep(Event.GetEffectingButton() == EKeys::RightMouseButton || X < 0.33f ? -1 : +1);
		}
		else if (OnActivate)
		{
			OnActivate();
		}
		return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse);
	}

	virtual void OnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		SCompoundWidget::OnMouseEnter(Geometry, Event);
		FSlateApplication::Get().SetUserFocus(Event.GetUserIndex(), SharedThis(this), EFocusCause::Mouse);
	}

	virtual FReply OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event) override
	{
		if (OnFocus) OnFocus();
		return FReply::Handled();
	}

private:
	TFunction<void()> OnActivate;
	TFunction<void(int32)> OnStep;
	TFunction<void()> OnFocus;
};

/** Screen root: Esc / gamepad B go back. */
class SNexoraScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNexoraScreen) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ARGUMENT(TFunction<void()>, OnBack)
	SLATE_END_ARGS()

	void Construct(const FArguments& A)
	{
		OnBack = A._OnBack;
		ChildSlot[A._Content.Widget];
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
	{
		if (NexoraUi::IsBack(Event.GetKey()) && OnBack)
		{
			OnBack();
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

private:
	TFunction<void()> OnBack;
};

// ---------------------------------------------------------------- subsystem

void UNexoraFrontEndSubsystem::Deinitialize()
{
	CloseChat();
	Stack.Reset();
	if (Root.IsValid() && bRootAdded && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Root.ToSharedRef());
	}
	Root.Reset();
	bRootAdded = false;
	if (UPlayerTrackingSubsystem* T = GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>())
	{
		T->OnTrackingEvent.Remove(TrackingHandle);
	}
	Super::Deinitialize();
}

void UNexoraFrontEndSubsystem::SetUiInput(bool bUi, TSharedPtr<SWidget> Focus)
{
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (!PC)
	{
		return;
	}
	if (bUi)
	{
		FInputModeUIOnly Mode;
		if (Focus.IsValid())
		{
			Mode.SetWidgetToFocus(Focus);
		}
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
		PC->SetShowMouseCursor(true);
		if (Focus.IsValid() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocus(Focus, EFocusCause::SetDirectly);
		}
	}
	else
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
	}
}

void UNexoraFrontEndSubsystem::Push(FScreen&& Screen)
{
	Stack.Add(MoveTemp(Screen));
	Show();
}

void UNexoraFrontEndSubsystem::Show()
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	if (!Root.IsValid())
	{
		Root = SNew(SOverlay);
	}
	if (!bRootAdded)
	{
		GEngine->GameViewport->AddViewportWidgetContent(Root.ToSharedRef(), 20);
		bRootAdded = true;
	}
	Root->ClearChildren();
	if (Stack.Num() == 0)
	{
		SetUiInput(false, nullptr);
		OnScreenChanged.Broadcast();
		return;
	}
	FirstFocus.Reset();
	FocusedHint = FText::GetEmpty();
	const FScreen& Top = Stack.Last();
	TSharedRef<SWidget> Content = Top.Build();
	TSharedRef<SNexoraScreen> Screen = SNew(SNexoraScreen).OnBack([this]() { Back(); })[Content];
	Root->AddSlot()[Screen];
	SetUiInput(true, FirstFocus.IsValid() ? FirstFocus : TSharedPtr<SWidget>(Screen));
	UE_LOG(LogNexora, Log, TEXT("Menu: %s"), *Top.Name);
	OnScreenChanged.Broadcast();
}

void UNexoraFrontEndSubsystem::Back()
{
	if (Stack.Num() == 0)
	{
		return;
	}
	if (PlayUiSound) PlayUiSound(TEXT("back"));
	TFunction<void()> OnBack = Stack.Last().OnBack;
	if (OnBack)
	{
		OnBack();
		return;
	}
	Stack.Pop();
	Show();
}

void UNexoraFrontEndSubsystem::CloseAll()
{
	Stack.Reset();
	Show();
}

bool UNexoraFrontEndSubsystem::Activate(const FString& Label)
{
	if (Stack.Num() == 0)
	{
		return false;
	}
	for (const FNexoraMenuItem& Item : Stack.Last().Items)
	{
		if (Item.Label.ToString() == Label && Item.Action)
		{
			TFunction<void()> Action = Item.Action; // the action may replace this screen
			Action();
			return true;
		}
	}
	return false;
}

void UNexoraFrontEndSubsystem::FocusFirst()
{
	if (FirstFocus.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocus(FirstFocus, EFocusCause::SetDirectly);
	}
}

TArray<FString> UNexoraFrontEndSubsystem::GetItemLabels() const
{
	TArray<FString> Out;
	if (Stack.Num())
	{
		for (const FNexoraMenuItem& Item : Stack.Last().Items)
		{
			Out.Add(Item.Label.ToString());
		}
	}
	return Out;
}

TSharedRef<SWidget> UNexoraFrontEndSubsystem::BuildFrame(const FText& Title, const FText& Subtitle, TSharedRef<SWidget> Content, bool bDim, float Width)
{
	TSharedRef<SOverlay> O = SNew(SOverlay);
	if (bDim)
	{
		O->AddSlot()[SNew(SImage).Image(NexoraUi::Dimmer())];
	}
	O->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(70.f, 40.f))
	[
		SNew(SBox).WidthOverride(Width).MaxDesiredHeight(980.f)
		[
			SNew(SBorder).BorderImage(NexoraUi::Panel()).Padding(FMargin(30.f, 26.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(Title).Font(NexoraUi::Font("Bold", 30)).ColorAndOpacity(NexoraUi::Accent)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 18.f)
				[
					SNew(STextBlock).Text(Subtitle).Font(NexoraUi::Font("Regular", 14)).ColorAndOpacity(NexoraUi::Dim).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					Content
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 16.f, 0.f, 0.f)
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return FocusedHint; })
					.Font(NexoraUi::Font("Italic", 13)).ColorAndOpacity(NexoraUi::Warm).AutoWrapText(true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Keys", "Arrows / D-pad move    Enter / A select    Left-Right change    Esc / B back"))
					.Font(NexoraUi::Font("Regular", 11)).ColorAndOpacity(NexoraUi::Dim)
				]
			]
		]
	];
	return O;
}

TSharedRef<SWidget> UNexoraFrontEndSubsystem::MakeItem(const FNexoraMenuItem& Item)
{
	const FText Hint = Item.Hint;
	TFunction<void()> Action = Item.Action;
	return SNew(SNexoraItem)
		.Label(Item.Label)
		.Detail(Item.Detail)
		.Accent(Item.Accent)
		.OnActivate([this, Action]() { if (PlayUiSound) PlayUiSound(TEXT("select")); if (Action) Action(); })
		.OnFocus([this, Hint]() { FocusedHint = Hint; if (PlayUiSound) PlayUiSound(TEXT("move")); });
}

TSharedRef<SWidget> UNexoraFrontEndSubsystem::BuildHub(const TArray<FNexoraMenuItem>& Games, const TArray<FNexoraMenuItem>& System)
{
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(5.f, 4.f));
	for (int32 i = 0; i < Games.Num(); ++i)
	{
		TSharedRef<SWidget> W = MakeItem(Games[i]);
		if (!FirstFocus.IsValid())
		{
			FirstFocus = W;
		}
		Grid->AddSlot(i % 2, i / 2)[W];
	}
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const FNexoraMenuItem& Item : System)
	{
		Row->AddSlot().AutoWidth().Padding(5.f, 0.f)[MakeItem(Item)];
	}
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Grid]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)[Row];
	return BuildFrame(LOCTEXT("HubTitle", "NEXORA"), FText::Format(LOCTEXT("HubSub", "{0} games. Move, speak, play. Choose one."), Games.Num()), Box, false, 1180.f);
}

TSharedRef<SWidget> UNexoraFrontEndSubsystem::BuildItems(const TArray<FNexoraMenuItem>& Items, TSharedPtr<SWidget>& OutFirst)
{
	TSharedRef<SScrollBox> List = SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::AnimatedScroll);
	for (const FNexoraMenuItem& Item : Items)
	{
		TSharedRef<SWidget> W = MakeItem(Item);
		if (!OutFirst.IsValid())
		{
			OutFirst = W;
		}
		List->AddSlot().Padding(0.f, 4.f)[W];
	}
	return List;
}

TSharedRef<SWidget> UNexoraFrontEndSubsystem::BuildMenu(const FNexoraMenu& Menu)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	for (const FText& Line : Menu.Body)
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[
			SNew(STextBlock).Text(Line).Font(NexoraUi::Font("Regular", 15)).ColorAndOpacity(NexoraUi::Text).AutoWrapText(true)
		];
	}
	if (Menu.Body.Num())
	{
		Box->AddSlot().AutoHeight()[SNew(SSpacer).Size(FVector2D(1.f, 14.f))];
	}
	Box->AddSlot().FillHeight(1.f)[BuildItems(Menu.Items, FirstFocus)];
	return BuildFrame(Menu.Title, Menu.Subtitle, Box, Menu.bDim, 760.f);
}

void UNexoraFrontEndSubsystem::ShowMenu(const FNexoraMenu& Menu)
{
	FScreen S;
	S.Name = Menu.Name;
	S.Items = Menu.Items;
	S.OnBack = Menu.OnBack;
	S.Build = [this, Menu]() { return BuildMenu(Menu); };
	Push(MoveTemp(S));
}

void UNexoraFrontEndSubsystem::ReplaceWith(const FNexoraMenu& Menu)
{
	Stack.Reset();
	ShowMenu(Menu);
}

// ---------------------------------------------------------------- hub

void UNexoraFrontEndSubsystem::ShowHub()
{
	TArray<FNexoraMenuItem> Games, System;
	for (const FNexoraActivity& A : FNexoraActivityRegistry::GetAll())
	{
		FNexoraMenuItem I;
		I.Label = A.Title;
		I.Detail = FText::Format(LOCTEXT("Card", "{0}\n{1}   |   {2}"), A.Tagline, A.Inputs, A.Duration);
		I.Hint = A.Description;
		I.Accent = A.Accent;
		const FName Id = A.Id;
		I.Action = [this, Id]()
		{
			CloseAll();
			if (TryStartInPlace && TryStartInPlace(Id))
			{
				return;
			}
			FNexoraActivityRegistry::Launch(GetGameInstance(), Id);
		};
		Games.Add(I);
	}
	System.Add({ LOCTEXT("Calib", "Calibration"), LOCTEXT("CalibHint", "Set up the webcam and microphone, and check that your moves are seen."), FText(), [this]() { ShowCalibration(); } });
	System.Add({ LOCTEXT("Settings", "Settings"), LOCTEXT("SettingsHint", "Audio, voice and microphone, gameplay, accessibility."), FText(), [this]() { ShowSettings(); } });
	System.Add({ LOCTEXT("Controls", "Controls and safety"), LOCTEXT("ControlsHint", "Keys, gamepad, webcam moves, voice commands, play space."), FText(), [this]() { ShowControls(); } });
	System.Add({ LOCTEXT("Credits", "Credits"), LOCTEXT("CreditsHint", "Music, sounds, voice and the people whose free work this game uses."), FText(), [this]()
	{
		FNexoraMenu C;
		C.Name = TEXT("credits");
		C.Title = LOCTEXT("CreditsTitle", "CREDITS");
		C.Subtitle = LOCTEXT("CreditsSub", "Nexora is built from original code and art plus these openly licensed works. Thank you.");
		C.Body = {
			LOCTEXT("Cr1", "Music: \"Exit the Premises\" and \"Limit 70\" by Kevin MacLeod (incompetech.com). Licensed under Creative Commons: By Attribution 4.0 License, http://creativecommons.org/licenses/by/4.0/"),
			LOCTEXT("Cr2", "Sound effects and interface sounds: Kenney (kenney.nl), CC0. Boxing bell: TRP (freesound.org/s/571096), CC0. Gym ambience: gladkiy (freesound.org/s/338289) and Pfannkuchn (freesound.org/s/360629), CC0."),
			LOCTEXT("Cr3", "Opponent voice: Kokoro-82M by hexgrad (Apache-2.0), run with kokoro-onnx. Speech recognition: Whisper by OpenAI via faster-whisper (MIT)."),
			LOCTEXT("Cr4", "Character base: MakeHuman / MPFB assets (CC0). Pose tracking: Google MediaPipe (Apache-2.0)."),
			LOCTEXT("Cr5", "Characters, persona, dialogue, quiz questions, animation and game design are original to the Nexora project; any resemblance to real people is unintended."),
			LOCTEXT("Cr6", "The Beat Pads track, the whistle, the kick and the quiz chimes are synthesized for Nexora by AudioAssets/build_audio.py."),
		};
		C.Items.Add({ LOCTEXT("Back", "Back"), FText(), FText(), [this]() { Back(); } });
		ShowMenu(C);
	} });
	System.Add({ LOCTEXT("Quit", "Quit"), LOCTEXT("QuitHint", "Close Nexora."), FText(), [this]()
	{
		UKismetSystemLibrary::QuitGame(GetGameInstance(), GetGameInstance()->GetFirstLocalPlayerController(), EQuitPreference::Quit, false);
	} });
	FScreen S;
	S.Name = TEXT("hub");
	S.Items = Games;
	S.Items.Append(System);
	S.OnBack = []() {}; // the hub is the root
	S.Build = [this, Games, System]() { return BuildHub(Games, System); };
	Stack.Reset();
	Push(MoveTemp(S));
}

void UNexoraFrontEndSubsystem::ShowControls()
{
	FNexoraMenu M;
	M.Name = TEXT("controls");
	M.Title = LOCTEXT("CtrlTitle", "CONTROLS AND SAFETY");
	M.Subtitle = LOCTEXT("CtrlSub", "Every action works with keyboard, gamepad or webcam; use whichever suits you.");
	M.Body = {
		LOCTEXT("C1", "Punch: Q / E or left / right mouse; gamepad shoulders; webcam: punch straight at the screen."),
		LOCTEXT("C2", "Guard: hold Space; left trigger; webcam: both hands up by your face."),
		LOCTEXT("C3", "Slip: A / D or arrows; D-pad; webcam: lean your head and shoulders left or right."),
		LOCTEXT("C4", "Pause: P or Esc; Start. Talk: speak, or hold V with push-to-talk; T to type."),
		LOCTEXT("C5", "Voice commands: \"pause\", \"resume\", \"start the fight\", \"end the session\" (asks to confirm)."),
		LOCTEXT("C6", "Play space: clear 2 m around you, nothing within arm's reach, good footing. Never hit walls, furniture or people. Stop if anything hurts; take breaks."),
		LOCTEXT("C7", "The game estimates stamina from the fight, not from your body: it is not a fitness or medical measurement."),
	};
	M.Items.Add({ LOCTEXT("Back", "Back"), FText(), FText(), [this]() { Back(); } });
	ShowMenu(M);
}

// ---------------------------------------------------------------- safety and privacy (first run)

void UNexoraFrontEndSubsystem::ShowSafety(TFunction<void()> OnDone)
{
	FNexoraMenu M;
	M.Name = TEXT("safety");
	M.Title = LOCTEXT("SafetyTitle", "BEFORE YOU START");
	M.Subtitle = LOCTEXT("SafetySub", "Nexora is played by moving and speaking. Please read this once.");
	M.Body = {
		LOCTEXT("S1", "Clear a space of about 2 x 2 metres. Nothing within arm's reach: walls, furniture, screens, people or pets."),
		LOCTEXT("S2", "You never touch anything: punches are thrown into the air. Warm up first, stop if anything hurts, and take breaks."),
		LOCTEXT("S3", "Microphone: the opponent can hear you. Speech is recognised on this computer by the Nexora voice service and is not recorded or stored. If you turn on online AI replies, only the recognised text is sent to that service."),
		LOCTEXT("S4", "You can change all of this later in Settings."),
	};
	auto Finish = [this, OnDone](bool bMic)
	{
		if (UNexoraUserSettings* S = UNexoraUserSettings::Get())
		{
			S->bSafetyAcknowledged = true;
			S->bMicrophoneAsked = true;
			S->bMicrophoneEnabled = bMic;
			S->SaveAndApply();
		}
		Stack.Pop();
		Show();
		if (OnDone) OnDone();
	};
	M.Items.Add({ LOCTEXT("AgreeMic", "I understand - use my microphone"), LOCTEXT("AgreeMicHint", "Talk to the opponent. The microphone can be turned off any time in Settings."), FText(), [Finish]() { Finish(true); } });
	M.Items.Add({ LOCTEXT("AgreeNoMic", "I understand - no microphone"), LOCTEXT("AgreeNoMicHint", "Play without speaking; you can still type to the opponent (T)."), FText(), [Finish]() { Finish(false); } });
	M.OnBack = []() {}; // must be answered
	ShowMenu(M);
}

// ---------------------------------------------------------------- settings

TSharedRef<SWidget> UNexoraFrontEndSubsystem::BuildSettings()
{
	struct FRow { FText Label; FText Hint; TFunction<FText()> Value; TFunction<void(int32)> Step; };
	auto S = []() { return UNexoraUserSettings::Get(); };
	auto Pct = [](float V) { return FText::FromString(FString::Printf(TEXT("%d %%"), FMath::RoundToInt(V * 100.f))); };
	auto OnOff = [](bool b) { return b ? LOCTEXT("On", "On") : LOCTEXT("Off", "Off"); };
	auto StepUnit = [](float& V, int32 Dir, float Step = 0.1f) { V = FMath::Clamp(FMath::RoundToFloat((V + Dir * Step) / Step) * Step, 0.f, 1.f); };
	auto Apply = [S]() { if (UNexoraUserSettings* X = S()) X->SaveAndApply(); };
	auto Volume = [&](const FText& Label, float UNexoraUserSettings::* Field, const FText& Hint)
	{
		return FRow{ Label, Hint,
			[S, Pct, Field]() { UNexoraUserSettings* X = S(); return X ? Pct(X->*Field) : FText(); },
			[S, StepUnit, Apply, Field](int32 Dir) { if (UNexoraUserSettings* X = S()) { StepUnit(X->*Field, Dir); Apply(); } } };
	};
	auto Toggle = [&](const FText& Label, bool UNexoraUserSettings::* Field, const FText& Hint)
	{
		return FRow{ Label, Hint,
			[S, OnOff, Field]() { UNexoraUserSettings* X = S(); return X ? OnOff(X->*Field) : FText(); },
			[S, Apply, Field](int32) { if (UNexoraUserSettings* X = S()) { X->*Field = !(X->*Field); Apply(); } } };
	};

	using FSection = TPair<FText, TArray<FRow>>;
	TArray<FSection> Sections;
	Sections.Add(FSection(LOCTEXT("SecAudio", "AUDIO"), TArray<FRow>{
		Volume(LOCTEXT("Master", "Master volume"), &UNexoraUserSettings::MasterVolume, LOCTEXT("MasterH", "Everything.")),
		Volume(LOCTEXT("Music", "Music"), &UNexoraUserSettings::MusicVolume, LOCTEXT("MusicH", "Training and fight music. It steps back automatically while the opponent speaks.")),
		Volume(LOCTEXT("Amb", "Gym ambience"), &UNexoraUserSettings::AmbienceVolume, LOCTEXT("AmbH", "The room: ventilation, distant training.")),
		Volume(LOCTEXT("Dlg", "Opponent voice"), &UNexoraUserSettings::DialogueVolume, LOCTEXT("DlgH", "What the opponent says.")),
		Volume(LOCTEXT("Fx", "Combat effects"), &UNexoraUserSettings::EffectsVolume, LOCTEXT("FxH", "Punches, blocks, footwork, the bell.")),
		Volume(LOCTEXT("Ui", "Interface"), &UNexoraUserSettings::UiVolume, LOCTEXT("UiH", "Menu sounds.")),
	}));
	TArray<FRow> Voice = {
		Toggle(LOCTEXT("Mic", "Microphone"), &UNexoraUserSettings::bMicrophoneEnabled, LOCTEXT("MicH", "Off: nothing is captured. On: speech is recognised locally by the voice service.")),
		Toggle(LOCTEXT("Ptt", "Push-to-talk (hold V)"), &UNexoraUserSettings::bPushToTalk, LOCTEXT("PttH", "Only listen while V (or the right stick button) is held.")),
	};
	Voice.Add(FRow{ LOCTEXT("Device", "Microphone device"), LOCTEXT("DeviceH", "Devices reported by the voice service."),
		[S]() { UNexoraUserSettings* X = S(); return X && !X->InputDevice.IsEmpty() ? FText::FromString(X->InputDevice.Left(28)) : LOCTEXT("Default", "System default"); },
		[this, S, Apply](int32 Dir)
		{
			UNexoraUserSettings* X = S();
			const UNexoraVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UNexoraVoiceSubsystem>();
			if (!X || !V) return;
			TArray<FString> Options = { FString() };
			Options.Append(V->GetStatus().Devices);
			const int32 I = FMath::Max(0, Options.IndexOfByKey(X->InputDevice));
			X->InputDevice = Options[(I + Dir + Options.Num()) % Options.Num()];
			Apply();
		} });
	Voice.Add(Toggle(LOCTEXT("OppVoice", "Opponent voice"), &UNexoraUserSettings::bOpponentVoice, LOCTEXT("OppVoiceH", "Off: the opponent's lines are subtitles only.")));
	Voice.Add(Toggle(LOCTEXT("Ai", "AI replies"), &UNexoraUserSettings::bAiDialogue, LOCTEXT("AiH", "Free replies from the dialogue model set up in the voice service. Off: scripted lines only.")));
	Sections.Add(FSection(LOCTEXT("SecVoice", "VOICE AND MICROPHONE"), Voice));

	TArray<FRow> Gameplay;
	Gameplay.Add(FRow{ LOCTEXT("Diff", "Difficulty"), LOCTEXT("DiffH", "Easy: longer warnings, softer hits. Hard: a faster, busier opponent."),
		[S]() { UNexoraUserSettings* X = S(); return X ? FText::FromString(UNexoraUserSettings::DifficultyName(X->Difficulty)) : FText(); },
		[S, Apply](int32 Dir) { if (UNexoraUserSettings* X = S()) { X->Difficulty = static_cast<ENexoraDifficulty>((static_cast<int32>(X->Difficulty) + Dir + 3) % 3); Apply(); } } });
	Gameplay.Add(FRow{ LOCTEXT("Rounds", "Rounds"), LOCTEXT("RoundsH", "Rounds per session."),
		[S]() { UNexoraUserSettings* X = S(); return X ? FText::AsNumber(X->RoundCount) : FText(); },
		[S, Apply](int32 Dir) { if (UNexoraUserSettings* X = S()) { X->RoundCount = FMath::Clamp(X->RoundCount + Dir, 1, 12); Apply(); } } });
	Gameplay.Add(FRow{ LOCTEXT("Len", "Round length"), LOCTEXT("LenH", "Seconds per round."),
		[S]() { UNexoraUserSettings* X = S(); return X ? FText::FromString(FString::Printf(TEXT("%d:%02d"), X->RoundSeconds / 60, X->RoundSeconds % 60)) : FText(); },
		[S, Apply](int32 Dir) { if (UNexoraUserSettings* X = S()) { X->RoundSeconds = FMath::Clamp(X->RoundSeconds + 30 * Dir, 30, 300); Apply(); } } });
	Gameplay.Add(Toggle(LOCTEXT("Cam", "Webcam tracking"), &UNexoraUserSettings::bWebcamTracking, LOCTEXT("CamH", "Play with your body in front of a webcam. Keyboard and gamepad always work.")));
	Gameplay.Add(Toggle(LOCTEXT("Follow", "Arms and head follow you"), &UNexoraUserSettings::bFollowArms, LOCTEXT("FollowH", "The virtual arms move exactly as yours do. Off: only finished moves (punch, guard, slip) count.")));
	Gameplay.Add(Toggle(LOCTEXT("SwapSides", "Swap left and right"), &UNexoraUserSettings::bSwapCameraSides, LOCTEXT("SwapSidesH", "Turn on if your left arm moves the right glove (some cameras deliver a mirrored picture).")));
	Gameplay.Add(Toggle(LOCTEXT("Figure", "Show my figure"), &UNexoraUserSettings::bShowCameraFigure, LOCTEXT("FigureH", "A small stick figure of you, so you can see what the camera sees.")));
	Sections.Add(FSection(LOCTEXT("SecGame", "GAMEPLAY"), Gameplay));

	TArray<FRow> Graphics;
	Graphics.Add(FRow{ LOCTEXT("Quality", "Picture quality"), LOCTEXT("QualityH", "Automatic adjusts to this PC until the game runs smoothly. Choose Low if it still stutters."),
		[S]() { UNexoraUserSettings* X = S(); return X ? UNexoraGraphicsSubsystem::DescribeSetting(*X) : FText(); },
		[S, Apply](int32 Dir) { if (UNexoraUserSettings* X = S()) { X->GraphicsQuality = (X->GraphicsQuality + 1 + Dir + 5) % 5 - 1; Apply(); } } });
	Sections.Add(FSection(LOCTEXT("SecGfx", "GRAPHICS"), Graphics));

	TArray<FRow> Access;
	Access.Add(Toggle(LOCTEXT("Subs", "Subtitles"), &UNexoraUserSettings::bSubtitles, LOCTEXT("SubsH", "Captions for the opponent and for what the game heard you say.")));
	Access.Add(FRow{ LOCTEXT("SubSize", "Subtitle size"), LOCTEXT("SubSizeH", "Larger captions."),
		[S, Pct]() { UNexoraUserSettings* X = S(); return X ? Pct(X->SubtitleScale) : FText(); },
		[S, Apply](int32 Dir) { if (UNexoraUserSettings* X = S()) { X->SubtitleScale = FMath::Clamp(FMath::RoundToFloat((X->SubtitleScale + 0.25f * Dir) * 4.f) / 4.f, 0.75f, 2.f); Apply(); } } });
	Access.Add(Toggle(LOCTEXT("Flash", "Reduce flashes"), &UNexoraUserSettings::bReduceFlashes, LOCTEXT("FlashH", "No red screen flash when you are hit.")));
	Access.Add(Toggle(LOCTEXT("Contrast", "High-contrast warnings"), &UNexoraUserSettings::bHighContrastTelegraph, LOCTEXT("ContrastH", "A brighter glow and an on-screen arrow for the hand that is about to punch.")));
	Access.Add(Toggle(LOCTEXT("GuardToggle", "Guard toggles (instead of hold)"), &UNexoraUserSettings::bToggleGuard, LOCTEXT("GuardToggleH", "Press the guard key once to raise, again to lower.")));
	Access.Add(Volume(LOCTEXT("Motion", "Camera motion"), &UNexoraUserSettings::CameraMotionScale, LOCTEXT("MotionH", "Camera shake and sway when hit or slipping. Lower it if motion makes you uncomfortable.")));
	Sections.Add(FSection(LOCTEXT("SecAccess", "ACCESSIBILITY AND COMFORT"), Access));

	TSharedRef<SScrollBox> List = SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::AnimatedScroll);
	for (const auto& Section : Sections)
	{
		List->AddSlot().Padding(0.f, 14.f, 0.f, 4.f)
		[
			SNew(STextBlock).Text(Section.Key).Font(NexoraUi::Font("Bold", 13)).ColorAndOpacity(NexoraUi::Warm)
		];
		for (const FRow& R : Section.Value)
		{
			const FText Hint = R.Hint;
			TFunction<FText()> Value = R.Value;
			TFunction<void(int32)> Step = R.Step;
			TSharedRef<SNexoraItem> W = SNew(SNexoraItem)
				.Label(R.Label)
				.Value_Lambda([Value]() { return Value(); })
				.OnStep([this, Step](int32 Dir) { if (PlayUiSound) PlayUiSound(TEXT("move")); Step(Dir); })
				.OnFocus([this, Hint]() { FocusedHint = Hint; });
			if (!FirstFocus.IsValid())
			{
				FirstFocus = W;
			}
			List->AddSlot().Padding(0.f, 3.f)[W];
		}
	}
	List->AddSlot().Padding(0.f, 16.f, 0.f, 3.f)
	[
		SNew(SNexoraItem).Label(LOCTEXT("Reset", "Reset to defaults"))
		.OnActivate([this]() { if (UNexoraUserSettings* X = UNexoraUserSettings::Get()) { X->ResetNexoraDefaults(); X->SaveAndApply(); } Show(); })
		.OnFocus([this]() { FocusedHint = LOCTEXT("ResetH", "Your safety and microphone answers are kept."); })
	];
	List->AddSlot().Padding(0.f, 3.f)
	[
		SNew(SNexoraItem).Label(LOCTEXT("Done", "Done"))
		.OnActivate([this]() { Back(); })
		.OnFocus([this]() { FocusedHint = LOCTEXT("DoneH", "Settings are saved as you change them."); })
	];
	return BuildFrame(LOCTEXT("SetTitle", "SETTINGS"), LOCTEXT("SetSub", "Left / Right change a value. Everything is saved immediately."), List, true, 860.f);
}

void UNexoraFrontEndSubsystem::ShowSettings()
{
	FScreen S;
	S.Name = TEXT("settings");
	S.Items = { { LOCTEXT("Done", "Done"), FText(), FText(), [this]() { Back(); } } };
	S.Build = [this]() { return BuildSettings(); };
	Push(MoveTemp(S));
}

// ---------------------------------------------------------------- calibration

void UNexoraFrontEndSubsystem::ApplyTrackingEvent(const FTrackingMessage& M)
{
	switch (M.Event)
	{
	case ETrackingEventType::LeftPunch: bSawLeft = true; break;
	case ETrackingEventType::RightPunch: bSawRight = true; break;
	case ETrackingEventType::GuardOn: bSawGuard = true; break;
	case ETrackingEventType::DodgeLeft: bSawSlipLeft = true; break;
	case ETrackingEventType::DodgeRight: bSawSlipRight = true; break;
	default: break;
	}
}

TSharedRef<SWidget> UNexoraFrontEndSubsystem::BuildCalibration()
{
	UGameInstance* GI = GetGameInstance();
	auto Tracking = [GI]() { return GI->GetSubsystem<UPlayerTrackingSubsystem>(); };
	auto Voice = [GI]() { return GI->GetSubsystem<UNexoraVoiceSubsystem>(); };
	auto Line = [](TAttribute<FText> Text, TAttribute<FSlateColor> Color, int32 Size = 15)
	{
		return SNew(STextBlock).Text(Text).ColorAndOpacity(Color).Font(NexoraUi::Font("Regular", Size)).AutoWrapText(true);
	};
	auto Check = [](bool b, const FText& What)
	{
		return FText::Format(LOCTEXT("CheckFmt", "{0}  {1}"), b ? FText::FromString(TEXT("[OK]")) : FText::FromString(TEXT("[  ]")), What);
	};
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[Line(LOCTEXT("Cal1", "1. Sit or stand 0.7 - 2.5 m from the webcam with your head, shoulders and hands in the picture, light in front of you."), NexoraUi::Text)];
	Box->AddSlot().AutoHeight()[Line(LOCTEXT("Cal2", "2. Nothing to calibrate: the figure below moves with you at once. Move your arms and watch it."), NexoraUi::Text)];
	Box->AddSlot().AutoHeight()[Line(LOCTEXT("Cal3", "3. Raise your RIGHT hand: the orange arm must go up. If the blue one does, use \"Swap left and right\"."), NexoraUi::Text)];
	Box->AddSlot().AutoHeight().Padding(0.f, 12.f, 0.f, 4.f)
	[
		Line(TAttribute<FText>::CreateLambda([Tracking]()
		{
			FLinearColor C;
			return FText::FromString(NexoraPoseHud::StatusLine(Tracking(), C));
		}), TAttribute<FSlateColor>::CreateLambda([Tracking]()
		{
			FLinearColor C;
			NexoraPoseHud::StatusLine(Tracking(), C);
			return FSlateColor(C);
		}), 16)
	];
	Box->AddSlot().AutoHeight().Padding(0.f, 4.f)
	[
		SNew(SBox).WidthOverride(300.f).HeightOverride(170.f).HAlign(HAlign_Left)[SNew(SNexoraFigure).Tracking(Tracking())]
	];
	Box->AddSlot().AutoHeight()[Line(TAttribute<FText>::CreateLambda([this, Check]() { return Check(bSawLeft, LOCTEXT("ChkL", "Left punch")); }), NexoraUi::Text)];
	Box->AddSlot().AutoHeight()[Line(TAttribute<FText>::CreateLambda([this, Check]() { return Check(bSawRight, LOCTEXT("ChkR", "Right punch")); }), NexoraUi::Text)];
	Box->AddSlot().AutoHeight()[Line(TAttribute<FText>::CreateLambda([this, Check]() { return Check(bSawGuard, LOCTEXT("ChkG", "Guard up")); }), NexoraUi::Text)];
	Box->AddSlot().AutoHeight()[Line(TAttribute<FText>::CreateLambda([this, Check]() { return Check(bSawSlipLeft, LOCTEXT("ChkSL", "Slip left")); }), NexoraUi::Text)];
	Box->AddSlot().AutoHeight()[Line(TAttribute<FText>::CreateLambda([this, Check]() { return Check(bSawSlipRight, LOCTEXT("ChkSR", "Slip right")); }), NexoraUi::Text)];
	Box->AddSlot().AutoHeight().Padding(0.f, 14.f, 0.f, 4.f)
	[
		Line(TAttribute<FText>::CreateLambda([Voice]()
		{
			const UNexoraVoiceSubsystem* V = Voice();
			if (!V) return LOCTEXT("NoVoice", "Microphone: not available");
			const FNexoraVoiceStatus S = V->GetStatus();
			if (!S.bConnected) return LOCTEXT("VoiceWait", "Microphone: the voice service is not running (it starts with Nexora).");
			if (!V->IsMicrophoneEnabled()) return LOCTEXT("MicOff", "Microphone: off (turn it on in Settings > Voice)");
			const int32 Bars = FMath::RoundToInt(S.MicLevel * 20.f);
			return FText::Format(LOCTEXT("MicLvl", "Microphone: {0}   {1}"), FText::FromString(S.MicState),
				FText::FromString(FString::ChrN(Bars, TEXT('|')) + FString::ChrN(20 - Bars, TEXT('.'))));
		}), NexoraUi::Text, 16)
	];
	Box->AddSlot().AutoHeight()
	[
		Line(TAttribute<FText>::CreateLambda([Voice]()
		{
			const UNexoraVoiceSubsystem* V = Voice();
			const FNexoraVoiceStatus S = V ? V->GetStatus() : FNexoraVoiceStatus();
			return S.LastHeardTime >= 0.0
				? FText::Format(LOCTEXT("Heard", "Heard: \"{0}\" (confidence {1})"), FText::FromString(S.LastHeard), FText::AsPercent(S.LastHeardConfidence))
				: LOCTEXT("SaySomething", "Say \"hello Tobi\" to test speech recognition.");
		}), NexoraUi::Dim)
	];
	TArray<FNexoraMenuItem> Items = {
		{ LOCTEXT("SwapNow", "Swap left and right"), LOCTEXT("SwapNowH", "If your right hand moves the blue (left) arm."), FText(), []() { if (UNexoraUserSettings* X = UNexoraUserSettings::Get()) { X->bSwapCameraSides = !X->bSwapCameraSides; X->SaveAndApply(); } } },
		{ LOCTEXT("Reset", "Reset the checks"), LOCTEXT("ResetChecksH", "Clear the check-list and try the moves again."), FText(), [this]() { bSawLeft = bSawRight = bSawGuard = bSawSlipLeft = bSawSlipRight = false; } },
		{ LOCTEXT("Done", "Done"), FText(), FText(), [this]() { Back(); } },
	};
	Box->AddSlot().FillHeight(1.f).Padding(0.f, 14.f, 0.f, 0.f)[BuildItems(Items, FirstFocus)];
	return BuildFrame(LOCTEXT("CalTitle", "CALIBRATION"), LOCTEXT("CalSub", "Webcam and microphone set-up. Keyboard and gamepad always work, with or without a camera."), Box, true, 860.f);
}

void UNexoraFrontEndSubsystem::ShowCalibration()
{
	bSawLeft = bSawRight = bSawGuard = bSawSlipLeft = bSawSlipRight = false;
	if (UPlayerTrackingSubsystem* T = GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>())
	{
		T->OnTrackingEvent.Remove(TrackingHandle);
		TrackingHandle = T->OnTrackingEvent.AddUObject(this, &UNexoraFrontEndSubsystem::ApplyTrackingEvent);
	}
	FScreen S;
	S.Name = TEXT("calibration");
	S.Items = { { LOCTEXT("Done", "Done"), FText(), FText(), [this]() { Back(); } } };
	S.Build = [this]() { return BuildCalibration(); };
	Push(MoveTemp(S));
}

// ---------------------------------------------------------------- typed chat

void UNexoraFrontEndSubsystem::OpenChat(const FText& Prompt)
{
	if (ChatWidget.IsValid() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	SAssignNew(ChatBox, SEditableTextBox)
		.HintText(Prompt)
		.Font(NexoraUi::Font("Regular", 18))
		.ClearKeyboardFocusOnCommit(false)
		.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type How)
		{
			if (How == ETextCommit::OnEnter && !Text.IsEmptyOrWhitespace())
			{
				OnTypedLine.Broadcast(Text.ToString().Left(300));
			}
			if (How == ETextCommit::OnEnter || How == ETextCommit::OnCleared)
			{
				// Defer: the widget must not be removed inside its own callback.
				GetGameInstance()->GetTimerManager().SetTimerForNextTick([this]() { CloseChat(); });
			}
		});
	ChatWidget = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 0.f, 230.f))
		[
			SNew(SBox).WidthOverride(760.f)
			[
				SNew(SBorder).BorderImage(NexoraUi::Panel()).Padding(10.f)[ChatBox.ToSharedRef()]
			]
		];
	GEngine->GameViewport->AddViewportWidgetContent(ChatWidget.ToSharedRef(), 30);
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(ChatBox);
		PC->SetInputMode(Mode);
	}
	FSlateApplication::Get().SetAllUserFocus(ChatBox, EFocusCause::SetDirectly);
}

void UNexoraFrontEndSubsystem::CloseChat()
{
	if (ChatWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(ChatWidget.ToSharedRef());
	}
	ChatWidget.Reset();
	ChatBox.Reset();
	if (Stack.Num() == 0 && GetGameInstance())
	{
		SetUiInput(false, nullptr);
	}
}

#undef LOCTEXT_NAMESPACE
