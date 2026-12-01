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
 *
 * Tracking smoke test: -NexoraTrackingSmoke (driven by Scripts/run_tracking_smoke_test.ps1).
 * No scripted input: the fight is played by the real Python tracker over UDP. The mode
 * logs "NEXORA_TRACKING_SMOKE ready" once the round runs; the script then streams one
 * synthetic session, pauses longer than the 2 s connection timeout and starts a second
 * session. The mode passes when both sessions reached the fight through
 * UPlayerTrackingSubsystem and the controller, with nothing rejected.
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
	void TrackingSmokeStep();
	void FinishTrackingSmokeTest();
	void CheckSmokeScene(TArray<FString>& Failures) const;
	void CaptureOpponentStates();
	FString FrameStats() const;

	bool bSmokeTest = false;
	bool bTrackingSmoke = false;
	double TrackingReadyTime = -1.0;
	double TrackingShotTime = -1.0;
	int32 PunchesAtReconnect = -1;
	float SmokeElapsed = 0.f;
	double FightStartTime = -1.0;
	float FightTime = 0.f;
	int32 SmokeNextAction = 0;
	bool bScreenshotRequested = false;
	double ScreenshotWaitStart = -1.0;
	double ScreenshotTime = -1.0;
	TArray<FString> CapturedStates;
	bool bSmokeFinished = false;
	int32 FrameCount = 0;
	double FrameTimeSum = 0.0;
	float WorstFrame = 0.f;
	double LastTickRealTime = -1.0;
};
