// Copyright Nexora project. Menus shared by every Nexora game: hub, settings, calibration,
// safety and privacy, plus generic menus (pause, results) and typed chat. Built in Slate
// from code, driven by keyboard, gamepad or mouse.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tracking/TrackingTypes.h"
#include "NexoraFrontEnd.generated.h"

class SWidget;
class SOverlay;
class SEditableTextBox;

struct NEXORACORE_API FNexoraMenuItem
{
	FText Label;
	/** Shown in the footer while the item is focused. */
	FText Hint;
	/** Optional extra lines inside the button (activity cards). */
	FText Detail;
	TFunction<void()> Action;
	FLinearColor Accent = FLinearColor(0.f, 0.75f, 1.f);
};

struct NEXORACORE_API FNexoraMenu
{
	/** Stable name for tests and logs ("pause", "results", ...). */
	FString Name;
	FText Title;
	FText Subtitle;
	TArray<FText> Body;
	TArray<FNexoraMenuItem> Items;
	/** Esc / gamepad B. Unset: goes back to the previous screen (or closes the menus). */
	TFunction<void()> OnBack;
	/** Dim the game behind the menu. */
	bool bDim = true;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnNexoraTypedLine, const FString&);

UCLASS()
class NEXORACORE_API UNexoraFrontEndSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** The games hub: every registered activity plus settings, calibration, safety, quit. */
	void ShowHub();
	/** First-run safety and microphone question; OnDone runs once answered. */
	void ShowSafety(TFunction<void()> OnDone);
	void ShowSettings();
	void ShowCalibration();
	void ShowControls();
	/** Pushes a generic menu on top of the current screen. */
	void ShowMenu(const FNexoraMenu& Menu);
	/** Replaces every screen with this menu. */
	void ReplaceWith(const FNexoraMenu& Menu);

	/** Esc / B: the screen's back action, or pop. */
	void Back();
	void CloseAll();
	bool IsOpen() const { return Stack.Num() > 0; }
	FString GetScreenName() const { return Stack.Num() ? Stack.Last().Name : FString(); }
	int32 GetDepth() const { return Stack.Num(); }

	/** Selects the item with this label on the current screen, as if chosen (tests, automation). */
	bool Activate(const FString& Label);
	/** Gives keyboard focus to the screen's first entry (tests; the mouse can move focus). */
	void FocusFirst();
	/** Labels on the current screen (tests). */
	TArray<FString> GetItemLabels() const;

	/** Typed chat to the opponent (T in a fight); OnTypedLine fires on Enter. */
	void OpenChat(const FText& Prompt);
	void CloseChat();
	bool IsChatOpen() const { return ChatWidget.IsValid(); }
	FOnNexoraTypedLine OnTypedLine;

	/** A screen opened or closed. */
	FSimpleMulticastDelegate OnScreenChanged;
	/** UI sounds: "move", "select", "back". */
	TFunction<void(const TCHAR*)> PlayUiSound;
	/** Set by the running game mode: starts an activity without reloading the level when it
	    can (returns true), e.g. boxing chosen in the hub shown over the gym. */
	TFunction<bool(FName)> TryStartInPlace;

private:
	struct FScreen
	{
		FString Name;
		TFunction<TSharedRef<SWidget>()> Build;
		TFunction<void()> OnBack;
		TArray<FNexoraMenuItem> Items;
	};

	void Push(FScreen&& Screen);
	void Show();
	void SetUiInput(bool bUi, TSharedPtr<SWidget> Focus);
	TSharedRef<SWidget> BuildMenu(const FNexoraMenu& Menu);
	TSharedRef<SWidget> BuildFrame(const FText& Title, const FText& Subtitle, TSharedRef<SWidget> Content, bool bDim, float Width);
	TSharedRef<SWidget> BuildItems(const TArray<FNexoraMenuItem>& Items, TSharedPtr<SWidget>& OutFirst);
	TSharedRef<SWidget> MakeItem(const FNexoraMenuItem& Item);
	/** The hub: the games as a two-column grid of cards, the other entries in a row below. */
	TSharedRef<SWidget> BuildHub(const TArray<FNexoraMenuItem>& Games, const TArray<FNexoraMenuItem>& System);
	TSharedRef<SWidget> BuildSettings();
	TSharedRef<SWidget> BuildCalibration();
	void ApplyTrackingEvent(const FTrackingMessage& Message);

	TArray<FScreen> Stack;
	TSharedPtr<SOverlay> Root;
	TSharedPtr<SWidget> FirstFocus;
	TSharedPtr<SWidget> ChatWidget;
	TSharedPtr<SEditableTextBox> ChatBox;
	FText FocusedHint;
	bool bRootAdded = false;
	int32 SettingsSection = 0;

	// Calibration check-list (from webcam tracking events while the screen is open).
	FDelegateHandle TrackingHandle;
	bool bSawLeft = false, bSawRight = false, bSawGuard = false, bSawSlipLeft = false, bSawSlipRight = false;
};
