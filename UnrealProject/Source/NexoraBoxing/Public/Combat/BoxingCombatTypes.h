// Copyright Nexora project. Shared types for the boxing combat rules.
#pragma once

#include "CoreMinimal.h"
#include "BoxingCombatTypes.generated.h"

UENUM(BlueprintType)
enum class EBoxingHand : uint8
{
	Left,
	Right
};

UENUM(BlueprintType)
enum class EBoxingDodgeDirection : uint8
{
	Left,
	Right
};

UENUM(BlueprintType)
enum class EBoxingSessionPhase : uint8
{
	NotStarted,
	Countdown,
	Fighting,
	RoundBreak,
	Finished
};

UENUM(BlueprintType)
enum class EOpponentCombatState : uint8
{
	Idle,
	Guarding,
	WindUp,      // telegraphing a strike: the player can block, dodge or counter
	Striking,
	Recovering,  // open after a strike or an interrupted wind-up
	Stunned
};

UENUM(BlueprintType)
enum class EBoxingRejectReason : uint8
{
	None,
	NotFighting,
	Paused,
	Cooldown,
	Stamina
};

UENUM(BlueprintType)
enum class EBoxingEventType : uint8
{
	// Player offence
	PunchLanded,
	PunchCounter,      // landed while the opponent was winding up or recovering
	PunchBlocked,
	PunchRejected,
	// Player defence
	GuardChanged,
	DodgeStarted,
	DodgeRejected,
	// Opponent offence, resolved when the wind-up ends
	OpponentWindUp,
	PlayerHit,
	PlayerBlocked,
	PlayerDodged,
	// Opponent condition
	OpponentGuardBroken,
	OpponentStunned,
	OpponentRecovered,
	// Session flow
	CountdownStarted,
	RoundStarted,
	RoundEnded,
	SessionFinished,
	PauseChanged
};

/** Tunable combat rules. Defaults are first-pass values; tune with playtests. */
USTRUCT(BlueprintType)
struct NEXORABOXING_API FBoxingCombatConfig
{
	GENERATED_BODY()

	// ----- Session flow
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session", meta = (ClampMin = "0"))
	float CountdownSeconds = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session", meta = (ClampMin = "1"))
	float RoundDurationSeconds = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session", meta = (ClampMin = "1"))
	int32 RoundCount = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Session", meta = (ClampMin = "0"))
	float BreakDurationSeconds = 20.f;

	// ----- Player
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0"))
	float PunchCooldownSeconds = 0.25f; // per hand

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0"))
	float DodgeCooldownSeconds = 0.6f; // shared by both directions

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0.05"))
	float DodgeDurationSeconds = 0.45f; // window in which an incoming strike misses

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "1"))
	float PlayerMaxStamina = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0"))
	float PunchStaminaCost = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0"))
	float StaminaRegenPerSecond = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0", ClampMax = "1"))
	float GuardStaminaRegenMultiplier = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0"))
	float BreakStaminaRegenPerSecond = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0"))
	float IncomingHitStaminaLoss = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player", meta = (ClampMin = "0"))
	float GuardedHitStaminaLoss = 4.f;

	// ----- Opponent
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "1"))
	float OpponentMaxStamina = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0"))
	float HitDamage = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0"))
	float CounterDamage = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0"))
	float OpponentStaminaRegenPerSecond = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.1"))
	float StunDurationSeconds = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05", ClampMax = "1"))
	float StunRecoverStaminaFraction = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05"))
	float OpponentIdleMinSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05"))
	float OpponentIdleMaxSeconds = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0", ClampMax = "1"))
	float OpponentAttackChance = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0", ClampMax = "1"))
	float OpponentGuardChance = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05"))
	float OpponentGuardMinSeconds = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05"))
	float OpponentGuardMaxSeconds = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.1"))
	float OpponentWindUpSeconds = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.01"))
	float OpponentStrikeSeconds = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05"))
	float OpponentRecoverSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05"))
	float InterruptedRecoverSeconds = 0.9f;

	/** Last fraction of a wind-up in which a punch counters (and interrupts) it; earlier punches are covered. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.05", ClampMax = "1"))
	float CounterWindowFraction = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0", ClampMax = "1"))
	float OpponentReactGuardChance = 0.3f;

	/** Chance to attack straight out of a guard instead of resetting to idle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0", ClampMax = "1"))
	float OpponentRetaliateChance = 0.5f;

	/** The opponent always starts an attack within this time, so constant punching cannot suppress it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "0.5"))
	float MaxAttackGapSeconds = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Opponent", meta = (ClampMin = "1"))
	int32 GuardBreakHits = 4;

	// ----- Scoring
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scoring")
	int32 HitPoints = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scoring")
	int32 CounterPoints = 25;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scoring")
	int32 BlockedPoints = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scoring")
	int32 DodgePoints = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scoring")
	int32 ComboBonusPerHit = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scoring", meta = (ClampMin = "0.1"))
	float ComboWindowSeconds = 1.2f;
};

/**
 * Bounded adjustments to the opponent's behaviour, from his personality (Phase H) and from
 * validated dialogue actions. Each value scales one rule of FBoxingCombatConfig and is
 * clamped to a fair range by Clamped(): the telegraph (wind-up) is never shortened, so the
 * player always gets at least the configured time to react.
 */
