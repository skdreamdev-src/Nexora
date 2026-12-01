// Copyright Nexora project. "Reflex Lights": a reaction drill. Lamps on a board call a move
// (left or right punch, slip left or right, guard); the player answers before the window
// closes. Engine-independent and deterministic per seed (Nexora.Drills.Reflex.* tests).
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"

enum class EReflexCue : uint8
{
	None,
	PunchLeft,
	PunchRight,
	SlipLeft,
	SlipRight,
	Guard,
	Count
};

enum class EReflexPhase : uint8
{
	Ready,
	Countdown,
	Running,
	Finished
};

enum class EReflexEventType : uint8
{
	Started,     // countdown began
	Go,          // running
	CueShown,
	Hit,
	Wrong,
	Late,
	FalseStart,  // a move with no lamp lit (counted, no penalty)
	Finished,
	PauseChanged
};

struct NEXORADRILLS_API FReflexConfig
{
	float CountdownSeconds = 3.f;
	float SessionSeconds = 60.f;
	/** Pause between a cue and the next, random in this range. */
	float MinGapSeconds = 0.7f;
	float MaxGapSeconds = 1.8f;
	/** Answer window: starts here, shrinks with each hit in a row, grows after a miss. */
	float StartWindowSeconds = 1.4f;
	float MinWindowSeconds = 0.6f;
	float MaxWindowSeconds = 1.8f;
	float WindowStepOnHit = 0.04f;
	float WindowStepOnMiss = 0.08f;
	int32 BasePoints = 100;
	int32 StreakBonus = 10;
	bool bSlips = true;
	bool bGuard = true;
};

struct NEXORADRILLS_API FReflexEvent
{
	EReflexEventType Type = EReflexEventType::CueShown;
	EReflexCue Cue = EReflexCue::None;
	/** The move made (Wrong), or the cue (Hit). */
	EReflexCue Answer = EReflexCue::None;
	float ReactionMs = 0.f;
	int32 Points = 0;
	int32 Streak = 0;
	bool bFlag = false;
};

struct NEXORADRILLS_API FReflexSnapshot
{
	EReflexPhase Phase = EReflexPhase::Ready;
	bool bPaused = false;
	float PhaseTimeRemaining = 0.f;
	int32 Score = 0;
	int32 Streak = 0;
	int32 BestStreak = 0;
	int32 Hits = 0;
	int32 Wrong = 0;
	int32 Late = 0;
	int32 FalseStarts = 0;
	int32 Cues = 0;
	float AverageReactionMs = 0.f;
	float BestReactionMs = 0.f;
	EReflexCue Cue = EReflexCue::None;
	/** 0..1 through the current answer window. */
	float CueProgress = 0.f;
	float WindowSeconds = 0.f;
	int32 HitsByCue[static_cast<int32>(EReflexCue::Count)] = {};
	int32 CuesByCue[static_cast<int32>(EReflexCue::Count)] = {};
};

class NEXORADRILLS_API FReflexDrillModel
{
public:
	explicit FReflexDrillModel(const FReflexConfig& InConfig = FReflexConfig(), int32 Seed = 1) { Reset(InConfig, Seed); }

	void Reset(const FReflexConfig& InConfig, int32 Seed);
	void Start();
	void Tick(float DeltaSeconds);
	/** A move from any input (keys, gamepad, webcam). Guard counts when raised. */
	void Act(EReflexCue Move);
	void SetPaused(bool bInPaused);
	/** Ends the session now (player quit). */
	void Finish();

	FReflexSnapshot MakeSnapshot() const;
	void ConsumeEvents(TArray<FReflexEvent>& Out) { Out.Append(Events); Events.Reset(); }
	const FReflexConfig& GetConfig() const { return Config; }

	static const TCHAR* CueName(EReflexCue Cue);

private:
	void ShowNextCue();
	void Resolve(EReflexEventType Type, EReflexCue Answer);
	FReflexEvent& Emit(EReflexEventType Type);

	FReflexConfig Config;
	FRandomStream Random;
	TArray<FReflexEvent> Events;
	EReflexPhase Phase = EReflexPhase::Ready;
	bool bPaused = false;
	float PhaseRemaining = 0.f;
	float GapRemaining = 0.f;
	EReflexCue Cue = EReflexCue::None;
	EReflexCue LastCue = EReflexCue::None;
	int32 SameCueRun = 0;
	float CueElapsed = 0.f;
	float Window = 1.4f;
	int32 Score = 0, Streak = 0, BestStreak = 0, Hits = 0, Wrong = 0, Late = 0, FalseStarts = 0, Cues = 0;
	double ReactionSumMs = 0.0;
	float BestReactionMs = 0.f;
	int32 HitsByCue[static_cast<int32>(EReflexCue::Count)] = {};
	int32 CuesByCue[static_cast<int32>(EReflexCue::Count)] = {};
};
