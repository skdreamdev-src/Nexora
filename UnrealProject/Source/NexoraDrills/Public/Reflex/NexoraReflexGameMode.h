// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Reflex/ReflexDrillModel.h"
#include "NexoraReflexGameMode.generated.h"

class ANexoraReflexBoard;
class USoundBase;

/**
 * "Reflex Lights" in the gym: the board stands in the ring, the opponent steps back to his
 * corner, 60 seconds of cues. Menus (pause, results, hub) come from the shared front end.
 *
 * Smoke test: -NexoraDrillSmoke plays a 20 s drill with a scripted "player" answering each
 * cue after 350 ms (one in ten answers deliberately wrong), checks scoring, the board and
 * the results screen, saves Saved/Smoke/NexoraDrill_*.png and exits 0 on PASS.
 */
UCLASS()
class NEXORADRILLS_API ANexoraReflexGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraReflexGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void StartDrill();
	void Act(EReflexCue Move);
	void ShowPauseMenu();
	FReflexSnapshot GetSnapshot() const { return Model.MakeSnapshot(); }

private:
	void ShowResults();
	void HandleEvent(const FReflexEvent& Event);
	void PlayCue(USoundBase* Sound, float Volume = 1.f, float Pitch = 1.f);
	void SmokeStep(float DeltaSeconds);
	void FinishSmoke(const FString& Failure);

	FReflexDrillModel Model;
	UPROPERTY(Transient) TObjectPtr<ANexoraReflexBoard> Board;
	UPROPERTY(Transient) TObjectPtr<USoundBase> TickSound;
	UPROPERTY(Transient) TObjectPtr<USoundBase> BackSound;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> HitSounds;
	UPROPERTY(Transient) TObjectPtr<USoundBase> BellStart;
	UPROPERTY(Transient) TObjectPtr<USoundBase> BellEnd;
	FTimerHandle ResultsTimer;
	int32 HitSoundIndex = 0;

	bool bSmoke = false;
	bool bSmokeDone = false;
	double SmokeStart = -1.0;
	float SmokeCueAge = -1.f;
	int32 SmokeAnswers = 0;
	bool bSmokeShotBoard = false;
	double SmokeResultsTime = -1.0;
	int32 SmokeStage = 0;
	bool bSmokeLitSeen = false;
};
