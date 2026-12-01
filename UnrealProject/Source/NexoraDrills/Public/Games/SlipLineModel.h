// Copyright Nexora project. "Slip Line" (footwork and dodging): padded bags swing in along three
// lanes. A bag aimed at your left side is slipped to the right, one aimed at your right side to the
// left, one at your head either way; red heavy bags are too wide to slip and must be met with the
// guard. A slip protects for half a second. Three lives. (Nothing touches the player: the bags
// are virtual.) Engine-independent and deterministic per seed (Nexora.Games.SlipLine.*).
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillTypes.h"
#include "Math/RandomStream.h"

enum class EBagLane : uint8 { Left, Center, Right };

struct NEXORADRILLS_API FIncomingBag
{
	int32 Id = 0;
	EBagLane Lane = EBagLane::Center;
	bool bHeavy = false;
	/** Seconds until it reaches the player. */
	float TimeToImpact = 1.f;
	/** Its whole approach time (for drawing it at the right distance). */
	float Approach = 1.f;
};

enum class ESlipEventType : uint8 { Go, Spawned, Dodged, Blocked, Hit, Finished };

struct NEXORADRILLS_API FSlipEvent
{
	ESlipEventType Type = ESlipEventType::Spawned;
	int32 BagId = -1;
	EBagLane Lane = EBagLane::Center;
	bool bHeavy = false;
	int32 Points = 0;
	int32 Lives = 0;
};

struct NEXORADRILLS_API FSlipConfig
{
	float CountdownSeconds = 3.f;
	float SessionSeconds = 75.f;
	int32 Lives = 3;
	float StartGap = 1.7f;
	float EndGap = 0.85f;
	float StartApproach = 1.7f;
	float EndApproach = 0.95f;
	float HeavyChance = 0.2f;
	/** A slip protects against impacts this long after it started. */
	float SlipWindow = 0.5f;
	/** Impacts are at least this far apart. */
	float MinImpactSpacing = 0.6f;
	int32 DodgePoints = 100;
	int32 BlockPoints = 150;
	int32 StreakBonus = 10;
	/** Off: bags only come from AddBag (tests). */
	bool bAutoSpawn = true;
};

struct NEXORADRILLS_API FSlipSnapshot
{
	EDrillPhase Phase = EDrillPhase::Ready;
	bool bPaused = false;
	float PhaseRemaining = 0.f;
	float Elapsed = 0.f;
	int32 Score = 0;
	int32 Lives = 0;
	int32 Dodged = 0;
	int32 Blocked = 0;
	int32 Hits = 0;
	int32 Streak = 0;
	int32 BestStreak = 0;
	bool bGuard = false;
	TArray<FIncomingBag> Bags;
};

class NEXORADRILLS_API FSlipLineModel
{
public:
	explicit FSlipLineModel(const FSlipConfig& InConfig = FSlipConfig(), int32 Seed = 1) { Reset(InConfig, Seed); }

	void Reset(const FSlipConfig& InConfig, int32 Seed);
	void Start();
	void Tick(float DeltaSeconds);
	/** -1 slip left, +1 slip right. */
	void Slip(int32 Direction);
	void SetGuard(bool bUp) { bGuard = bUp; }
	void SetPaused(bool bPaused) { Session.bPaused = bPaused && Session.Phase != EDrillPhase::Finished; }
	void Finish();
	/** Places a bag directly (tests). */
	int32 AddBag(EBagLane Lane, bool bHeavy, float TimeToImpact);

	FSlipSnapshot MakeSnapshot() const;
	void ConsumeEvents(TArray<FSlipEvent>& Out) { Out.Append(Events); Events.Reset(); }
	const FSlipConfig& GetConfig() const { return Config; }

	/** The way to slip for a bag in this lane: +1 right, -1 left, 0 either. */
	static int32 EscapeDirection(EBagLane Lane) { return Lane == EBagLane::Left ? 1 : Lane == EBagLane::Right ? -1 : 0; }

private:
	void Spawn();
	void Impact(const FIncomingBag& Bag);
	FSlipEvent& Emit(ESlipEventType Type);

	FSlipConfig Config;
	FRandomStream Random;
	FDrillSession Session;
	TArray<FSlipEvent> Events;
	TArray<FIncomingBag> Bags;
	float SpawnIn = 0.f;
	float LastImpactAt = -10.f;
	float LastSlipAt = -100.f;
	int32 LastSlipDir = 0;
	bool bGuard = false;
	int32 NextId = 1;
	EBagLane LastLane = EBagLane::Center;
	int32 SameLaneRun = 0;
	int32 Score = 0, Lives = 3, Dodged = 0, Blocked = 0, Hits = 0, Streak = 0, BestStreak = 0;
};
