// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Combat/BoxingCombatTypes.h"
#include "NexoraOpponentBoxer.generated.h"

class UStaticMeshComponent;
class UBoxingCombatSubsystem;

/**
 * Placeholder opponent (Phase C): a stylised mannequin built from basic shapes and
 * animated procedurally from the combat state. Phase F replaces it with a rigged
 * character and authored animations; the combat interface stays the same.
 * Actor origin = between the feet; the boxer faces its +X axis.
 */
UCLASS()
class NEXORABOXING_API ANexoraOpponentBoxer : public AActor
{
	GENERATED_BODY()

public:
	ANexoraOpponentBoxer();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FLinearColor SkinColor = FLinearColor(0.40f, 0.24f, 0.16f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FLinearColor GloveColor = FLinearColor(0.02f, 0.09f, 0.55f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FLinearColor ShortsColor = FLinearColor(0.03f, 0.05f, 0.25f);

	/** Turn to face the player every frame. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Behaviour")
	bool bFacePlayer = true;

private:
	UFUNCTION()
	void HandleCombatEvent(const FBoxingCombatEvent& Event);

	void ApplyLook(float HitFlash, float WindUpGlow);
	void UpdatePose(float DeltaSeconds, const FBoxingCombatSnapshot& Snapshot);
	void PlaceArm(int32 Side, const FTransform& BodyToActor, const FVector& GloveTarget, float FistRoll);
	FVector PlayerHeadLocal() const;

	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> BodyPivot; // at the pelvis
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Shorts;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Waistband;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Torso;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Chest;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Neck;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> HeadPivot;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Head;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Hair;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Eyes;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Thighs;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Shins;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Shoes;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> UpperArms;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Forearms;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Gloves;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Cuffs;

	TWeakObjectPtr<UBoxingCombatSubsystem> Combat;

	// Animation state
	float Clock = 0.f;
	FVector GloveCurrent[2];
	FVector BodyOffset = FVector::ZeroVector;
	FRotator BodyLean = FRotator::ZeroRotator;
	float HitReact = 0.f;      // 1 on a landed punch, decays
	float HitSide = 1.f;       // which way the head snaps
	float BlockReact = 0.f;
	float StrikeHand = 1.f;    // +1 right hand, -1 left hand for the current attack
	float LastFlash = -1.f;
	float LastGlow = -1.f;
};
