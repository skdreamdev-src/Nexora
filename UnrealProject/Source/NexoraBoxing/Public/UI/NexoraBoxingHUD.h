// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Combat/BoxingCombatTypes.h"
#include "NexoraBoxingHUD.generated.h"

class UBoxingCombatSubsystem;
class UFont;

/**
 * Canvas HUD for the baseline (Phase C): round, timer, score, stamina bars, combat
 * call-outs and session screens. Phase J replaces it with a styled UMG interface.
 *
 * Webcam tracking (Phase E): a status line, centre warnings when the tracker has
 * lost the player or is calibrating, and a debug panel toggled with F3 (start
 * with it shown: -NexoraTrackingDebug).
 */
UCLASS()
class NEXORABOXING_API ANexoraBoxingHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void DrawHUD() override;

	void ToggleTrackingDebug() { bShowTrackingDebug = !bShowTrackingDebug; }
	bool IsTrackingDebugVisible() const { return bShowTrackingDebug; }
	void ToggleVoiceDebug() { bShowVoiceDebug = !bShowVoiceDebug; }

	/** Subtitle size multiplier (accessibility setting). */
	float SubtitleScale = 1.f;
	bool bSubtitlesEnabled = true;

private:
	UFUNCTION()
	void HandleCombatEvent(const FBoxingCombatEvent& Event);

	void Callout(const FString& Text, const FLinearColor& Color);
	void DrawPanel(float X, float Y, float W, float H, float Alpha = 0.55f);
	void DrawBar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Fill, const FString& Label, bool bRightAligned);
	void DrawTextAt(const FString& Text, float X, float Y, UFont* Font, float Scale, const FLinearColor& Color, float AlignX = 0.f);
	void DrawTrackingStatus(const FBoxingCombatSnapshot& S, float W, float H);
	void DrawTrackingDebug(float W, float H);
	void DrawSubtitles(float W, float H);
	void DrawVoiceStatus(float W, float H);
	void DrawVoiceDebug(float W, float H);
	void DrawLinesPanel(const TArray<TPair<FString, FLinearColor>>& Lines, float X, float Y, bool bRightAligned);

	TWeakObjectPtr<UBoxingCombatSubsystem> Combat;

	FString CalloutText;
	FLinearColor CalloutColor = FLinearColor::White;
	double CalloutTime = -100.0;
	double HitFlashTime = -100.0;
	FString LastWarning;
	double LastWarningTime = -100.0;
	float UIScale = 1.f;
	bool bShowTrackingDebug = false;
	bool bShowVoiceDebug = false;
};
