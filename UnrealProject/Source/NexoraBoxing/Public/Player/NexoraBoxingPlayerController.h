// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Tracking/TrackingTypes.h"
#include "NexoraBoxingPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class UBoxingCombatSubsystem;
class UPlayerTrackingSubsystem;

/**
 * Keyboard/gamepad fallback input (always active, also when webcam tracking runs).
 * Input actions and the mapping context are created in code, so the game is
 * playable without any editor-authored input assets.
 *
 *  Action        Keyboard / mouse        Gamepad
 *  Left punch    Q, left mouse           Left shoulder
 *  Right punch   E, right mouse          Right shoulder
 *  Guard (hold)  Space, Left Shift       Left trigger
 *  Dodge left    A, Left arrow           D-pad left
 *  Dodge right   D, Right arrow          D-pad right
 *  Pause         P, Escape               Menu/Start
 *  Start/restart Enter                   A / Cross
 *  Tracking debug F3                     View / Select
 *  Talk (hold)   V (push-to-talk mode)    Right stick press
 *  Voice debug   F4
 *  Type to him   T (Enter sends, Esc cancels)
 *
 * Webcam tracking (UPlayerTrackingSubsystem) feeds the same combat entry points:
 * punches and slips are applied as they arrive; guard is held while either the
 * keyboard/gamepad guard or the tracker's guard is up.
 */
UCLASS()
class NEXORABOXING_API ANexoraBoxingPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;

	/** What webcam tracking did to the fight (debug overlay, smoke tests). */
	struct FTrackerInputStats
	{
		int32 Punches = 0;
		int32 PunchesAccepted = 0;
		int32 Dodges = 0;
		int32 DodgesAccepted = 0;
		/** Tracker guard went up, and how often the fight then actually showed guard. */
		int32 GuardRaises = 0;
		int32 GuardApplied = 0;
		FString LastAction;
		FString LastResult;
		/** FPlatformTime::Seconds of LastAction; negative before the first one. */
		double LastActionTime = -1.0;
	};
	const FTrackerInputStats& GetTrackerInputStats() const { return TrackerStats; }

private:
	void CreateInputObjects();
	UBoxingCombatSubsystem* GetCombat() const;

	void OnLeftPunch();
	void OnRightPunch();
	void OnGuardPressed();
	void OnGuardReleased();
	void OnDodgeLeft();
	void OnDodgeRight();
	void OnPause();
	void OnStartOrRestart();
	void OnToggleTrackingDebug();
	void OnTalkPressed();
	void OnTalkReleased();
	void OnToggleVoiceDebug();
	void OnChat();

	void BindTracking();
	void UnbindTracking();
	void HandleTrackingEvent(const FTrackingMessage& Message);
	void HandleTrackingGuard(bool bGuard);
	/** Guard = keyboard/gamepad guard held OR tracker guard up. */
	void ApplyGuard();

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> MappingContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> LeftPunchAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> RightPunchAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> GuardAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> DodgeLeftAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> DodgeRightAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> PauseAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> StartAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> TrackingDebugAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> TalkAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> VoiceDebugAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> ChatAction;

	TWeakObjectPtr<UPlayerTrackingSubsystem> Tracking;
	FDelegateHandle TrackingEventHandle;
	FDelegateHandle TrackingGuardHandle;
	bool bTrackerGuard = false;
	FTrackerInputStats TrackerStats;

	/** Guard key currently held; re-applied when a round starts with it held down. */
	bool bGuardHeld = false;
};
