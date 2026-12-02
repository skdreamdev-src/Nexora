// Copyright Nexora project. "Beat Pads": the rig (five pads, closing rings, beat lights) and the game mode.
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillFramework.h"
#include "GameFramework/Actor.h"
#include "Games/BeatPadsModel.h"
#include "NexoraBeatPads.generated.h"

class UAudioComponent;
class UStaticMeshComponent;
class USoundBase;
class USoundWave;

/** Five pads in an arc (left, right, guard on top, slips at the sides); glowing notes fly into a pad and arrive on the beat. Player space: +X ahead, +Y right. */
UCLASS()
class NEXORADRILLS_API ABeatPadsRig : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 RingsPerLane = 4;

	ABeatPadsRig();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void ShowState(const FBeatSnapshot& S, float LookAhead) { Shown = S; ShownLookAhead = LookAhead; }
	void Flash(EBeatLane Lane, EBeatJudge Judge);
	static FLinearColor LaneColor(EBeatLane Lane);
	static FVector PadPosition(EBeatLane Lane);
	static float PadSize(EBeatLane Lane);

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Pads;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Bezels;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Rings;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Structure;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> BeatLights;

	FBeatSnapshot Shown;
	float ShownLookAhead = 1.2f;
	float FlashLeft[5] = {};
	EBeatJudge FlashJudge[5] = {};
};

/** "Beat Pads" (rhythm). Smoke test: a 12-bar chart played by a scripted player with good and missed notes on purpose. */
UCLASS()
class NEXORADRILLS_API ANexoraBeatPadsGameMode : public ANexoraDrillGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraBeatPadsGameMode();
	virtual void FillHud(FNexoraDrillHud& Out) const override;

protected:
	virtual void SetupScene() override;
	virtual void BeginSession() override;
	virtual void OnMove(ENexoraMove Move) override;
	virtual void TickSession(float DeltaSeconds) override;
	virtual EDrillPhase GetPhase() const override { return Model.MakeSnapshot().Phase; }
	virtual float GetPhaseRemaining() const override { return Model.MakeSnapshot().PhaseRemaining; }
	virtual void SetSessionPaused(bool bPaused) override;
	virtual void GetResults(TArray<FText>& OutLines) const override;
	virtual void PlaceCharacter(AActor* Character) override { PlaceCharacterAt(Character, 380.f, -105.f); }
	virtual void SmokeStep(float DeltaSeconds) override;
	virtual bool SmokeWantsShot() const override;
	virtual FString SmokeVerdict() const override;
	virtual FString SmokeSummary() const override;

private:
	void StartMusic();
	void StopMusic();
	void OnPlaybackPercent(const UAudioComponent* Component, const USoundWave* Wave, const float Percent);

	FBeatPadsModel Model;
	UPROPERTY(Transient) TObjectPtr<ABeatPadsRig> Rig;
	UPROPERTY(Transient) TObjectPtr<USoundBase> Track;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Music;
	float AudioSeconds = -1.f;
	FString LastJudge;
	TSet<int32> SmokeDone;
	int32 SmokeSkipped = 0;
	int32 SmokeLate = 0;
};
