// Copyright Nexora project. Engine-independent boxing rules: deterministic and unit-tested.
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Combat/BoxingCombatTypes.h"

/**
 * The fight's rules, with its own clock. It knows nothing about input devices,
 * actors or rendering: callers feed it actions and elapsed time, and read back
 * a snapshot plus a queue of events. Same seed + same calls = same fight.
 */
class NEXORABOXING_API FBoxingCombatModel
{
public:
	explicit FBoxingCombatModel(const FBoxingCombatConfig& InConfig = FBoxingCombatConfig(), int32 InSeed = 1);

	/** Replaces the rules and resets everything to NotStarted. */
	void Reset(const FBoxingCombatConfig& InConfig, int32 InSeed);

	/** Starts (or restarts) a session: countdown, then round 1. */
	void StartSession();

	void Tick(float DeltaSeconds);

	void SetPaused(bool bInPaused);
	bool IsPaused() const { return bPaused; }

	EBoxingRejectReason ThrowPunch(EBoxingHand Hand);
	void SetGuard(bool bActive);
	EBoxingRejectReason Dodge(EBoxingDodgeDirection Direction);

	FBoxingCombatSnapshot MakeSnapshot() const;
	const FBoxingCombatConfig& GetConfig() const { return Config; }
	double GetTime() const { return Now; }

	/** Moves queued events into Out (appending) and clears the queue. */
	void ConsumeEvents(TArray<FBoxingCombatEvent>& Out);

	/** Personality influence on the opponent's choices; clamped to fair ranges. */
	void SetTactics(const FOpponentTactics& InTactics) { Tactics = InTactics.Clamped(); }
	const FOpponentTactics& GetTactics() const { return Tactics; }

	/** Ends the session now (the player asked to stop). Emits SessionFinished. */
	void FinishSession();

	/** Test/debug hook: puts the opponent into a state for a fixed time. */
	void ForceOpponentState(EOpponentCombatState State, float DurationSeconds);

private:
	void EnterPhase(EBoxingSessionPhase NewPhase, float Duration);
	void BeginRound(int32 RoundNumber);
	void EndRound();
	void TickFighting(float Dt);
	void TickOpponent(float Dt);
	void EnterOpponentState(EOpponentCombatState State, float Duration);
	void ChooseNextOpponentAction();
	void StartOpponentAttack();
	void ResolveIncomingStrike();
	void DamageOpponent(float Amount);
	void ResetFighters();
	FBoxingCombatEvent& Emit(EBoxingEventType Type);
	float RandRange(float Min, float Max);

	float IdleDuration();
	float WindUpDuration() const { return Config.OpponentWindUpSeconds * Tactics.WindUp; }

	FBoxingCombatConfig Config;
	FOpponentTactics Tactics;
	bool bEndedEarly = false;
	FRandomStream Random;
	TArray<FBoxingCombatEvent> PendingEvents;

	double Now = 0.0;
	bool bPaused = false;

	EBoxingSessionPhase Phase = EBoxingSessionPhase::NotStarted;
	float PhaseDuration = 0.f;
	float PhaseRemaining = 0.f;
	int32 Round = 0;

	// Player
	float PlayerStamina = 0.f;
	bool bGuard = false;
	double NextPunchTime[2] = { 0.0, 0.0 };
	double NextDodgeTime = 0.0;
	double DodgeEndTime = -1.0;
	EBoxingDodgeDirection LastDodgeDirection = EBoxingDodgeDirection::Left;
	int32 Score = 0;
	int32 Combo = 0;
	int32 BestCombo = 0;
	double LastLandedTime = -1000.0;

	// Opponent
	float OpponentStamina = 0.f;
	EOpponentCombatState OpponentState = EOpponentCombatState::Idle;
	float OpponentStateDuration = 0.f;
	float OpponentStateRemaining = 0.f;
	int32 GuardHitsTaken = 0;
	double LastAttackStartTime = 0.0;

	// Stats
	int32 PunchesThrown = 0;
	int32 PunchesLanded = 0;
	int32 PunchesBlocked = 0;
	int32 CounterHits = 0;
	int32 HitsTaken = 0;
	int32 StrikesBlocked = 0;
	int32 StrikesDodged = 0;
};