USTRUCT(BlueprintType)
struct NEXORABOXING_API FOpponentTactics
{
	GENERATED_BODY()

	/** OpponentAttackChance scale, 0.8..1.3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactics") float AttackChance = 1.f;
	/** OpponentGuardChance scale, 0.7..1.4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactics") float GuardChance = 1.f;
	/** Idle-time scale (lower = busier), 0.8..1.25. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactics") float IdleTime = 1.f;
	/** Wind-up (telegraph) scale, 1.0..1.2: never faster than the configured telegraph. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactics") float WindUp = 1.f;
	/** MaxAttackGapSeconds scale, 0.85..1.2. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactics") float AttackGap = 1.f;
	/** OpponentRetaliateChance scale, 0.8..1.3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactics") float Retaliate = 1.f;

	FOpponentTactics Clamped() const
	{
		FOpponentTactics T;
		T.AttackChance = FMath::Clamp(AttackChance, 0.8f, 1.3f);
		T.GuardChance = FMath::Clamp(GuardChance, 0.7f, 1.4f);
		T.IdleTime = FMath::Clamp(IdleTime, 0.8f, 1.25f);
		T.WindUp = FMath::Clamp(WindUp, 1.f, 1.2f);
		T.AttackGap = FMath::Clamp(AttackGap, 0.85f, 1.2f);
		T.Retaliate = FMath::Clamp(Retaliate, 0.8f, 1.3f);
		return T;
	}
};

/** One thing that happened in the fight, for visuals, audio, HUD and dialogue context. */
USTRUCT(BlueprintType)
struct NEXORABOXING_API FBoxingCombatEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	EBoxingEventType Type = EBoxingEventType::PunchLanded;

	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	EBoxingHand Hand = EBoxingHand::Left;

	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	EBoxingDodgeDirection DodgeDirection = EBoxingDodgeDirection::Left;

	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	EBoxingRejectReason RejectReason = EBoxingRejectReason::None;

	/** Guard state for GuardChanged, pause state for PauseChanged. */
	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	bool bFlag = false;

	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	int32 Points = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	int32 Combo = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	int32 Round = 0;

	/** Combat clock in seconds (pauses with the fight). */
	UPROPERTY(BlueprintReadOnly, Category = "Combat")
	double TimeSeconds = 0.0;
};

/** Read-only view of the fight for HUD, visuals and tests. */
USTRUCT(BlueprintType)
struct NEXORABOXING_API FBoxingCombatSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Combat") EBoxingSessionPhase Phase = EBoxingSessionPhase::NotStarted;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") bool bPaused = false;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") int32 Round = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") int32 RoundCount = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") float PhaseTimeRemaining = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") double TimeSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Combat") int32 Score = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") int32 Combo = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") int32 BestCombo = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Combat") float PlayerStamina = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") float PlayerMaxStamina = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") bool bGuardActive = false;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") bool bDodging = false;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") EBoxingDodgeDirection DodgeDirection = EBoxingDodgeDirection::Left;
	/** 0..1 progress through the current dodge, 0 when not dodging. */
	UPROPERTY(BlueprintReadOnly, Category = "Combat") float DodgeProgress = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Combat") float OpponentStamina = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") float OpponentMaxStamina = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") EOpponentCombatState OpponentState = EOpponentCombatState::Idle;
	/** 0..1 progress through the opponent's current state. */
	UPROPERTY(BlueprintReadOnly, Category = "Combat") float OpponentStateProgress = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Stats") int32 PunchesThrown = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Stats") int32 PunchesLanded = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Stats") int32 PunchesBlocked = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Stats") int32 CounterHits = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Stats") int32 HitsTaken = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Stats") int32 StrikesBlocked = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Stats") int32 StrikesDodged = 0;

	/** Opponent tactics in effect (personality influence), already clamped. */
	UPROPERTY(BlueprintReadOnly, Category = "Combat") FOpponentTactics Tactics;
	/** Current wind-up (telegraph) length in seconds. */
	UPROPERTY(BlueprintReadOnly, Category = "Combat") float OpponentWindUpSeconds = 0.f;
	/** Rounds the session was ended early by the player (voice "end session"). */
	UPROPERTY(BlueprintReadOnly, Category = "Combat") bool bEndedEarly = false;
};
