// Copyright Nexora project. "Slip Line": the rig (gantry, swinging bags, the escape-arrow sign) and the game mode.
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillFramework.h"
#include "GameFramework/Actor.h"
#include "Games/SlipLineModel.h"
#include "NexoraSlipLine.generated.h"

class UStaticMeshComponent;
class USoundBase;

/** An overhead gantry with three lanes; padded bags on cables swing in toward the player. Player space: +X ahead, +Y right. */
UCLASS()
class NEXORADRILLS_API ASlipLineRig : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 PoolSize = 6;

	ASlipLineRig();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void Sync(const TArray<FIncomingBag>& Bags);
	void Resolve(int32 BagId, ESlipEventType Result);
	static float LaneY(EBagLane Lane) { return Lane == EBagLane::Left ? -24.f : Lane == EBagLane::Right ? 24.f : 0.f; }

private:
	void Paint(int32 Slot, bool bHeavy);
	void Arrow(int32 Direction, float Level, bool bHeavy);

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Structure;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> BagBodies;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> BagBands;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Cables;
	/** Floor arrows: left shaft, left head, right shaft, right head, heavy marker. */
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Arrows;

	float Clock = 0.f;
	int32 SlotId[PoolSize];
	bool SlotHeavy[PoolSize];
	FVector SlotPos[PoolSize];
	float AfterAge[PoolSize];
	ESlipEventType AfterResult[PoolSize];
	EBagLane SlotLane[PoolSize];
};

/** "Slip Line" (footwork). Smoke test: a 30 s round; the scripted player slips or guards each bag and takes one hit on purpose. */
UCLASS()
class NEXORADRILLS_API ANexoraSlipLineGameMode : public ANexoraDrillGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraSlipLineGameMode();
	virtual void FillHud(FNexoraDrillHud& Out) const override;

protected:
	virtual void SetupScene() override;
	virtual void BeginSession() override;
	virtual void OnMove(ENexoraMove Move) override;
	virtual void OnGuard(bool bUp) override { Model.SetGuard(bUp); }
	virtual void TickSession(float DeltaSeconds) override;
	virtual EDrillPhase GetPhase() const override { return Model.MakeSnapshot().Phase; }
	virtual float GetPhaseRemaining() const override { return Model.MakeSnapshot().PhaseRemaining; }
	virtual void SetSessionPaused(bool bPaused) override { Model.SetPaused(bPaused); }
	virtual void GetResults(TArray<FText>& OutLines) const override;
	virtual void SmokeStep(float DeltaSeconds) override;
	virtual bool SmokeWantsShot() const override;
	virtual FString SmokeVerdict() const override;
	virtual FString SmokeSummary() const override;

private:
	FSlipLineModel Model;
	UPROPERTY(Transient) TObjectPtr<ASlipLineRig> Rig;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> Whooshes;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> HitSounds;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> BlockSounds;
	int32 SoundIndex = 0;
	float RedFlash = 0.f;
	TSet<int32> SmokeHandled;
	int32 SmokeLight = 0;
	int32 SmokeCenterDir = 1;
	int32 SmokeGuardBag = -1;
};
