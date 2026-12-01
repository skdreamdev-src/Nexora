// Copyright Nexora project. Tests for the opponent's animation mixing and clip selection.
// Run: Scripts\run_tests.ps1, or in the editor Session Frontend > Automation, filter "Nexora".
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/BoxerAnimMixer.h"
#include "Characters/OpponentAnimDirector.h"

namespace NexoraAnimTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	/** Clip timings as authored by BlenderAssets/Characters/lib/boxing_clips.py. */
	FBoxerAnimMixer MakeMixer()
	{
		FBoxerAnimMixer M;
		for (int32 I = 0; I < NexoraBoxerClips::Num; ++I)
		{
			const EBoxerClip Clip = static_cast<EBoxerClip>(I);
			FBoxerClipInfo Info;
			Info.bLoop = NexoraBoxerClips::IsLoop(Clip);
			Info.Length = (Clip == EBoxerClip::Stunned || Clip == EBoxerClip::Rest) ? 2.f
				: Clip == EBoxerClip::HitBody || Clip == EBoxerClip::GuardBroken ? 0.8f
				: Clip == EBoxerClip::HitHeadLeft || Clip == EBoxerClip::HitHeadRight ? 0.7f
				: Clip == EBoxerClip::BlockImpact ? 0.4667f : 1.f;
			if (Clip == EBoxerClip::Jab || Clip == EBoxerClip::Cross || Clip == EBoxerClip::Hook || Clip == EBoxerClip::Uppercut)
			{
				Info.StrikeStart = 0.4f;
				Info.StrikeEnd = 17.f / 30.f;
			}
			M.SetClipInfo(Clip, Info);
		}
		return M;
	}

	FBoxingCombatSnapshot Fighting(EOpponentCombatState State, float Progress)
	{
		FBoxingCombatSnapshot S;
		S.Phase = EBoxingSessionPhase::Fighting;
		S.OpponentState = State;
		S.OpponentStateProgress = Progress;
		return S;
	}

	const FBoxerAnimLayer* Find(const TArray<FBoxerAnimLayer>& Layers, EBoxerClip Clip)
	{
		return Layers.FindByPredicate([Clip](const FBoxerAnimLayer& L) { return L.Clip == Clip; });
	}

	bool IsStrike(EBoxerClip Clip)
	{
		return Clip == EBoxerClip::Jab || Clip == EBoxerClip::Cross || Clip == EBoxerClip::Hook || Clip == EBoxerClip::Uppercut;
	}
}

using namespace NexoraAnimTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraAnimMixerBaseTest, "Nexora.Animation.Mixer.BaseCrossfadeAndLoop", NexoraAnimTest::Flags)
bool FNexoraAnimMixerBaseTest::RunTest(const FString& Parameters)
{
	FBoxerAnimMixer M = MakeMixer();
	TArray<FBoxerAnimLayer> L;
	M.SetBase(EBoxerClip::Idle, 0.25f);
	M.GetLayers(L);
	TestEqual(TEXT("first base shows at once"), L.Num(), 1);
	M.Advance(1.25f);
	M.GetLayers(L);
	TestEqual(TEXT("loop time wraps"), L[0].Time, 0.25f, 1e-4f);

	M.SetBase(EBoxerClip::Guard, 0.25f);
	M.SetBase(EBoxerClip::Guard, 0.25f); // repeated requests do not restart the fade
	M.Advance(0.125f);
	M.GetLayers(L);
	if (TestEqual(TEXT("two bases while crossfading"), L.Num(), 2))
	{
		TestEqual(TEXT("old base underneath"), L[0].Clip, EBoxerClip::Idle);
		TestEqual(TEXT("new base half in"), L[1].Alpha, 0.5f, 1e-4f);
	}
	M.Advance(0.2f);
	M.GetLayers(L);
	TestEqual(TEXT("crossfade done"), L.Num(), 1);
	TestEqual(TEXT("guard is the base"), L[0].Clip, EBoxerClip::Guard);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraAnimMixerReactionTest, "Nexora.Animation.Mixer.ReactionEnvelope", NexoraAnimTest::Flags)
