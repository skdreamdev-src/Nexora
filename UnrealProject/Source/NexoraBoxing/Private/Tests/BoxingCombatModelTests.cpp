// Copyright Nexora project. Unit tests for the engine-independent combat rules.
// Run: Scripts\run_tests.ps1, or in the editor Session Frontend > Automation, filter "Nexora".
#include "Misc/AutomationTest.h"
#include "Combat/BoxingCombatModel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NexoraCombatTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	/** Short, predictable rules: no random opponent actions unless a test forces them. */
	FBoxingCombatConfig QuietConfig()
	{
		FBoxingCombatConfig C;
		C.CountdownSeconds = 1.f;
		C.RoundDurationSeconds = 30.f;
		C.RoundCount = 2;
		C.BreakDurationSeconds = 5.f;
		C.OpponentAttackChance = 0.f;
		C.OpponentGuardChance = 0.f;
		C.OpponentReactGuardChance = 0.f;
		C.OpponentRetaliateChance = 0.f;
		C.MaxAttackGapSeconds = 1.0e6f;
		C.OpponentStaminaRegenPerSecond = 0.f;
		return C;
	}

	/** A model already in round 1 with the opponent idle for a long time. */
	FBoxingCombatModel Fighting(const FBoxingCombatConfig& C = QuietConfig())
	{
		FBoxingCombatModel M(C, 7);
		M.StartSession();
		M.Tick(C.CountdownSeconds + 0.01f);
		M.ForceOpponentState(EOpponentCombatState::Idle, 1000.f);
		return M;
	}

	TArray<FBoxingCombatEvent> Drain(FBoxingCombatModel& M)
	{
		TArray<FBoxingCombatEvent> Out;
		M.ConsumeEvents(Out);
		return Out;
	}

	int32 Count(const TArray<FBoxingCombatEvent>& Events, EBoxingEventType Type)
	{
		return Events.FilterByPredicate([Type](const FBoxingCombatEvent& E) { return E.Type == Type; }).Num();
	}
}

