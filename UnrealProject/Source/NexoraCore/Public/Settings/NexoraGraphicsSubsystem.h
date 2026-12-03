// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "NexoraGraphicsSubsystem.generated.h"

class UNexoraUserSettings;

/**
 * Picture quality. Responsive movement matters more than anything in a game you play with your
 * body, so the automatic mode finds the best level this PC runs smoothly: it starts from the kind
 * of graphics card, measures real frames while playing, steps down quickly when they are too slow
 * and up only with plenty of headroom, and remembers the result.
 *
 * Temporal super resolution (the engine's default anti-aliasing) alone cost 80 % of the frame on
 * an integrated GPU (11 instead of 50 FPS), so only the top level uses it.
 */
UCLASS()
class NEXORACORE_API UNexoraGraphicsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 0 low, 1 medium, 2 high, 3 ultra. */
	int32 GetLevel() const { return Level; }
	static FText DescribeSetting(const UNexoraUserSettings& Settings);
	static const TCHAR* LevelName(int32 Level);
	/** First guess from the graphics card, before anything was measured. Pure, for tests. */
	static int32 GuessLevel(const FString& AdapterName, bool bIntegrated, int64 DedicatedVideoMB);

	/** One decision of the automatic mode. Pure, for tests: returns -1, 0 or +1. */
	static int32 Judge(float AverageFrameMs, float BusyMs, int32 Level, int32 HighestAllowed);

private:
	void Apply(int32 NewLevel, const TCHAR* Why);
	void UpdateResolution(bool bForce);
	void OnSettingsChanged();
	bool Tick(float DeltaSeconds);

	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle SettingsHandle;
	int32 Level = -1;
	int32 HighestAllowed = 3;
	bool bAuto = true;
	float ResolutionScaleCut = 1.f; // extra reduction when even the lowest level is slow
	float LastScreenPercentage = 0.f;
	double LastTime = 0.0;
	double SettleUntil = 0.0;
	double SumMs = 0.0;
	double SumBusyMs = 0.0;
	int32 Frames = 0;
	int32 GoodWindows = 0;
};