bool FNexoraAnimMixerReactionTest::RunTest(const FString& Parameters)
{
	FBoxerAnimMixer M = MakeMixer();
	TArray<FBoxerAnimLayer> L;
	M.SetBase(EBoxerClip::Idle, 0.f);
	M.PlayReaction(EBoxerClip::HitBody, 0.05f, 0.15f);
	M.Advance(0.025f);
	M.GetLayers(L);
	const FBoxerAnimLayer* R = Find(L, EBoxerClip::HitBody);
	TestTrue(TEXT("reaction blends in"), R && FMath::IsNearlyEqual(R->Alpha, 0.5f, 1e-3f));
	M.Advance(0.375f);
	M.GetLayers(L);
	R = Find(L, EBoxerClip::HitBody);
	TestTrue(TEXT("reaction fully on mid-clip"), R && FMath::IsNearlyEqual(R->Alpha, 1.f, 1e-3f));
	M.Advance(0.325f); // t = 0.725 of 0.8
	M.GetLayers(L);
	R = Find(L, EBoxerClip::HitBody);
	TestTrue(TEXT("reaction blends out at the end"), R && FMath::IsNearlyEqual(R->Alpha, 0.5f, 1e-3f));
	M.Advance(0.1f);
	M.GetLayers(L);
	TestNull(TEXT("reaction finished"), Find(L, EBoxerClip::HitBody));
	TestFalse(TEXT("no reaction active"), M.IsReactionActive());

	// Replacing a reaction starts from the weight already showing (no pop).
	M.PlayReaction(EBoxerClip::HitHeadLeft, 0.1f, 0.1f);
	M.Advance(0.1f);
	M.PlayReaction(EBoxerClip::HitHeadRight, 0.1f, 0.1f);
	M.GetLayers(L);
	R = Find(L, EBoxerClip::HitHeadRight);
	TestTrue(TEXT("replacement keeps the current weight"), R && FMath::IsNearlyEqual(R->Alpha, 1.f, 1e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraAnimDirectorStrikeTest, "Nexora.Animation.Director.StrikeFollowsCombatPhases", NexoraAnimTest::Flags)
bool FNexoraAnimDirectorStrikeTest::RunTest(const FString& Parameters)
{
	FBoxerAnimMixer M = MakeMixer();
	FOpponentAnimDirector D(3);
	TArray<FBoxerAnimLayer> L;
	D.Update(Fighting(EOpponentCombatState::Idle, 0.f), 0.016f, M);
	FBoxingCombatEvent WindUp;
	WindUp.Type = EBoxingEventType::OpponentWindUp;
	D.OnCombatEvent(WindUp);

	D.Update(Fighting(EOpponentCombatState::WindUp, 0.5f), 0.2f, M);
	const EBoxerClip Attack = D.GetCurrentAttack();
	TestTrue(TEXT("a strike clip was chosen"), IsStrike(Attack));
	const bool bLeft = Attack == EBoxerClip::Jab || Attack == EBoxerClip::Hook;
	TestEqual(TEXT("glowing hand matches the clip"), D.GetAttackHand(), bLeft ? EBoxingHand::Left : EBoxingHand::Right);
	M.GetLayers(L);
	const FBoxerAnimLayer* A = Find(L, Attack);
	TestTrue(TEXT("wind-up maps onto [0, StrikeStart]"), A && FMath::IsNearlyEqual(A->Time, 0.2f, 1e-3f));
	TestTrue(TEXT("telegraph grows during the wind-up"), D.GetTelegraph() > 0.6f && D.GetTelegraph() < 0.7f);

	D.Update(Fighting(EOpponentCombatState::Striking, 0.5f), 0.05f, M);
	M.GetLayers(L);
	A = Find(L, Attack);
	TestTrue(TEXT("strike maps onto [StrikeStart, StrikeEnd]"), A && FMath::IsNearlyEqual(A->Time, (0.4f + 17.f / 30.f) * 0.5f, 1e-3f));
	TestTrue(TEXT("strike at full weight"), A && FMath::IsNearlyEqual(A->Alpha, 1.f, 1e-3f));

	D.Update(Fighting(EOpponentCombatState::Recovering, 0.5f), 0.05f, M);
	M.GetLayers(L);
	A = Find(L, Attack);
	TestTrue(TEXT("recover maps onto [StrikeEnd, end]"), A && FMath::IsNearlyEqual(A->Time, FMath::Lerp(17.f / 30.f, 1.f, 0.5f), 1e-3f));

	D.Update(Fighting(EOpponentCombatState::Recovering, 1.f), 0.05f, M);
	D.Update(Fighting(EOpponentCombatState::Idle, 0.f), 0.5f, M);
	M.GetLayers(L);
	TestNull(TEXT("strike gone after the recovery"), Find(L, Attack));
	TestEqual(TEXT("attack cleared"), D.GetCurrentAttack(), EBoxerClip::Count);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraAnimDirectorInterruptTest, "Nexora.Animation.Director.InterruptedWindUpDoesNotPunch", NexoraAnimTest::Flags)
bool FNexoraAnimDirectorInterruptTest::RunTest(const FString& Parameters)
{
	FBoxerAnimMixer M = MakeMixer();
	FOpponentAnimDirector D(5);
	TArray<FBoxerAnimLayer> L;
	D.Update(Fighting(EOpponentCombatState::WindUp, 0.4f), 0.1f, M); // no event: the director still starts an attack
	const EBoxerClip Attack = D.GetCurrentAttack();
	TestTrue(TEXT("attack started from the state alone"), IsStrike(Attack));
	// A counter interrupts the wind-up: Recovering without a Striking phase.
	D.Update(Fighting(EOpponentCombatState::Recovering, 0.1f), 0.05f, M);
	M.GetLayers(L);
	const FBoxerAnimLayer* A = Find(L, Attack);
	TestTrue(TEXT("clip does not jump to the extended arm"), !A || A->Time <= 0.4f + 1e-3f);
	D.Update(Fighting(EOpponentCombatState::Recovering, 0.5f), 0.3f, M);
	M.GetLayers(L);
	TestNull(TEXT("interrupted strike faded out"), Find(L, Attack));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraAnimDirectorReactionsTest, "Nexora.Animation.Director.ReactionsAndBaseLoops", NexoraAnimTest::Flags)
bool FNexoraAnimDirectorReactionsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("player's left hand lands on his right cheek"), FOpponentAnimDirector::ReactionForLandedPunch(EBoxingHand::Left, 1), EBoxerClip::HitHeadRight);
	TestEqual(TEXT("player's right hand lands on his left cheek"), FOpponentAnimDirector::ReactionForLandedPunch(EBoxingHand::Right, 2), EBoxerClip::HitHeadLeft);
	TestEqual(TEXT("every fourth landed punch is a body shot"), FOpponentAnimDirector::ReactionForLandedPunch(EBoxingHand::Left, 4), EBoxerClip::HitBody);

	FBoxerAnimMixer M = MakeMixer();
	FOpponentAnimDirector D(7);
	TArray<FBoxerAnimLayer> L;
	auto Event = [&D](EBoxingEventType Type, EBoxingHand Hand = EBoxingHand::Left)
	{
		FBoxingCombatEvent E;
		E.Type = Type;
		E.Hand = Hand;
		D.OnCombatEvent(E);
	};
	Event(EBoxingEventType::PunchLanded, EBoxingHand::Left);
	D.Update(Fighting(EOpponentCombatState::Idle, 0.f), 0.02f, M);
	TestEqual(TEXT("landed punch -> head snap"), M.GetReactionClip(), EBoxerClip::HitHeadRight);
	Event(EBoxingEventType::PunchBlocked);
	D.Update(Fighting(EOpponentCombatState::Guarding, 0.f), 0.02f, M);
	TestEqual(TEXT("blocked punch -> guard shakes"), M.GetReactionClip(), EBoxerClip::BlockImpact);
	TestEqual(TEXT("guarding -> guard loop"), M.GetBaseTarget(), EBoxerClip::Guard);
	Event(EBoxingEventType::OpponentGuardBroken);
	D.Update(Fighting(EOpponentCombatState::Stunned, 0.f), 0.02f, M);
	TestEqual(TEXT("guard broken -> stagger"), M.GetReactionClip(), EBoxerClip::GuardBroken);
	TestEqual(TEXT("stunned -> stunned loop"), M.GetBaseTarget(), EBoxerClip::Stunned);

	FBoxingCombatSnapshot Break;
	Break.Phase = EBoxingSessionPhase::RoundBreak;
	D.Update(Break, 0.02f, M);
	TestEqual(TEXT("round break -> rest"), M.GetBaseTarget(), EBoxerClip::Rest);
	FBoxingCombatSnapshot Countdown;
	Countdown.Phase = EBoxingSessionPhase::Countdown;
	D.Update(Countdown, 0.02f, M);
	TestEqual(TEXT("countdown -> idle stance"), M.GetBaseTarget(), EBoxerClip::Idle);

	// Paused: nothing moves.
	M.GetLayers(L);
	const float Before = L.Last().Time;
	FBoxingCombatSnapshot Paused = Countdown;
	Paused.bPaused = true;
	D.Update(Paused, 0.5f, M);
	M.GetLayers(L);
	TestEqual(TEXT("pause freezes the clips"), L.Last().Time, Before, 1e-5f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