using namespace NexoraCombatTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatSessionFlowTest, "Nexora.Combat.SessionFlow", NexoraCombatTest::Flags)
bool FNexoraCombatSessionFlowTest::RunTest(const FString& Parameters)
{
	const FBoxingCombatConfig C = QuietConfig();
	FBoxingCombatModel M(C, 1);
	TestEqual(TEXT("starts not started"), M.MakeSnapshot().Phase, EBoxingSessionPhase::NotStarted);
	TestEqual(TEXT("punch before start rejected"), M.ThrowPunch(EBoxingHand::Left), EBoxingRejectReason::NotFighting);

	M.StartSession();
	TestEqual(TEXT("countdown"), M.MakeSnapshot().Phase, EBoxingSessionPhase::Countdown);
	TestEqual(TEXT("punch in countdown rejected"), M.ThrowPunch(EBoxingHand::Left), EBoxingRejectReason::NotFighting);
	M.Tick(1.01f);
	TestEqual(TEXT("round 1 fighting"), M.MakeSnapshot().Phase, EBoxingSessionPhase::Fighting);
	TestEqual(TEXT("round 1"), M.MakeSnapshot().Round, 1);

	M.Tick(30.f);
	TestEqual(TEXT("break after round 1"), M.MakeSnapshot().Phase, EBoxingSessionPhase::RoundBreak);
	M.Tick(5.f);
	TestEqual(TEXT("round 2 fighting"), M.MakeSnapshot().Phase, EBoxingSessionPhase::Fighting);
	TestEqual(TEXT("round 2"), M.MakeSnapshot().Round, 2);
	M.Tick(30.f);
	TestEqual(TEXT("finished after last round"), M.MakeSnapshot().Phase, EBoxingSessionPhase::Finished);

	const TArray<FBoxingCombatEvent> Events = Drain(M);
	TestEqual(TEXT("two RoundStarted"), Count(Events, EBoxingEventType::RoundStarted), 2);
	TestEqual(TEXT("two RoundEnded"), Count(Events, EBoxingEventType::RoundEnded), 2);
	TestEqual(TEXT("one SessionFinished"), Count(Events, EBoxingEventType::SessionFinished), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatPunchCooldownTest, "Nexora.Combat.PunchCooldownPerHand", NexoraCombatTest::Flags)
bool FNexoraCombatPunchCooldownTest::RunTest(const FString& Parameters)
{
	FBoxingCombatModel M = Fighting();
	TestEqual(TEXT("left lands"), M.ThrowPunch(EBoxingHand::Left), EBoxingRejectReason::None);
	TestEqual(TEXT("left again on cooldown"), M.ThrowPunch(EBoxingHand::Left), EBoxingRejectReason::Cooldown);
	TestEqual(TEXT("right independent"), M.ThrowPunch(EBoxingHand::Right), EBoxingRejectReason::None);
	M.Tick(0.26f);
	TestEqual(TEXT("left after cooldown"), M.ThrowPunch(EBoxingHand::Left), EBoxingRejectReason::None);
	TestEqual(TEXT("three thrown"), M.MakeSnapshot().PunchesThrown, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatStaminaTest, "Nexora.Combat.StaminaLimitsPunches", NexoraCombatTest::Flags)
bool FNexoraCombatStaminaTest::RunTest(const FString& Parameters)
{
	FBoxingCombatConfig C = QuietConfig();
	C.PunchCooldownSeconds = 0.f;
	C.StaminaRegenPerSecond = 10.f;
	C.OpponentMaxStamina = 100000.f; // never stunned in this test
	FBoxingCombatModel M = Fighting(C);
	int32 Landed = 0;
	while (M.ThrowPunch(EBoxingHand::Left) == EBoxingRejectReason::None && Landed < 100)
	{
		++Landed;
	}
	TestEqual(TEXT("100 stamina / 6 per punch = 16 punches"), Landed, 16);
	TestEqual(TEXT("out of stamina"), M.ThrowPunch(EBoxingHand::Right), EBoxingRejectReason::Stamina);
	M.Tick(1.f);
	TestEqual(TEXT("regen allows another punch"), M.ThrowPunch(EBoxingHand::Right), EBoxingRejectReason::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatIncomingStrikeTest, "Nexora.Combat.IncomingStrikeHitBlockDodge", NexoraCombatTest::Flags)
bool FNexoraCombatIncomingStrikeTest::RunTest(const FString& Parameters)
{
	const FBoxingCombatConfig C = QuietConfig();
	{
		FBoxingCombatModel M = Fighting();
		Drain(M);
		M.ForceOpponentState(EOpponentCombatState::WindUp, 0.1f);
		M.Tick(0.15f);
		const TArray<FBoxingCombatEvent> E = Drain(M);
		TestEqual(TEXT("unguarded: hit"), Count(E, EBoxingEventType::PlayerHit), 1);
		TestEqual(TEXT("stamina lost"), M.MakeSnapshot().PlayerStamina, C.PlayerMaxStamina - C.IncomingHitStaminaLoss, 0.6f);
	}
	{
		FBoxingCombatModel M = Fighting();
		M.SetGuard(true);
		Drain(M);
		M.ForceOpponentState(EOpponentCombatState::WindUp, 0.1f);
		M.Tick(0.15f);
		const TArray<FBoxingCombatEvent> E = Drain(M);
		TestEqual(TEXT("guarded: blocked"), Count(E, EBoxingEventType::PlayerBlocked), 1);
		TestEqual(TEXT("guarded: not hit"), Count(E, EBoxingEventType::PlayerHit), 0);
	}
	{
		FBoxingCombatModel M = Fighting();
		TestEqual(TEXT("dodge accepted"), M.Dodge(EBoxingDodgeDirection::Right), EBoxingRejectReason::None);
		TestEqual(TEXT("second dodge on cooldown"), M.Dodge(EBoxingDodgeDirection::Left), EBoxingRejectReason::Cooldown);
		Drain(M);
		M.ForceOpponentState(EOpponentCombatState::WindUp, 0.1f);
		M.Tick(0.15f);
		const TArray<FBoxingCombatEvent> E = Drain(M);
		TestEqual(TEXT("dodged"), Count(E, EBoxingEventType::PlayerDodged), 1);
		TestEqual(TEXT("dodge points"), M.MakeSnapshot().Score, C.DodgePoints);
	}
	{
		FBoxingCombatModel M = Fighting();
		M.Dodge(EBoxingDodgeDirection::Left);
		M.Tick(C.DodgeDurationSeconds + 0.05f); // dodge window over
		Drain(M);
		M.ForceOpponentState(EOpponentCombatState::WindUp, 0.05f);
		M.Tick(0.1f);
		TestEqual(TEXT("late dodge does not save you"), Count(Drain(M), EBoxingEventType::PlayerHit), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatPunchOutcomeTest, "Nexora.Combat.PunchOutcomes", NexoraCombatTest::Flags)
bool FNexoraCombatPunchOutcomeTest::RunTest(const FString& Parameters)
{
	const FBoxingCombatConfig C = QuietConfig();
	{
		FBoxingCombatModel M = Fighting();
		M.ForceOpponentState(EOpponentCombatState::Guarding, 10.f);
		Drain(M);
		M.ThrowPunch(EBoxingHand::Left);
		TestEqual(TEXT("blocked by guard"), Count(Drain(M), EBoxingEventType::PunchBlocked), 1);
		TestEqual(TEXT("blocked points"), M.MakeSnapshot().Score, C.BlockedPoints);
	}
	{
		FBoxingCombatModel M = Fighting();
		M.ForceOpponentState(EOpponentCombatState::WindUp, 10.f);
		Drain(M);
		M.ThrowPunch(EBoxingHand::Left); // early in the wind-up: the other hand covers
		const TArray<FBoxingCombatEvent> Early = Drain(M);
		TestEqual(TEXT("early wind-up punch is covered"), Count(Early, EBoxingEventType::PunchBlocked), 1);
		TestEqual(TEXT("covered punch is not a counter"), Count(Early, EBoxingEventType::PunchCounter), 0);
		TestEqual(TEXT("wind-up continues"), M.MakeSnapshot().OpponentState, EOpponentCombatState::WindUp);
	}
	{
		FBoxingCombatModel M = Fighting();
		M.ForceOpponentState(EOpponentCombatState::WindUp, 10.f);
		M.Tick(6.f); // 60% through: inside the counter window (last 50%)
		Drain(M);
		M.ThrowPunch(EBoxingHand::Right);
		TestEqual(TEXT("counter late in the wind-up"), Count(Drain(M), EBoxingEventType::PunchCounter), 1);
		TestEqual(TEXT("counter interrupts the strike"), M.MakeSnapshot().OpponentState, EOpponentCombatState::Recovering);
		TestEqual(TEXT("counter points"), M.MakeSnapshot().Score, C.CounterPoints);
	}
	{
		FBoxingCombatModel M = Fighting();
		M.ForceOpponentState(EOpponentCombatState::Guarding, 10.f);
		FBoxingCombatConfig Cfg = M.GetConfig();
		for (int32 i = 0; i < Cfg.GuardBreakHits; ++i)
		{
			M.ThrowPunch(i % 2 ? EBoxingHand::Right : EBoxingHand::Left);
			M.Tick(Cfg.PunchCooldownSeconds + 0.01f);
		}
		TestEqual(TEXT("guard broken"), M.MakeSnapshot().OpponentState, EOpponentCombatState::Recovering);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatComboTest, "Nexora.Combat.ComboScoring", NexoraCombatTest::Flags)
bool FNexoraCombatComboTest::RunTest(const FString& Parameters)
{
	const FBoxingCombatConfig C = QuietConfig();
	FBoxingCombatModel M = Fighting();
	M.ThrowPunch(EBoxingHand::Left);
	M.Tick(0.1f);
	M.ThrowPunch(EBoxingHand::Right);
	M.Tick(0.2f);
	M.ThrowPunch(EBoxingHand::Left);
	FBoxingCombatSnapshot S = M.MakeSnapshot();
	TestEqual(TEXT("combo of 3"), S.Combo, 3);
	TestEqual(TEXT("combo score"), S.Score, 3 * C.HitPoints + (0 + 1 + 2) * C.ComboBonusPerHit);
	M.Tick(C.ComboWindowSeconds + 0.1f);
	TestEqual(TEXT("combo expires"), M.MakeSnapshot().Combo, 0);
	M.ThrowPunch(EBoxingHand::Right);
	TestEqual(TEXT("new chain starts at 1"), M.MakeSnapshot().Combo, 1);
	TestEqual(TEXT("best combo kept"), M.MakeSnapshot().BestCombo, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatStunTest, "Nexora.Combat.OpponentStunAndRecovery", NexoraCombatTest::Flags)
bool FNexoraCombatStunTest::RunTest(const FString& Parameters)
{
	FBoxingCombatConfig C = QuietConfig();
	C.PunchStaminaCost = 0.f;
	FBoxingCombatModel M = Fighting(C);
	const int32 HitsNeeded = FMath::CeilToInt(C.OpponentMaxStamina / C.HitDamage);
	for (int32 i = 0; i < HitsNeeded; ++i)
	{
		M.ThrowPunch(i % 2 ? EBoxingHand::Right : EBoxingHand::Left);
		M.Tick(C.PunchCooldownSeconds + 0.01f);
	}
	TestEqual(TEXT("stunned"), M.MakeSnapshot().OpponentState, EOpponentCombatState::Stunned);
	M.Tick(C.StunDurationSeconds + 0.05f);
	const FBoxingCombatSnapshot S = M.MakeSnapshot();
	TestNotEqual(TEXT("recovered"), S.OpponentState, EOpponentCombatState::Stunned);
	TestEqual(TEXT("recovery stamina"), S.OpponentStamina, C.OpponentMaxStamina * C.StunRecoverStaminaFraction, 0.5f);
	TestEqual(TEXT("stun and recover events"), Count(Drain(M), EBoxingEventType::OpponentRecovered), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatAggressionTest, "Nexora.Combat.OpponentAlwaysAttacksEventually", NexoraCombatTest::Flags)
bool FNexoraCombatAggressionTest::RunTest(const FString& Parameters)
{
	FBoxingCombatConfig C = QuietConfig(); // never chooses to attack on its own...
	C.MaxAttackGapSeconds = 3.f;          // ...but the aggression clock still fires
	FBoxingCombatModel M = Fighting(C);
	M.ForceOpponentState(EOpponentCombatState::Guarding, 1000.f); // even from a long guard
	Drain(M);
	M.Tick(2.5f);
	TestEqual(TEXT("no attack before the gap"), Count(Drain(M), EBoxingEventType::OpponentWindUp), 0);
	M.Tick(1.0f);
	TestEqual(TEXT("attack once the gap is reached"), Count(Drain(M), EBoxingEventType::OpponentWindUp), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatPauseTest, "Nexora.Combat.PauseFreezesFight", NexoraCombatTest::Flags)
bool FNexoraCombatPauseTest::RunTest(const FString& Parameters)
{
	FBoxingCombatModel M = Fighting();
	const float Before = M.MakeSnapshot().PhaseTimeRemaining;
	M.SetPaused(true);
	M.Tick(5.f);
	TestEqual(TEXT("clock frozen"), M.MakeSnapshot().PhaseTimeRemaining, Before);
	TestEqual(TEXT("punch rejected while paused"), M.ThrowPunch(EBoxingHand::Left), EBoxingRejectReason::Paused);
	M.SetGuard(true);
	TestFalse(TEXT("cannot raise guard while paused"), M.MakeSnapshot().bGuardActive);
	M.SetPaused(false);
	M.Tick(1.f);
	TestEqual(TEXT("clock resumes"), M.MakeSnapshot().PhaseTimeRemaining, Before - 1.f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCombatDeterminismTest, "Nexora.Combat.DeterministicWithSeed", NexoraCombatTest::Flags)
bool FNexoraCombatDeterminismTest::RunTest(const FString& Parameters)
{
	auto Run = [](int32 Seed)
	{
		FBoxingCombatConfig C; // default rules with a random opponent
		C.CountdownSeconds = 0.5f;
		C.RoundDurationSeconds = 20.f;
		C.RoundCount = 2;
		C.BreakDurationSeconds = 2.f;
		FBoxingCombatModel M(C, Seed);
		M.StartSession();
		TArray<FBoxingCombatEvent> All;
		for (int32 Frame = 0; Frame < 60 * 50; ++Frame) // 50 s at 60 fps
		{
			if (Frame % 23 == 0) M.ThrowPunch(EBoxingHand::Left);
			if (Frame % 31 == 0) M.ThrowPunch(EBoxingHand::Right);
			if (Frame % 97 == 0) M.Dodge(Frame % 2 ? EBoxingDodgeDirection::Left : EBoxingDodgeDirection::Right);
			M.SetGuard(Frame % 120 < 30);
			M.Tick(1.f / 60.f);
			M.ConsumeEvents(All);
		}
		return TPair<FBoxingCombatSnapshot, TArray<FBoxingCombatEvent>>(M.MakeSnapshot(), All);
	};
	const auto A = Run(42);
	const auto B = Run(42);
	TestEqual(TEXT("same event count"), A.Value.Num(), B.Value.Num());
	bool bSame = A.Value.Num() == B.Value.Num();
	for (int32 i = 0; bSame && i < A.Value.Num(); ++i)
	{
		bSame = A.Value[i].Type == B.Value[i].Type && A.Value[i].Points == B.Value[i].Points;
	}
	TestTrue(TEXT("same event sequence"), bSame);
	{
		const UEnum* Types = StaticEnum<EBoxingEventType>();
		FString Summary;
		for (int32 i = 0; i < Types->NumEnums() - 1; ++i)
		{
			const int32 N = Count(A.Value, static_cast<EBoxingEventType>(Types->GetValueByIndex(i)));
			if (N > 0)
			{
				Summary += FString::Printf(TEXT("%s=%d "), *Types->GetNameStringByIndex(i), N);
			}
		}
		AddInfo(FString::Printf(TEXT("Simulated fight events: %s"), *Summary));
	}
	TestEqual(TEXT("same score"), A.Key.Score, B.Key.Score);
	TestEqual(TEXT("session finished"), A.Key.Phase, EBoxingSessionPhase::Finished);
	TestTrue(TEXT("opponent attacked at least once"), A.Key.HitsTaken + A.Key.StrikesBlocked + A.Key.StrikesDodged > 0);
	TestTrue(TEXT("player landed punches"), A.Key.PunchesLanded > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
