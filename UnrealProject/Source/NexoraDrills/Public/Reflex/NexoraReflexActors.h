// Copyright Nexora project. The Reflex Lights board, the player's pawn and input, and the HUD.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Reflex/ReflexDrillModel.h"
#include "Tracking/TrackingTypes.h"
#include "NexoraReflexActors.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UStaticMeshComponent;
class UPlayerTrackingSubsystem;

/**
 * A free-standing reaction-light board, out of reach in front of the player (nothing is ever
 * touched). Five lamps: left and right punch pads, slip arrows at the edges, a guard lamp on
 * top. The lit lamp fades as its answer window runs out; green or red flash on the answer.
 */
UCLASS()
class NEXORADRILLS_API ANexoraReflexBoard : public AActor
{
	GENERATED_BODY()

public:
	ANexoraReflexBoard();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void ShowCue(EReflexCue Cue, float Progress);
	void Flash(bool bGood);
	/** Lamp brightness 0..1 per cue (tests and screenshots). */
	float GetLampLevel(EReflexCue Cue) const;

private:
	UStaticMeshComponent* Lamp(EReflexCue Cue) const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Base;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Post;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Panel;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Frame;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Lamps;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Bezels;

	EReflexCue Cue = EReflexCue::None;
	float Progress = 0.f;
	float FlashLeft = 0.f;
	bool bFlashGood = true;
	float Levels[static_cast<int32>(EReflexCue::Count)] = {};
};

/** The player in the drill: first-person camera and gloves (same look as in the boxing game). */
UCLASS()
class NEXORADRILLS_API ANexoraDrillPawn : public APawn
{
	GENERATED_BODY()

public:
	ANexoraDrillPawn();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void Punch(int32 Hand);
	void Slip(float Direction);
	void SetGuard(bool bUp) { bGuard = bUp; }

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> CameraRig;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Gloves;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Cuffs;

	float RigBaseZ = 75.f;
	float Clock = 0.f;
	float PunchAge[2] = { 10.f, 10.f };
	float SlipAge = 10.f;
	float SlipDir = 1.f;
	bool bGuard = false;
	float GuardBlend = 0.f;
};

/** Keyboard, gamepad and webcam tracking into the drill (same keys as the boxing game). */
UCLASS()
class NEXORADRILLS_API ANexoraReflexPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void SetupInputComponent() override;

private:
	void Move(EReflexCue Move);
	void OnLeft() { Move(EReflexCue::PunchLeft); }
	void OnRight() { Move(EReflexCue::PunchRight); }
	void OnSlipLeft() { Move(EReflexCue::SlipLeft); }
	void OnSlipRight() { Move(EReflexCue::SlipRight); }
	void OnGuard() { Move(EReflexCue::Guard); }
	void OnGuardReleased();
	void OnPause();
	void HandleTracking(const FTrackingMessage& Message);
	void HandleTrackingGuard(bool bUp);

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> Actions;
	TWeakObjectPtr<UPlayerTrackingSubsystem> Tracking;
	FDelegateHandle TrackingHandle, GuardHandle;
};

UCLASS()
class NEXORADRILLS_API ANexoraReflexHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	void NoteResult(const FReflexEvent& Event);

private:
	void Text(const FString& S, float X, float Y, float Scale, const FLinearColor& C, float AlignX = 0.f, bool bLarge = false);

	FString ResultText;
	FLinearColor ResultColor = FLinearColor::White;
	double ResultTime = -100.0;
	float UIScale = 1.f;
};
