// Copyright Nexora project. "Target Range": the rig (rail, fist frames, discs) and the game mode.
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillFramework.h"
#include "GameFramework/Actor.h"
#include "Games/TargetRangeModel.h"
#include "NexoraTargetRange.generated.h"

class UStaticMeshComponent;
class USoundBase;

/** Rail on two posts 1.3 m ahead, a glowing frame in front of each fist, and the discs. Player space: +X ahead, +Y right. */
UCLASS()
class NEXORADRILLS_API ATargetRangeRig : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 PoolSize = 8;
	static constexpr float RailX = 130.f;
	static constexpr float RailZ = 150.f;

	ATargetRangeRig();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void Sync(const TArray<FRangeTarget>& Targets, float ZoneX, float ZoneHalf);
	void Pop(int32 TargetId, float X, bool bGood);
	void FlashFrame(int32 Hand, bool bGood);

private:
	void Paint(int32 Slot, ETargetKind Kind);

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Structure;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> FrameBars;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Discs;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Dots;

	float ZoneXCache = 28.f;
	float ZoneHalfCache = 13.f;
	bool bInZone[2] = { false, false };
	float FrameFlash[2] = { 0.f, 0.f };
	bool bFrameGood[2] = { true, true };
	int32 SlotId[PoolSize];
	ETargetKind SlotKind[PoolSize];
	float SlotX[PoolSize];
	float PopAge[PoolSize];
	bool bPopGood[PoolSize];
};

/** "Target Range" (accuracy). Smoke test: a 30 s round, a scripted player punching each disc near the frame centre and one decoy on purpose. */
UCLASS()
class NEXORADRILLS_API ANexoraTargetRangeGameMode : public ANexoraDrillGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraTargetRangeGameMode();
	virtual void FillHud(FNexoraDrillHud& Out) const override;

protected:
	virtual void SetupScene() override;
	virtual void BeginSession() override;
	virtual void OnMove(ENexoraMove Move) override;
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
	FTargetRangeModel Model;
	UPROPERTY(Transient) TObjectPtr<ATargetRangeRig> Rig;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> HitSounds;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> Whooshes;
	int32 SoundIndex = 0;
	TSet<int32> SmokeTried;
	bool bSmokeDecoyTried = false;
};
