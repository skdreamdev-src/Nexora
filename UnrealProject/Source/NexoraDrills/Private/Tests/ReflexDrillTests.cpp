// Copyright Nexora project. Tests for the Reflex Lights drill rules and its hub registration.
#include "Misc/AutomationTest.h"
#include "Activities/NexoraActivity.h"
#include "Reflex/ReflexDrillModel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NexoraDrillTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	/** Runs until a cue is lit (or the session ends); returns it. */
	EReflexCue WaitForCue(FReflexDrillModel& M, float Step = 0.01f)
	{
		for (int32 i = 0; i < 10000; ++i)
		{
			const FReflexSnapshot S = M.MakeSnapshot();
			if (S.Cue != EReflexCue::None || S.Phase == EReflexPhase::Finished) return S.Cue;
			M.Tick(Step);
		}
		return EReflexCue::None;
	}

	TArray<FReflexEvent> Drain(FReflexDrillModel& M)
	{
		TArray<FReflexEvent> E;
		M.ConsumeEvents(E);
		return E;
	}
}

using namespace NexoraDrillTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraReflexFlowTest, "Nexora.Drills.Reflex.SessionFlowAndScoring", NexoraDrillTest::Flags)
bool FNexoraReflexFlowTest::RunTest(const FString& Parameters)
{
	FReflexConfig C;
	C.SessionSeconds = 30.f;
	FReflexDrillModel M(C, 3);
	TestEqual(TEXT("ready"), M.MakeSnapshot().Phase, EReflexPhase::Ready);
	M.Act(EReflexCue::PunchLeft);
	TestEqual(TEXT("moves before the start do nothing"), M.MakeSnapshot().FalseStarts, 0);
	M.Start();
	TestEqual(TEXT("countdown"), M.MakeSnapshot().Phase, EReflexPhase::Countdown);
	M.Tick(C.CountdownSeconds + 0.01f);
	TestEqual(TEXT("running"), M.MakeSnapshot().Phase, EReflexPhase::Running);
	Drain(M);

	// A move with no lamp lit is a false start: counted, no penalty.
	M.Act(EReflexCue::PunchRight);
	TestEqual(TEXT("false start counted"), M.MakeSnapshot().FalseStarts, 1);
	TestEqual(TEXT("no penalty"), M.MakeSnapshot().Score, 0);

	// Answer fast: points, streak, a smaller window.
	EReflexCue Cue = WaitForCue(M);
	const float Window0 = M.MakeSnapshot().WindowSeconds;
	M.Tick(0.2f);
	M.Act(Cue);
	TArray<FReflexEvent> E = Drain(M);
	const FReflexEvent* Hit = E.FindByPredicate([](const FReflexEvent& X) { return X.Type == EReflexEventType::Hit; });
	if (!TestNotNull(TEXT("hit"), Hit)) return false;
	TestTrue(TEXT("reaction measured"), FMath::IsNearlyEqual(Hit->ReactionMs, 200.f, 15.f));
	TestTrue(TEXT("speed bonus"), Hit->Points > C.BasePoints && Hit->Points <= 2 * C.BasePoints);
	FReflexSnapshot S = M.MakeSnapshot();
	TestTrue(TEXT("streak and window"), S.Streak == 1 && S.WindowSeconds < Window0);

	// Wrong move: streak lost, window eases.
	Cue = WaitForCue(M);
	M.Act(Cue == EReflexCue::PunchLeft ? EReflexCue::PunchRight : EReflexCue::PunchLeft);
	S = M.MakeSnapshot();
	TestTrue(TEXT("wrong counted"), S.Wrong == 1 && S.Streak == 0 && S.WindowSeconds > Window0 - C.WindowStepOnHit);

	// No answer: late.
	WaitForCue(M);
	M.Tick(C.MaxWindowSeconds + 0.1f);
	TestEqual(TEXT("late counted"), M.MakeSnapshot().Late, 1);

	// Pause freezes everything; the session ends on time.
	M.SetPaused(true);
	const float Left = M.MakeSnapshot().PhaseTimeRemaining;
	M.Tick(10.f);
	TestEqual(TEXT("paused clock"), M.MakeSnapshot().PhaseTimeRemaining, Left);
	M.Act(EReflexCue::Guard);
	TestEqual(TEXT("no moves while paused"), M.MakeSnapshot().FalseStarts, 1);
	M.SetPaused(false);
	for (int32 i = 0; i < 4000 && M.MakeSnapshot().Phase == EReflexPhase::Running; ++i) M.Tick(0.01f);
	TestEqual(TEXT("finished"), M.MakeSnapshot().Phase, EReflexPhase::Finished);
	TestTrue(TEXT("finished event"), Drain(M).ContainsByPredicate([](const FReflexEvent& X) { return X.Type == EReflexEventType::Finished; }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraReflexFairTest, "Nexora.Drills.Reflex.CuesVariedWindowBounded", NexoraDrillTest::Flags)
bool FNexoraReflexFairTest::RunTest(const FString& Parameters)
{
	FReflexConfig C;
	C.SessionSeconds = 600.f;
	FReflexDrillModel M(C, 11);
	M.Start();
	M.Tick(C.CountdownSeconds + 0.01f);
	int32 Counts[static_cast<int32>(EReflexCue::Count)] = {};
	EReflexCue Prev = EReflexCue::None, Prev2 = EReflexCue::None;
	float MinWindow = 100.f, MaxWindow = 0.f;
	for (int32 n = 0; n < 300; ++n)
	{
		const EReflexCue Cue = WaitForCue(M);
		++Counts[static_cast<int32>(Cue)];
		if (Cue == Prev && Cue == Prev2) AddError(TEXT("the same lamp three times in a row"));
		Prev2 = Prev;
		Prev = Cue;
		M.Act(n % 7 == 0 ? EReflexCue::SlipLeft == Cue ? EReflexCue::Guard : EReflexCue::SlipLeft : Cue); // a perfect player, sometimes wrong
		MinWindow = FMath::Min(MinWindow, M.MakeSnapshot().WindowSeconds);
		MaxWindow = FMath::Max(MaxWindow, M.MakeSnapshot().WindowSeconds);
	}
	for (int32 C2 = 1; C2 < static_cast<int32>(EReflexCue::Count); ++C2)
	{
		TestTrue(FString::Printf(TEXT("every lamp used (%s)"), FReflexDrillModel::CueName(static_cast<EReflexCue>(C2))), Counts[C2] > 15);
	}
	TestTrue(TEXT("punches are the most common"), Counts[1] > Counts[3] && Counts[2] > Counts[4]);
	TestTrue(TEXT("window within bounds"), MinWindow >= C.MinWindowSeconds - 1e-4f && MaxWindow <= C.MaxWindowSeconds + 1e-4f);
	TestTrue(TEXT("window adapts down for a good player"), MinWindow <= C.MinWindowSeconds + 0.05f);

	// Slips and guard can be switched off.
	FReflexConfig Punches;
	Punches.SessionSeconds = 600.f;
	Punches.bSlips = Punches.bGuard = false;
	FReflexDrillModel P(Punches, 5);
	P.Start();
	P.Tick(Punches.CountdownSeconds + 0.01f);
	for (int32 n = 0; n < 50; ++n)
	{
		const EReflexCue Cue = WaitForCue(P);
		if (Cue != EReflexCue::PunchLeft && Cue != EReflexCue::PunchRight) AddError(TEXT("non-punch lamp with slips and guard off"));
		P.Act(Cue);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraHubTest, "Nexora.Hub.ActivitiesRegistered", NexoraDrillTest::Flags)
bool FNexoraHubTest::RunTest(const FString& Parameters)
{
	// Eight games: boxing plus the seven of the drills module.
	for (const TCHAR* Id : { TEXT("Boxing"), TEXT("ReflexLights"), TEXT("TargetRange"), TEXT("SlipLine"), TEXT("TrainingCircuit"),
		TEXT("Goalkeeper"), TEXT("CornerQuiz"), TEXT("BeatPads") })
	{
		FNexoraActivity Found;
		TestTrue(FString::Printf(TEXT("%s registered"), Id), FNexoraActivityRegistry::Find(Id, Found));
	}
	const TArray<FNexoraActivity> All = FNexoraActivityRegistry::GetAll();
	TestEqual(TEXT("eight games in the hub"), All.Num(), 8);
	TestTrue(TEXT("boxing first"), All.Num() >= 2 && All[0].Id == TEXT("Boxing"));
	TSet<FString> Titles;
	for (const FNexoraActivity& A : All) Titles.Add(A.Title.ToString());
	TestEqual(TEXT("distinct titles"), Titles.Num(), All.Num());
	for (const FNexoraActivity& A : All)
	{
		TestFalse(FString::Printf(TEXT("%s has a title, inputs and duration"), *A.Id.ToString()), A.Title.IsEmpty() || A.Inputs.IsEmpty() || A.Duration.IsEmpty());
		TestTrue(FString::Printf(TEXT("%s game mode class exists"), *A.Id.ToString()), FindObject<UClass>(nullptr, *A.GameModePath) != nullptr || LoadObject<UClass>(nullptr, *A.GameModePath) != nullptr);
	}
	return true;
}

#endif
