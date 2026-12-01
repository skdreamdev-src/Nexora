// Copyright Nexora project. "Target Range" (accuracy): discs slide along a rail in front of the
// player, through a frame in front of each fist. Punch with that hand while a disc is inside its
// frame; the nearer the centre, the more points. Gold discs score double; red decoys must be let
// through. Engine-independent and deterministic per seed (Nexora.Games.TargetRange.*).
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillTypes.h"
#include "Math/RandomStream.h"

enum class ETargetKind : uint8 { Normal, Gold, Decoy };

struct NEXORADRILLS_API FRangeTarget
{
	int32 Id = 0;
	/** Position along the rail in cm; negative is the player's left. */
	float X = 0.f;
	/** cm/s; the sign is the direction. */
	float Speed = 0.f;
	ETargetKind Kind = ETargetKind::Normal;
};

enum class ERangeEventType : uint8 { Go, Spawned, Hit, DecoyHit, Whiff, Escaped, Finished };

struct NEXORADRILLS_API FRangeEvent
{
	ERangeEventType Type = ERangeEventType::Spawned;
	int32 TargetId = -1;
	ETargetKind Kind = ETargetKind::Normal;
	/** 0 left, 1 right. */
	int32 Hand = 0;
	float X = 0.f;
	/** 0..1, 1 = dead centre of the frame. */
	float Accuracy = 0.f;
	int32 Points = 0;
};

struct NEXORADRILLS_API FRangeConfig
{
	float CountdownSeconds = 3.f;
	float SessionSeconds = 45.f;
	/** Frame centres at -ZoneX (left fist) and +ZoneX (right fist); a disc counts within ZoneHalf. */
	float ZoneX = 28.f;
	float ZoneHalf = 13.f;
	/** Discs enter and leave at +-Extent. */
	float Extent = 150.f;
	float StartGap = 1.4f;
	float EndGap = 0.75f;
	float StartSpeed = 70.f;
	float EndSpeed = 150.f;
	float DecoyChance = 0.18f;
	float GoldChance = 0.1f;
	int32 MaxTargets = 4;
	int32 BasePoints = 100;
	int32 StreakBonus = 10;
	int32 DecoyPenalty = 75;
	/** Accuracy at or above this is "perfect". */
	float PerfectAccuracy = 0.75f;
	/** Off: discs only come from AddTarget (tests). */
	bool bAutoSpawn = true;
};

struct NEXORADRILLS_API FRangeSnapshot
{
	EDrillPhase Phase = EDrillPhase::Ready;
	bool bPaused = false;
	float PhaseRemaining = 0.f;
	int32 Score = 0;
	int32 Hits = 0;
	int32 Perfect = 0;
	int32 GoldHits = 0;
	int32 Whiffs = 0;
	int32 Escaped = 0;
	int32 DecoyHits = 0;
	int32 DecoysAvoided = 0;
	int32 Streak = 0;
	int32 BestStreak = 0;
	float AverageAccuracy = 0.f;
	TArray<FRangeTarget> Targets;
};

class NEXORADRILLS_API FTargetRangeModel
{
public:
	explicit FTargetRangeModel(const FRangeConfig& InConfig = FRangeConfig(), int32 Seed = 1) { Reset(InConfig, Seed); }

	void Reset(const FRangeConfig& InConfig, int32 Seed);
	void Start();
	void Tick(float DeltaSeconds);
	/** 0 left fist, 1 right fist. */
	void Punch(int32 Hand);
	void SetPaused(bool bPaused) { Session.bPaused = bPaused && Session.Phase != EDrillPhase::Finished; }
	void Finish();
	/** Places a disc directly (tests). */
	int32 AddTarget(float X, float Speed, ETargetKind Kind);

	FRangeSnapshot MakeSnapshot() const;
	void ConsumeEvents(TArray<FRangeEvent>& Out) { Out.Append(Events); Events.Reset(); }
	const FRangeConfig& GetConfig() const { return Config; }
	float ZoneCentre(int32 Hand) const { return Hand == 0 ? -Config.ZoneX : Config.ZoneX; }

private:
	void Spawn();
	FRangeEvent& Emit(ERangeEventType Type);

	FRangeConfig Config;
	FRandomStream Random;
	FDrillSession Session;
	TArray<FRangeEvent> Events;
	TArray<FRangeTarget> Targets;
	float SpawnIn = 0.f;
	int32 NextId = 1;
	int32 DecoysInRow = 0;
	int32 Score = 0, Hits = 0, Perfect = 0, GoldHits = 0, Whiffs = 0, Escaped = 0, DecoyHits = 0, DecoysAvoided = 0, Streak = 0, BestStreak = 0;
	double AccuracySum = 0.0;
};
