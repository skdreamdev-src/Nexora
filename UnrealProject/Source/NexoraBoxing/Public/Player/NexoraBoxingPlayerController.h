// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "NexoraBoxingPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class UBoxingCombatSubsystem;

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
 */
UCLASS()
class NEXORABOXING_API ANexoraBoxingPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;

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

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> MappingContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> LeftPunchAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> RightPunchAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> GuardAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> DodgeLeftAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> DodgeRightAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> PauseAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> StartAction;

	/** Guard key currently held; re-applied when a round starts with it held down. */
	bool bGuardHeld = false;
};
