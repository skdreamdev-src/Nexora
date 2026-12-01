// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillFramework.h"
#include "Reflex/ReflexDrillModel.h"
#include "NexoraReflexGameMode.generated.h"

class ANexoraReflexBoard;
class USoundBase;

/**
 * "Reflex Lights" (reaction): the board stands in the ring, the opponent steps back to his
 * corner, 60 seconds of cues. Smoke test: a 20 s drill with a scripted player answering each
 * cue after 350 ms (one in ten answers deliberately wrong).
 */
UCLASS()
class NEXORADRILLS_API ANexoraReflexGameMode : public ANexoraDrillGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraReflexGameMode();
	virtual void FillHud(FNexoraDrillHud& Out) const override;
	FReflexSnapshot GetSnapshot() const { return Model.MakeSnapshot(); }

protected:
	virtual void SetupScene() override;
	virtual void BeginSession() override;
	virtual void OnMove(ENexoraMove Move) override;
	virtual void TickSession(float DeltaSeconds) override;
	virtual EDrillPhase GetPhase() const override;
	virtual float GetPhaseRemaining() const override;
	virtual void SetSessionPaused(bool bPaused) override { Model.SetPaused(bPaused); }
	virtual void GetResults(TArray<FText>& OutLines) const override;
	virtual void SmokeStep(float DeltaSeconds) override;
	virtual bool SmokeWantsShot() const override;
	virtual FString SmokeVerdict() const override;
	virtual FString SmokeSummary() const override;

private:
	void HandleEvent(const FReflexEvent& Event);

	FReflexDrillModel Model;
	UPROPERTY(Transient) TObjectPtr<ANexoraReflexBoard> Board;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> HitSounds;
	int32 HitSoundIndex = 0;

	float SmokeCueAge = -1.f;
	int32 SmokeAnswers = 0;
	bool bSmokeLitSeen = false;
};
