// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "NexoraFollowTest.generated.h"

struct FTrackingMessage;

/**
 * -NexoraFollowSmoke=<seconds>: the end-to-end camera test (Scripts/run_follow_test.ps1). The real
 * tracker watches a video of a player while a game (chosen with -NexoraHubLaunch) is running. Once
 * the arms are followed, the test runs that long without any scripted input, saves screenshots
 * (Saved/Smoke/NexoraFollow_<Activity>_<n>.png), counts what arrived, writes
 * NEXORA_FOLLOW_SMOKE result=... to Saved/Smoke/SmokeResults.txt and exits 0 / 1.
 * -NexoraPoseLog additionally records every drawn glove for the accuracy check.
 */
UCLASS()
class NEXORACORE_API UNexoraFollowTest : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	bool Tick(float DeltaSeconds);
	void HandleEvent(const FTrackingMessage& Message);
	void Finish(const FString& Failure);

	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle EventHandle;
	float Seconds = 20.f;
	double Started = 0.0;
	double Ready = -1.0;
	double LastTime = 0.0;
	int32 Frames = 0;
	int32 LiveFrames = 0;
	double SumMs = 0.0;
	double WorstMs = 0.0;
	double SumAgeMs = 0.0;
	int32 PosesAtReady = 0;
	int32 Shots = 0;
	int32 Counts[8] = {};
	bool bDone = false;
};
