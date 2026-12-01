// Copyright Nexora project.
#include "Dialogue/OpponentPersonality.h"

namespace
{
	float Toward(float Value, float Target, float Step)
	{
		return Value < Target ? FMath::Min(Target, Value + Step) : FMath::Max(Target, Value - Step);
	}
}

void FOpponentPersonality::Reset(const FNexoraPersonaTemperament& InTemperament)
{
	Temperament = InTemperament;
	State.Anger = Temperament.Anger;
	State.Confidence = Temperament.Confidence;
	State.Focus = Temperament.Focus;
	State.Respect = Temperament.Respect;
	Stamina = 1.f;
	Mood = EOpponentMood::Calm;
	UpdateMood();
}

FPersonalityState FOpponentPersonality::BaseDelta(EPersonalityStimulus S)
{
	FPersonalityState D; // Anger, Confidence, Focus, Respect
	switch (S)
	{
	case EPersonalityStimulus::PlayerGreeting:     D = { -2.f, 0.f, 0.f, 2.f }; break;
	case EPersonalityStimulus::PlayerTaunt:        D = { 8.f, -1.f, -2.f, -3.f }; break;
	case EPersonalityStimulus::PlayerBoast:        D = { 5.f, -2.f, -1.f, -1.f }; break;
	case EPersonalityStimulus::PlayerPraise:       D = { -4.f, 2.f, 0.f, 4.f }; break;
	case EPersonalityStimulus::PlayerRespect:      D = { -6.f, 0.f, 1.f, 6.f }; break;
	case EPersonalityStimulus::PlayerAbuse:        D = { 10.f, 0.f, -3.f, -8.f }; break;
	case EPersonalityStimulus::TookHit:            D = { 2.f, -1.5f, 1.f, 0.5f }; break;
	case EPersonalityStimulus::TookCounter:        D = { 5.f, -4.f, -2.f, 2.f }; break;
	case EPersonalityStimulus::GuardBroken:        D = { 6.f, -5.f, -2.f, 3.f }; break;
	case EPersonalityStimulus::Stunned:            D = { 4.f, -8.f, -8.f, 5.f }; break;
	case EPersonalityStimulus::LandedHit:          D = { -3.f, 5.f, 1.f, 0.f }; break;
	case EPersonalityStimulus::StrikeBlocked:      D = { 0.f, -1.f, 1.f, 1.f }; break;
	case EPersonalityStimulus::StrikeDodged:       D = { 2.f, -2.f, 0.f, 2.f }; break;
	case EPersonalityStimulus::BlockedPlayerPunch: D = { 0.f, 1.f, 0.f, 0.f }; break;
	default: break;
	}
	return D;
}

void FOpponentPersonality::Apply(EPersonalityStimulus Stimulus, float Scale)
{
	const FPersonalityState D = BaseDelta(Stimulus);
	Scale = FMath::Clamp(Scale, 0.f, 3.f);
	// Temper scales anger gained; pride scales confidence lost.
	const float AngerScale = D.Anger > 0.f ? Temperament.Temper : 1.f;
	const float ConfidenceScale = D.Confidence < 0.f ? Temperament.Pride : 1.f;
	State.Anger = FMath::Clamp(State.Anger + D.Anger * AngerScale * Scale, 0.f, 100.f);
	State.Confidence = FMath::Clamp(State.Confidence + D.Confidence * ConfidenceScale * Scale, 0.f, 100.f);
	State.Focus = FMath::Clamp(State.Focus + D.Focus * Scale, 0.f, 100.f);
	State.Respect = FMath::Clamp(State.Respect + D.Respect * Scale, 0.f, 100.f);
	UpdateMood();
}

void FOpponentPersonality::Tick(float DeltaSeconds, float StaminaFraction)
{
	const float Step = FMath::Max(0.f, DeltaSeconds) * Temperament.DecayPerSecond;
	State.Anger = Toward(State.Anger, Temperament.Anger, Step * 1.5f);
	State.Confidence = Toward(State.Confidence, Temperament.Confidence, Step);
	State.Focus = Toward(State.Focus, Temperament.Focus, Step);
	State.Respect = Toward(State.Respect, Temperament.Respect, Step * 0.5f); // respect is earned slowly and kept
	Stamina = FMath::Clamp(StaminaFraction, 0.f, 1.f);
	UpdateMood();
}

void FOpponentPersonality::UpdateMood()
{
	// Thresholds are 5 points easier for the current mood (hysteresis).
	auto Margin = [this](EOpponentMood M) { return Mood == M ? 5.f : 0.f; };
	const FPersonalityState& S = State;
	EOpponentMood Next = EOpponentMood::Calm;
	if (Stamina < 0.3f + (Mood == EOpponentMood::Tired ? 0.08f : 0.f))
	{
		Next = EOpponentMood::Tired;
	}
	else if (S.Anger >= 60.f - Margin(EOpponentMood::Frustrated) && S.Confidence < 45.f + Margin(EOpponentMood::Frustrated))
	{
		Next = EOpponentMood::Frustrated;
	}
	else if (S.Anger >= 45.f - Margin(EOpponentMood::Provoked))
	{
		Next = EOpponentMood::Provoked;
	}
	else if (S.Confidence >= 75.f - Margin(EOpponentMood::Confident))
	{
		Next = EOpponentMood::Confident;
	}
	else if (S.Respect >= 70.f - Margin(EOpponentMood::Respectful))
	{
		Next = EOpponentMood::Respectful;
	}
	Mood = Next;
}

const TCHAR* FOpponentPersonality::MoodName(EOpponentMood M)
{
	switch (M)
	{
	case EOpponentMood::Calm: return TEXT("calm");
	case EOpponentMood::Provoked: return TEXT("provoked");
	case EOpponentMood::Frustrated: return TEXT("frustrated");
	case EOpponentMood::Confident: return TEXT("confident");
	case EOpponentMood::Tired: return TEXT("tired");
	case EOpponentMood::Respectful: return TEXT("respectful");
	}
	return TEXT("?");
}

const TCHAR* FOpponentPersonality::StimulusName(EPersonalityStimulus S)
{
	switch (S)
	{
	case EPersonalityStimulus::PlayerGreeting: return TEXT("player greeting");
	case EPersonalityStimulus::PlayerTaunt: return TEXT("player taunt");
	case EPersonalityStimulus::PlayerBoast: return TEXT("player boast");
	case EPersonalityStimulus::PlayerPraise: return TEXT("player praise");
	case EPersonalityStimulus::PlayerRespect: return TEXT("player respect");
	case EPersonalityStimulus::PlayerAbuse: return TEXT("player abuse");
	case EPersonalityStimulus::TookHit: return TEXT("took a hit");
	case EPersonalityStimulus::TookCounter: return TEXT("took a counter");
	case EPersonalityStimulus::GuardBroken: return TEXT("guard broken");
	case EPersonalityStimulus::Stunned: return TEXT("stunned");
	case EPersonalityStimulus::LandedHit: return TEXT("landed a hit");
	case EPersonalityStimulus::StrikeBlocked: return TEXT("strike blocked");
	case EPersonalityStimulus::StrikeDodged: return TEXT("strike slipped");
	case EPersonalityStimulus::BlockedPlayerPunch: return TEXT("blocked a punch");
	default: return TEXT("?");
	}
}
