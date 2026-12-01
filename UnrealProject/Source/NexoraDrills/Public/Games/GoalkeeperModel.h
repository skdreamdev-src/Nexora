// Copyright Nexora project. "Goalkeeper" (sports-inspired skill): a ball machine shoots ten
// penalties at the player's goal. A lamp on the machine shows where it is aiming just before it
// kicks; once the ball is in the air, dive to that side (left / right punch or slip) or catch a
// high ball in the middle (guard). The first move after the kick counts; moving before the kick
// does nothing. Faster saves score more. Engine-independent, deterministic per seed
// (Nexora.Games.Goalkeeper.*).
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillTypes.h"
#include "Math/RandomStream.h"

enum class EShotAim : uint8 { Left, Center, Right };
enum class EShotStage : uint8 { Waiting, Aiming, Flying };
enum class EKeeperEventType : uint8 { Go, Aiming, Kick, Saved, Goal, Early, Finished };

struct NEXORADRILLS_API FKeeperEvent
{
	EKeeperEventType Type = EKeeperEventType::Kick;
	int32 Shot = 0;
	EShotAim Aim = EShotAim::Center;
	EShotAim Dive = EShotAim::Center;
	/** Goal because nothing was done in time (else: the wrong way). */
	bool bTooLate = false;
	int32 Points = 0;
	float ReactionMs = 0.f;
};

struct NEXORADRILLS_API FKeeperConfig
{
	float CountdownSeconds = 3.f;
	int32 Shots = 10;
	/** How long the aim lamp shows before the kick: from the first to the last shot. */
	float AimStart = 0.9f;
	float AimEnd = 0.5f;
	/** Ball flight time, first to last shot. */
	float FlightStart = 1.15f;
	float FlightEnd = 0.7f;
	/** Pause after each shot. */
	float WaitSeconds = 1.4f;
	int32 SavePoints = 100;
	int32 QuickBonus = 50;
	int32 StreakBonus = 10;
};

struct NEXORADRILLS_API FKeeperSnapshot
{
	EDrillPhase Phase = EDrillPhase::Ready;
	bool bPaused = false;
	float PhaseRemaining = 0.f;
	int32 Shot = 0;
	EShotStage Stage = EShotStage::Waiting;
	float StageTime = 0.f;
	float StageDuration = 0.f;
	EShotAim Aim = EShotAim::Center;
	int32 Saves = 0;
	int32 Goals = 0;
	int32 Score = 0;
	int32 Streak = 0;
	int32 BestStreak = 0;
	float AverageReactionMs = 0.f;
	/** Per shot so far: true = saved. */
	TArray<bool> Record;
};

class NEXORADRILLS_API FGoalkeeperModel
{
public:
	explicit FGoalkeeperModel(const FKeeperConfig& InConfig = FKeeperConfig(), int32 Seed = 1) { Reset(InConfig, Seed); }

	void Reset(const FKeeperConfig& InConfig, int32 Seed);
	void Start();
	void Tick(float DeltaSeconds);
	void Act(ENexoraMove Move);
	void SetPaused(bool bPaused) { Session.bPaused = bPaused && Session.Phase != EDrillPhase::Finished; }
	void Finish();

	FKeeperSnapshot MakeSnapshot() const;
	void ConsumeEvents(TArray<FKeeperEvent>& Out) { Out.Append(Events); Events.Reset(); }
	const FKeeperConfig& GetConfig() const { return Config; }

	/** Which way a move dives (false: the move is not a dive). */
	static bool DiveFor(ENexoraMove Move, EShotAim& OutDive);
	static const TCHAR* AimName(EShotAim Aim);

private:
	void NextShot();
	void Resolve(bool bSaved, EShotAim Dive, bool bTooLate);
	float Ramp() const { return Config.Shots > 1 ? FMath::Clamp(static_cast<float>(Shot) / (Config.Shots - 1), 0.f, 1.f) : 0.f; }
	FKeeperEvent& Emit(EKeeperEventType Type);

	FKeeperConfig Config;
	FRandomStream Random;
	FDrillSession Session;
	TArray<FKeeperEvent> Events;
	EShotStage Stage = EShotStage::Waiting;
	float StageTime = 0.f;
	float StageDuration = 0.f;
	int32 Shot = 0;
	EShotAim Aim = EShotAim::Center;
	EShotAim LastAim = EShotAim::Center;
	int32 SameAimRun = 0;
	int32 Saves = 0, Goals = 0, Score = 0, Streak = 0, BestStreak = 0;
	double ReactionSumMs = 0.0;
	TArray<bool> Record;
};
