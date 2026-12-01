// Copyright Nexora project.
#include "Characters/OpponentAnimDirector.h"

namespace
{
	constexpr float BaseBlend = 0.25f;
	constexpr float AttackBlendIn = 0.12f;
	constexpr float InterruptedFade = 0.2f;
	constexpr float AttackFade = 0.15f;
}

FOpponentAnimDirector::FOpponentAnimDirector(int32 Seed)
	: Random(Seed)
{
}

void FOpponentAnimDirector::OnCombatEvent(const FBoxingCombatEvent& Event)
{
	Pending.Add(Event);
}

EBoxerClip FOpponentAnimDirector::ReactionForLandedPunch(EBoxingHand PlayerHand, int32 LandedCount)
{
	if (LandedCount > 0 && LandedCount % 4 == 0)
	{
		return EBoxerClip::HitBody;
	}
	// Face to face, the player's left hand lands on the opponent's right cheek.
	return PlayerHand == EBoxingHand::Left ? EBoxerClip::HitHeadRight : EBoxerClip::HitHeadLeft;
}

void FOpponentAnimDirector::StartAttack()
{
	AttackHand = Random.FRand() < 0.5f ? EBoxingHand::Left : EBoxingHand::Right;
	const bool bStraight = Random.FRand() < 0.6f;
	Attack = AttackHand == EBoxingHand::Left ? (bStraight ? EBoxerClip::Jab : EBoxerClip::Hook)
	                                         : (bStraight ? EBoxerClip::Cross : EBoxerClip::Uppercut);
	bStruck = false;
}

void FOpponentAnimDirector::Update(const FBoxingCombatSnapshot& S, float DeltaSeconds, FBoxerAnimMixer& Mixer)
{
	for (const FBoxingCombatEvent& E : Pending)
	{
		switch (E.Type)
		{
		case EBoxingEventType::PunchLanded:
		case EBoxingEventType::PunchCounter:
			++Landed;
			Mixer.PlayReaction(ReactionForLandedPunch(E.Hand, Landed), 0.04f, 0.18f, E.Type == EBoxingEventType::PunchCounter ? 0.85f : 1.f);
			break;
		case EBoxingEventType::PunchBlocked:
			Mixer.PlayReaction(EBoxerClip::BlockImpact, 0.04f, 0.12f);
			break;
		case EBoxingEventType::OpponentGuardBroken:
			Mixer.PlayReaction(EBoxerClip::GuardBroken, 0.05f, 0.2f);
			break;
		case EBoxingEventType::OpponentWindUp:
			StartAttack();
			break;
		default:
			break;
		}
	}
	Pending.Reset();

	const bool bFighting = S.Phase == EBoxingSessionPhase::Fighting;
	EBoxerClip Base = EBoxerClip::Rest;
	if (bFighting)
	{
		Base = S.OpponentState == EOpponentCombatState::Guarding ? EBoxerClip::Guard
			: S.OpponentState == EOpponentCombatState::Stunned ? EBoxerClip::Stunned
			: EBoxerClip::Idle;
	}
	else if (S.Phase == EBoxingSessionPhase::Countdown)
	{
		Base = EBoxerClip::Idle;
	}
	Mixer.SetBase(Base, BaseBlend);

	const float P = FMath::Clamp(S.OpponentStateProgress, 0.f, 1.f);
	if (bFighting && S.OpponentState == EOpponentCombatState::WindUp && Attack == EBoxerClip::Count)
	{
		StartAttack(); // the event was missed (e.g. spawned mid-fight)
	}
	Telegraph = 0.f;
	if (Attack != EBoxerClip::Count)
	{
		const FBoxerClipInfo& Info = Mixer.GetClipInfo(Attack);
		const float StrikeStart = Info.HasStrikeMarkers() ? Info.StrikeStart : Info.Length * 0.4f;
		const float StrikeEnd = Info.HasStrikeMarkers() ? Info.StrikeEnd : Info.Length * 0.567f;
		if (bFighting && S.OpponentState == EOpponentCombatState::WindUp)
		{
			Mixer.SetAction(Attack, P * StrikeStart, 1.f, AttackBlendIn);
			Telegraph = 0.35f + 0.65f * P;
		}
		else if (bFighting && S.OpponentState == EOpponentCombatState::Striking)
		{
			bStruck = true;
			Mixer.SetAction(Attack, FMath::Lerp(StrikeStart, StrikeEnd, P), 1.f, 0.05f);
			Telegraph = 1.f - P;
		}
		else if (bFighting && S.OpponentState == EOpponentCombatState::Recovering && bStruck)
		{
			// Ease the clip's own recovery back towards the base loop over the last 40%.
			const float Weight = 1.f - FMath::SmoothStep(0.6f, 1.f, P);
			Mixer.SetAction(Attack, FMath::Lerp(StrikeEnd, Info.Length, P), Weight, 0.02f);
		}
		else
		{
			// Interrupted wind-up, guard, stun or end of round: drop the strike.
			Mixer.FadeOutAction(S.OpponentState == EOpponentCombatState::Recovering ? InterruptedFade : AttackFade);
			Attack = EBoxerClip::Count;
		}
	}
	else if (Mixer.GetActionClip() != EBoxerClip::Count)
	{
		Mixer.FadeOutAction(AttackFade);
	}

	Mixer.Advance(S.bPaused ? 0.f : DeltaSeconds);
}
