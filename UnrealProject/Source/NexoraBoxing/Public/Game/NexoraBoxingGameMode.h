// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "NexoraBoxingGameMode.generated.h"

/**
 * Boxing training session. Starts the fight when play begins.
 *
 * Launch smoke test: run the game with -NexoraSmokeTest. The mode then plays a short
 * scripted fight through the same combat entry points the input uses, takes a
 * screenshot, logs "NEXORA_SMOKE_TEST result=PASS|FAIL ..." and exits with code 0/1.
 */
UCLASS()
class NEXORABOXING_API ANexoraBoxingGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraBoxingGameMode();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void AutoDetectQualityOnFirstRun();
	void EnsureOpponent();
	void SmokeStep(float Elapsed);
	void FinishSmokeTest();

	bool bSmokeTest = false;
	float SmokeElapsed = 0.f;
	double FightStartTime = -1.0;
	float FightTime = 0.f;
	int32 SmokeNextAction = 0;
	bool bScreenshotRequested = false;
	bool bSmokeFinished = false;
	int32 FrameCount = 0;
	double FrameTimeSum = 0.0;
	float WorstFrame = 0.f;
};
