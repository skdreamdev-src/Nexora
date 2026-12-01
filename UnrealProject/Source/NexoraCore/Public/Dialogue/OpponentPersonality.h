// Copyright Nexora project. Bounded personality state of an AI opponent.
//
// Four game variables (not psychological measurements), each 0..100: anger, confidence,
// focus and respect. Things that happen (stimuli) move them; they drift back to the
// persona's baseline over time. A mood is derived with hysteresis so it does not flicker.
#pragma once

#include "CoreMinimal.h"
#include "Dialogue/NexoraPersona.h"

enum class EOpponentMood : uint8
{
	Calm,
	Provoked,
	Frustrated,
	Confident,
	Tired,
	Respectful
};

enum class EPersonalityStimulus : uint8
{
	// Player speech
	PlayerGreeting,
	PlayerTaunt,
	PlayerBoast,
	PlayerPraise,
	PlayerRespect,
	PlayerAbuse,
	// Fight, from the opponent's point of view
	TookHit,
	TookCounter,
	GuardBroken,
	Stunned,
	LandedHit,
	StrikeBlocked,
	StrikeDodged,
	BlockedPlayerPunch,
	Count
};

struct NEXORACORE_API FPersonalityState
{
	float Anger = 0.f;
	float Confidence = 0.f;
	float Focus = 0.f;
	float Respect = 0.f;
};

class NEXORACORE_API FOpponentPersonality
{
public:
	void Reset(const FNexoraPersonaTemperament& InTemperament);

	/** Applies a stimulus (Scale multiplies its effect). Values stay within 0..100. */
	void Apply(EPersonalityStimulus Stimulus, float Scale = 1.f);

	/**
	 * Drift towards the baseline; StaminaFraction (0..1, simulated) feeds the Tired mood.
	 * Anger cools faster than the other values.
	 */
	void Tick(float DeltaSeconds, float StaminaFraction);

	const FPersonalityState& GetState() const { return State; }
	EOpponentMood GetMood() const { return Mood; }
	const FNexoraPersonaTemperament& GetTemperament() const { return Temperament; }

	static const TCHAR* MoodName(EOpponentMood Mood);
	static const TCHAR* StimulusName(EPersonalityStimulus Stimulus);

	/** Change of each value for a stimulus before temper/pride scaling (tests, docs). */
	static FPersonalityState BaseDelta(EPersonalityStimulus Stimulus);

private:
	void UpdateMood();

	FNexoraPersonaTemperament Temperament;
	FPersonalityState State;
	EOpponentMood Mood = EOpponentMood::Calm;
	float Stamina = 1.f;
};
