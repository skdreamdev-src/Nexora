// Copyright Nexora project. "Goalkeeper": the rig (ball machine, ball, field lines) and the game mode.
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillFramework.h"
#include "GameFramework/Actor.h"
#include "Games/GoalkeeperModel.h"
#include "NexoraGoalkeeper.generated.h"

class UStaticMeshComponent;
class USoundBase;

/** A ball machine 4.4 m ahead with three aim lamps, the ball, and penalty-box lines on the floor. Player space: +X ahead, +Y right. */
UCLASS()
class NEXORADRILLS_API AGoalRig : public AActor
{
	GENERATED_BODY()

public:
	AGoalRig();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void ShowState(const FKeeperSnapshot& S);
	static FVector TargetFor(EShotAim Aim);

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Machine;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Barrel;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> AimLamps;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Ball;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Lines;

	FKeeperSnapshot Shown;
	float Clock = 0.f;
};

/** "Goalkeeper" (sports skill). Smoke test: ten shots; the scripted keeper reacts 0.3 s after each kick, dives the wrong way once and stands still once. */
UCLASS()
class NEXORADRILLS_API ANexoraGoalkeeperGameMode : public ANexoraDrillGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraGoalkeeperGameMode();
	virtual void FillHud(FNexoraDrillHud& Out) const override;

protected:
	virtual void SetupScene() override;
	virtual void BeginSession() override;
	virtual void OnMove(ENexoraMove Move) override { Model.Act(Move); }
	virtual void TickSession(float DeltaSeconds) override;
	virtual EDrillPhase GetPhase() const override { return Model.MakeSnapshot().Phase; }
	virtual float GetPhaseRemaining() const override { return Model.MakeSnapshot().PhaseRemaining; }
	virtual void SetSessionPaused(bool bPaused) override { Model.SetPaused(bPaused); }
	virtual void GetResults(TArray<FText>& OutLines) const override;
	virtual void PlaceCharacter(AActor* Character) override { PlaceCharacterAt(Character, 420.f, -150.f); }
	virtual void SmokeStep(float DeltaSeconds) override;
	virtual bool SmokeWantsShot() const override;
	virtual FString SmokeVerdict() const override;
	virtual FString SmokeSummary() const override;

private:
	FGoalkeeperModel Model;
	UPROPERTY(Transient) TObjectPtr<AGoalRig> Rig;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundKick;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundWhistle;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> SaveSounds;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> Whooshes;
	int32 SoundIndex = 0;
	int32 SmokeActedShot = -1;
};
