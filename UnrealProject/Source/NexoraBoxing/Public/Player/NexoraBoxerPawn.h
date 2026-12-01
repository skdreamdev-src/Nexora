// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Combat/BoxingCombatTypes.h"
#include "NexoraBoxerPawn.generated.h"

class UCameraComponent;
class UStaticMeshComponent;
class UBoxingCombatSubsystem;

/**
 * First-person boxer: a camera at eye height with two gloves in view. It does not
 * walk; punches, guard and dodges come from UBoxingCombatSubsystem events, so the
 * same visuals serve keyboard, gamepad and webcam input.
 */
UCLASS()
class NEXORABOXING_API ANexoraBoxerPawn : public APawn
{
	GENERATED_BODY()

public:
	ANexoraBoxerPawn();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Eye height above the surface the pawn stands on, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boxer", meta = (ClampMin = "120", ClampMax = "210"))
	float EyeHeight = 165.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boxer")
	FLinearColor GloveColor = FLinearColor(0.55f, 0.02f, 0.02f);

	/** 0..1 red-flash strength for the HUD after taking a hit. */
	float GetHitFlash() const { return HitShake; }

private:
	UFUNCTION()
	void HandleCombatEvent(const FBoxingCombatEvent& Event);

	void SnapToFloor();
	void UpdateGloves(float DeltaSeconds, const FBoxingCombatSnapshot& Snapshot);

	UPROPERTY(VisibleAnywhere, Category = "Boxer") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Boxer") TObjectPtr<USceneComponent> CameraRig;
	UPROPERTY(VisibleAnywhere, Category = "Boxer") TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere, Category = "Boxer") TArray<TObjectPtr<UStaticMeshComponent>> Gloves;
	UPROPERTY(VisibleAnywhere, Category = "Boxer") TArray<TObjectPtr<UStaticMeshComponent>> Cuffs;
	UPROPERTY(VisibleAnywhere, Category = "Boxer") TArray<TObjectPtr<UStaticMeshComponent>> Forearms;

	TWeakObjectPtr<UBoxingCombatSubsystem> Combat;

	float Clock = 0.f;
	float RigBaseZ = 0.f;
	float PunchAge[2] = { 10.f, 10.f }; // seconds since each hand last punched
	float RejectAge[2] = { 10.f, 10.f };
	float GuardBlend = 0.f;
	float HitShake = 0.f;
	float BlockShake = 0.f;
	FVector GloveCurrent[2];
};
