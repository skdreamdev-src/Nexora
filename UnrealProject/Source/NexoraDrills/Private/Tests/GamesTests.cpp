// Copyright Nexora project. Tests for the rules of the hub's games (engine-independent models).
#include "Misc/AutomationTest.h"
#include "Dialogue/NexoraPersona.h"
#include "Drills/NexoraDrillTypes.h"
#include "Games/BeatPadsModel.h"
#include "Games/CircuitModel.h"
#include "Games/CornerQuizModel.h"
#include "Games/GoalkeeperModel.h"
#include "Games/SlipLineModel.h"
#include "Games/TargetRangeModel.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NexoraGamesTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	template <class TEvent, class TModel, class TType>
	int32 CountEvents(TModel& M, TType Type, TArray<TEvent>* Out = nullptr)
	{
		TArray<TEvent> E;
		M.ConsumeEvents(E);
		if (Out) *Out = E;
		return E.FilterByPredicate([Type](const TEvent& X) { return X.Type == Type; }).Num();
	}

	ENexoraMove KeeperMove(EShotAim Aim, bool bRight)
	{
		if (bRight) return Aim == EShotAim::Left ? ENexoraMove::PunchLeft : Aim == EShotAim::Right ? ENexoraMove::PunchRight : ENexoraMove::Guard;
		return Aim == EShotAim::Left ? ENexoraMove::PunchRight : ENexoraMove::PunchLeft;
	}
}

using namespace NexoraGamesTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraDrillSessionTest, "Nexora.Games.SessionClock", NexoraGamesTest::Flags)
bool FNexoraDrillSessionTest::RunTest(const FString& Parameters)
{
	FDrillSession S;
	S.CountdownSeconds = 1.f;
	S.SessionSeconds = 2.f;
	S.Start();
	bool bLive = false, bUp = false;
	TestEqual(TEXT("countdown: nothing to simulate"), S.Advance(0.5f, bLive, bUp), 0.f);
	TestTrue(TEXT("still counting down"), S.Phase == EDrillPhase::Countdown && !bLive);
	const float Run = S.Advance(0.7f, bLive, bUp);
	TestTrue(TEXT("goes live and keeps the leftover time"), bLive && FMath::IsNearlyEqual(Run, 0.2f, 1e-4f) && S.Phase == EDrillPhase::Running);
	TestTrue(TEXT("session time counts down"), FMath::IsNearlyEqual(S.PhaseRemaining, 1.8f, 1e-4f));
	S.bPaused = true;
	TestEqual(TEXT("paused: no time"), S.Advance(1.f, bLive, bUp), 0.f);
	S.bPaused = false;
	S.Advance(2.f, bLive, bUp);
	TestTrue(TEXT("time up"), bUp && S.PhaseRemaining == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTargetRangeTest, "Nexora.Games.TargetRange.ScoringDecoysAndSpawns", NexoraGamesTest::Flags)
bool FNexoraTargetRangeTest::RunTest(const FString& Parameters)
{
	FRangeConfig C;
	C.CountdownSeconds = 0.f;
	C.SessionSeconds = 10.f;
	C.bAutoSpawn = false;
	FTargetRangeModel M(C, 1);
	M.Start();
	M.Tick(0.01f);
	TArray<FRangeEvent> E;
	M.AddTarget(-28.f, 0.f, ETargetKind::Normal);
	M.Punch(0);
	CountEvents<FRangeEvent>(M, ERangeEventType::Hit, &E);
	TestTrue(TEXT("dead centre: full points"), E.Num() == 1 && E[0].Type == ERangeEventType::Hit && E[0].Points == 100 && FMath::IsNearlyEqual(E[0].Accuracy, 1.f));
	M.AddTarget(-28.f + 6.5f, 0.f, ETargetKind::Normal);
	M.Punch(0);
	CountEvents<FRangeEvent>(M, ERangeEventType::Hit, &E);
	TestTrue(TEXT("half way out: 75 + streak 10"), E.Num() == 1 && E[0].Points == 85);
	M.AddTarget(28.f, 0.f, ETargetKind::Gold);
	M.Punch(1);
	CountEvents<FRangeEvent>(M, ERangeEventType::Hit, &E);
	TestTrue(TEXT("gold doubles: 200 + streak 20"), E.Num() == 1 && E[0].Points == 220);
	M.Punch(0);
	TestEqual(TEXT("an empty frame is a whiff"), CountEvents<FRangeEvent>(M, ERangeEventType::Whiff), 1);
	M.AddTarget(28.f, 0.f, ETargetKind::Decoy);
	M.Punch(1);
	TestEqual(TEXT("a red disc costs points"), CountEvents<FRangeEvent>(M, ERangeEventType::DecoyHit), 1);
	FRangeSnapshot S = M.MakeSnapshot();
	TestEqual(TEXT("score after the decoy"), S.Score, 100 + 85 + 220 - 75);
	TestEqual(TEXT("streak reset"), S.Streak, 0);
	M.AddTarget(-28.f, 0.f, ETargetKind::Normal);
	M.Punch(1);
	TestTrue(TEXT("the wrong fist misses and the disc stays"), M.MakeSnapshot().Targets.Num() == 1 && M.MakeSnapshot().Whiffs == 2);
	M.Punch(0);
	M.AddTarget(149.f, 20.f, ETargetKind::Normal);
	M.AddTarget(-149.f, -20.f, ETargetKind::Decoy);
	M.Tick(0.2f);
	S = M.MakeSnapshot();
	TestTrue(TEXT("a disc that leaves is missed; a red one let through is fine"), S.Escaped == 1 && S.DecoysAvoided == 1);
	M.SetPaused(true);
	M.AddTarget(-28.f, 0.f, ETargetKind::Normal);
	M.Punch(0);
	TestEqual(TEXT("paused: no hits"), M.MakeSnapshot().Hits, 4);
	M.SetPaused(false);
	M.Tick(10.f);
	TestEqual(TEXT("ends when the time is up"), CountEvents<FRangeEvent>(M, ERangeEventType::Finished), 1);

	// A full round with spawning: never more than MaxTargets, never three red discs in a row.
	FRangeConfig D;
	D.CountdownSeconds = 0.f;
	FTargetRangeModel A(D, 3);
	A.Start();
	int32 MaxAlive = 0, Spawned = 0, RedRun = 0, MaxRedRun = 0;
	for (float T = 0.f; T < D.SessionSeconds + 1.f; T += 0.05f)
	{
		A.Tick(0.05f);
		TArray<FRangeEvent> Ev;
		A.ConsumeEvents(Ev);
		for (const FRangeEvent& X : Ev)
		{
			if (X.Type != ERangeEventType::Spawned) continue;
			++Spawned;
			RedRun = X.Kind == ETargetKind::Decoy ? RedRun + 1 : 0;
			MaxRedRun = FMath::Max(MaxRedRun, RedRun);
		}
		MaxAlive = FMath::Max(MaxAlive, A.MakeSnapshot().Targets.Num());
	}
	TestTrue(TEXT("enough discs in 45 s"), Spawned >= 25);
	TestTrue(TEXT("at most MaxTargets at once"), MaxAlive <= D.MaxTargets);
	TestTrue(TEXT("never three red in a row"), MaxRedRun <= 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraSlipLineTest, "Nexora.Games.SlipLine.SlipsGuardAndLives", NexoraGamesTest::Flags)
bool FNexoraSlipLineTest::RunTest(const FString& Parameters)
{
	FSlipConfig C;
	C.CountdownSeconds = 0.f;
	C.bAutoSpawn = false;
	FSlipLineModel M(C, 1);
	M.Start();
	TArray<FSlipEvent> E;
	M.AddBag(EBagLane::Left, false, 0.5f);
	M.Tick(0.3f);
	M.Slip(1);
	M.Tick(0.25f);
	TestEqual(TEXT("a bag at the left side: slip right"), CountEvents<FSlipEvent>(M, ESlipEventType::Dodged), 1);
	M.AddBag(EBagLane::Right, false, 0.4f);
	M.Tick(0.2f);
	M.Slip(1);
	M.Tick(0.25f);
	TestEqual(TEXT("slipping toward the bag: hit"), CountEvents<FSlipEvent>(M, ESlipEventType::Hit), 1);
	TestEqual(TEXT("a life lost"), M.MakeSnapshot().Lives, 2);
	M.AddBag(EBagLane::Center, false, 0.4f);
	M.Tick(0.2f);
	M.Slip(-1);
	M.Tick(0.25f);
	TestEqual(TEXT("a bag at the head: either way"), CountEvents<FSlipEvent>(M, ESlipEventType::Dodged), 1);
	M.AddBag(EBagLane::Center, true, 0.4f);
	M.SetGuard(true);
	M.Tick(0.45f);
	TestEqual(TEXT("heavy bag: guard blocks"), CountEvents<FSlipEvent>(M, ESlipEventType::Blocked, &E), 1);
	TestTrue(TEXT("block points with the streak"), E.Num() == 1 && E[0].Points == 150 + 10);
	M.SetGuard(false);
	M.AddBag(EBagLane::Center, true, 0.4f);
	M.Tick(0.2f);
	M.Slip(1);
	M.Tick(0.25f);
	TestEqual(TEXT("heavy bag: a slip is not enough"), CountEvents<FSlipEvent>(M, ESlipEventType::Hit), 1);
	M.AddBag(EBagLane::Left, false, 0.7f);
	M.Slip(1);
	M.Tick(0.75f);
	CountEvents<FSlipEvent>(M, ESlipEventType::Hit, &E);
	const FSlipSnapshot S = M.MakeSnapshot();
	TestTrue(TEXT("a slip too early does not protect"), E.ContainsByPredicate([](const FSlipEvent& X) { return X.Type == ESlipEventType::Hit; }));
	TestTrue(TEXT("out of lives: finished"), S.Lives == 0 && S.Phase == EDrillPhase::Finished && S.Hits == 3 && S.Dodged == 2 && S.Blocked == 1);

	// Spawning: impacts kept apart, heavy bags only at the head.
	FSlipConfig D;
	D.CountdownSeconds = 0.f;
	D.Lives = 1000;
	FSlipLineModel A(D, 5);
	A.Start();
	float LastImpact = -10.f;
	float MinGap = 100.f;
	int32 Impacts = 0;
	bool bHeavySide = false;
	for (float T = 0.f; T < D.SessionSeconds; T += 0.02f)
	{
		A.Tick(0.02f);
		TArray<FSlipEvent> Ev;
		A.ConsumeEvents(Ev);
		for (const FSlipEvent& X : Ev)
		{
			bHeavySide |= X.bHeavy && X.Lane != EBagLane::Center;
			if (X.Type == ESlipEventType::Hit || X.Type == ESlipEventType::Dodged || X.Type == ESlipEventType::Blocked)
			{
				const float Now = A.MakeSnapshot().Elapsed;
				MinGap = FMath::Min(MinGap, Now - LastImpact);
				LastImpact = Now;
				++Impacts;
			}
		}
	}
	TestTrue(TEXT("plenty of bags"), Impacts >= 40);
	TestTrue(TEXT("impacts at least 0.6 s apart"), MinGap >= D.MinImpactSpacing - 0.03f);
	TestFalse(TEXT("heavy bags only at the head"), bHeavySide);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraCircuitTest, "Nexora.Games.Circuit.StationsRepsAndMedals", NexoraGamesTest::Flags)
bool FNexoraCircuitTest::RunTest(const FString& Parameters)
{
	FCircuitConfig C;
	C.CountdownSeconds = 0.f;
	C.StationSeconds = 6.f;
	C.RestSeconds = 1.f;
	C.CueGapMin = 0.5f;
	C.CueGapMax = 0.6f;
	C.CueWindow = 1.f;
	FCircuitModel M(C, 7);
	M.Start();
	TestTrue(TEXT("first station"), M.MakeSnapshot().Step == ECircuitStep::Station && M.MakeSnapshot().Station == ECircuitStation::SpeedPunches);
	for (ENexoraMove Mv : { ENexoraMove::PunchLeft, ENexoraMove::PunchRight, ENexoraMove::PunchLeft, ENexoraMove::PunchRight, ENexoraMove::PunchRight, ENexoraMove::PunchLeft })
	{
		M.Move(Mv);
	}
	FCircuitSnapshot S = M.MakeSnapshot();
	TestTrue(TEXT("alternating punches count, a repeat does not"), S.Reps[0] == 5 && S.Wrong == 1);
	M.Tick(6.f);
	S = M.MakeSnapshot();
	// 6 s station: thresholds x0.3 -> bronze 4, silver 6, gold 8.
	TestTrue(TEXT("station ends with a medal; rest"), S.Medals[0] == 1 && S.Step == ECircuitStep::Rest);
	M.Tick(1.f);
	TestTrue(TEXT("second station"), M.MakeSnapshot().Station == ECircuitStation::SlipRhythm);
	for (ENexoraMove Mv : { ENexoraMove::SlipLeft, ENexoraMove::SlipRight, ENexoraMove::SlipRight, ENexoraMove::SlipLeft, ENexoraMove::PunchLeft })
	{
		M.Move(Mv);
	}
	S = M.MakeSnapshot();
	TestTrue(TEXT("alternating slips; punches ignored here"), S.Reps[1] == 3 && S.Wrong == 2);
	M.Tick(6.f);
	M.Tick(1.f);
	TestTrue(TEXT("third station"), M.MakeSnapshot().Station == ECircuitStation::GuardCounter);
	M.Tick(1.f);
	TestFalse(TEXT("no light without the guard"), M.MakeSnapshot().bCue);
	M.SetGuard(true);
	M.Tick(0.7f);
	TestTrue(TEXT("the light comes on with the guard up"), M.MakeSnapshot().bCue);
	M.Move(ENexoraMove::PunchLeft);
	M.Move(ENexoraMove::PunchRight);
	TestEqual(TEXT("left-right counter"), M.MakeSnapshot().Reps[2], 1);
	M.Tick(0.7f);
	M.Move(ENexoraMove::PunchRight);
	TestEqual(TEXT("right first is wrong"), M.MakeSnapshot().Wrong, 3);
	M.Tick(0.7f);
	M.Tick(1.1f);
	TestEqual(TEXT("a light left alone is missed"), M.MakeSnapshot().CuesMissed, 1);
	M.Tick(1.9f);
	M.Tick(1.f);
	S = M.MakeSnapshot();
	TestTrue(TEXT("fourth station"), S.Station == ECircuitStation::ComboFinisher);
	for (ENexoraMove Mv : S.Combo)
	{
		M.Move(Mv);
	}
	S = M.MakeSnapshot();
	TestTrue(TEXT("a whole combo is one rep, then a new combo"), S.Reps[3] == 1 && S.ComboProgress == 0);
	M.Move(S.Combo[0]);
	M.Move(S.Combo[1]);
	M.Move(S.Combo[2] == ENexoraMove::PunchLeft ? ENexoraMove::PunchRight : ENexoraMove::PunchLeft);
	S = M.MakeSnapshot();
	TestTrue(TEXT("a wrong move restarts the combo"), S.ComboProgress == 0 && S.Wrong == 4);
	M.Tick(6.f);
	S = M.MakeSnapshot();
	TestTrue(TEXT("finished after four stations"), S.Step == ECircuitStep::Finished);
	int32 Expected = 0;
	for (int32 i = 0; i < 4; ++i)
	{
		Expected += S.Reps[i] * C.RepPoints[i] + C.MedalPoints[S.Medals[i]];
	}
	TestEqual(TEXT("score = reps x points + medals"), S.Score, Expected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraGoalkeeperTest, "Nexora.Games.Goalkeeper.SavesGoalsAndTiming", NexoraGamesTest::Flags)
bool FNexoraGoalkeeperTest::RunTest(const FString& Parameters)
{
	FKeeperConfig C;
	C.CountdownSeconds = 0.f;
	C.Shots = 3;
	C.WaitSeconds = 1.f;
	C.AimStart = 0.8f;
	C.AimEnd = 0.4f;
	C.FlightStart = 1.f;
	C.FlightEnd = 0.6f;
	FGoalkeeperModel M(C, 11);
	M.Start();
	TArray<FKeeperEvent> E;
	M.Tick(1.01f);
	TestEqual(TEXT("the machine aims"), CountEvents<FKeeperEvent>(M, EKeeperEventType::Aiming), 1);
	const EShotAim A0 = M.MakeSnapshot().Aim;
	M.Act(ENexoraMove::PunchLeft);
	TestTrue(TEXT("moving before the kick does nothing"), CountEvents<FKeeperEvent>(M, EKeeperEventType::Early) == 1 && M.MakeSnapshot().Record.Num() == 0);
	M.Tick(0.81f);
	TestEqual(TEXT("kick"), CountEvents<FKeeperEvent>(M, EKeeperEventType::Kick), 1);
	M.Tick(0.3f);
	M.Act(KeeperMove(A0, true));
	CountEvents<FKeeperEvent>(M, EKeeperEventType::Saved, &E);
	TestTrue(TEXT("the right dive saves; quicker = more points"), E.Num() == 1 && E[0].Type == EKeeperEventType::Saved && E[0].Points >= 130 && E[0].Points <= 140);
	M.Tick(1.01f);
	const FKeeperSnapshot S1 = M.MakeSnapshot();
	TestTrue(TEXT("shorter warning on later shots"), S1.Stage == EShotStage::Aiming && FMath::IsNearlyEqual(S1.StageDuration, 0.6f, 0.01f));
	M.Tick(0.61f);
	M.Act(KeeperMove(S1.Aim, false));
	CountEvents<FKeeperEvent>(M, EKeeperEventType::Goal, &E);
	TestTrue(TEXT("the wrong dive: goal"), E.ContainsByPredicate([](const FKeeperEvent& X) { return X.Type == EKeeperEventType::Goal && !X.bTooLate; }));
	M.Tick(1.01f);
	M.Tick(0.41f);
	M.Tick(0.7f);
	CountEvents<FKeeperEvent>(M, EKeeperEventType::Goal, &E);
	TestTrue(TEXT("no move in time: goal"), E.ContainsByPredicate([](const FKeeperEvent& X) { return X.Type == EKeeperEventType::Goal && X.bTooLate; }));
	M.Tick(1.01f);
	const FKeeperSnapshot S = M.MakeSnapshot();
	TestTrue(TEXT("three shots, then the end"), S.Phase == EDrillPhase::Finished && S.Record.Num() == 3 && S.Record[0] && !S.Record[1] && !S.Record[2] && S.Saves == 1 && S.Goals == 2);
	EShotAim Dive;
	TestTrue(TEXT("a slip dives too"), FGoalkeeperModel::DiveFor(ENexoraMove::SlipRight, Dive) && Dive == EShotAim::Right);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraQuizParseTest, "Nexora.Games.Quiz.AnswersUnderstood", NexoraGamesTest::Flags)
bool FNexoraQuizParseTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Abc = { TEXT("Warm up"), TEXT("Eat a big meal"), TEXT("Skip water") };
	struct FCase { const TCHAR* Said; TArray<FString> Options; int32 Want; };
	const FCase Cases[] = {
		{ TEXT("B"), Abc, 1 }, { TEXT("Be."), Abc, 1 }, { TEXT("See."), Abc, 2 }, { TEXT("A"), Abc, 0 }, { TEXT("eh"), Abc, 0 },
		{ TEXT("I think it's C"), Abc, 2 }, { TEXT("My answer is a."), Abc, 0 }, { TEXT("option two"), Abc, 1 }, { TEXT("warm up"), Abc, 0 },
		{ TEXT("three"), { TEXT("One"), TEXT("Three"), TEXT("Five") }, 1 },
		{ TEXT("three minutes"), { TEXT("Two minutes"), TEXT("Three minutes"), TEXT("Five minutes") }, 1 },
		{ TEXT("one minute"), { TEXT("Thirty seconds"), TEXT("One minute"), TEXT("Two minutes") }, 1 },
		{ TEXT("the canvas"), { TEXT("Carpet"), TEXT("Canvas"), TEXT("Court") }, 1 },
		{ TEXT("see the ropes"), { TEXT("To protect the jaw"), TEXT("To see the ropes"), TEXT("To breathe faster") }, 1 },
		{ TEXT("hello Tobi"), Abc, -1 }, { TEXT(""), Abc, -1 }, { TEXT("a b"), Abc, -1 },
	};
	for (const FCase& C : Cases)
	{
		TestEqual(FString::Printf(TEXT("\"%s\""), C.Said), FCornerQuizModel::ParseAnswer(C.Said, C.Options), C.Want);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraQuizFlowTest, "Nexora.Games.Quiz.FlowScoringAndTimeouts", NexoraGamesTest::Flags)
bool FNexoraQuizFlowTest::RunTest(const FString& Parameters)
{
	TArray<FQuizQuestion> Pool;
	for (int32 i = 0; i < 3; ++i)
	{
		FQuizQuestion Q;
		Q.Id = FString::Printf(TEXT("q%d"), i);
		Q.Question = TEXT("?");
		Q.Options = { TEXT("Alpha"), TEXT("Bravo"), TEXT("Charlie") };
		Q.Answer = i;
		Q.AskSeconds = 2.f;
		Q.ExplainSeconds = 1.f;
		Pool.Add(Q);
	}
	FQuizConfig C;
	C.CountdownSeconds = 0.f;
	C.Questions = 3;
	C.IntroSeconds = 1.f;
	C.AnswerSeconds = 5.f;
	C.ReactSeconds = 1.f;
	C.RevealPadSeconds = 0.5f;
	FCornerQuizModel M;
	M.Reset(C, Pool, 1);
	M.Start();
	TArray<FQuizEvent> E;
	M.Tick(1.01f);
	TestEqual(TEXT("first question after the intro"), CountEvents<FQuizEvent>(M, EQuizEventType::Ask), 1);
	FQuizSnapshot S = M.MakeSnapshot();
	M.Answer(S.Question.Answer);
	TestTrue(TEXT("no answer in the first 0.3 s (a stray key)"), M.MakeSnapshot().Step == EQuizStep::Asking);
	M.Tick(2.5f);
	M.Answer(S.Question.Answer);
	CountEvents<FQuizEvent>(M, EQuizEventType::Answered, &E);
	TestTrue(TEXT("right: 100 + time bonus"), E.Num() == 1 && E[0].bCorrect && E[0].Points >= 144 && E[0].Points <= 146);
	M.Tick(2.6f);
	TestEqual(TEXT("next question after the reveal"), M.MakeSnapshot().Index, 1);
	M.Tick(7.1f);
	TestEqual(TEXT("no answer: timed out"), CountEvents<FQuizEvent>(M, EQuizEventType::TimedOut), 1);
	M.Tick(2.6f);
	S = M.MakeSnapshot();
	M.Tick(1.f);
	M.Answer((S.Question.Answer + 1) % 3);
	M.Tick(2.6f);
	S = M.MakeSnapshot();
	TestTrue(TEXT("three questions, then done"), S.Step == EQuizStep::Done && S.Correct == 1 && S.Wrong == 1 && S.TimedOut == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraQuizPersonaTest, "Nexora.Games.Quiz.QuestionsInPersonaFile", NexoraGamesTest::Flags)
bool FNexoraQuizPersonaTest::RunTest(const FString& Parameters)
{
	TArray<FQuizQuestion> Pool;
	FString Error;
	TestTrue(TEXT("questions load"), FCornerQuizModel::LoadQuestions(FPaths::Combine(FNexoraPersona::PersonaDirectory(), TEXT("Opponent01.json")), Pool, Error));
	TestTrue(TEXT("at least 16 questions"), Pool.Num() >= 16);
	FNexoraPersona P;
	FNexoraPersona::Load(TEXT("Opponent01"), P, Error);
	for (const FQuizQuestion& Q : Pool)
	{
		TestTrue(FString::Printf(TEXT("%s: three options and an answer"), *Q.Id), Q.Options.Num() == 3 && Q.Answer >= 0 && Q.Answer < 3);
		TestFalse(FString::Printf(TEXT("%s: explanation"), *Q.Id), Q.ExplainText.IsEmpty());
		TestTrue(FString::Printf(TEXT("%s: recorded"), *Q.Id), P.FindTake(Q.Id) != nullptr && P.FindTake(Q.ExplainId) != nullptr);
		for (int32 i = 0; i < Q.Options.Num(); ++i)
		{
			// Tobi reads every option aloud, and saying an option's words picks exactly that option.
			TestTrue(FString::Printf(TEXT("%s reads option %d"), *Q.Id, i), Q.AskText.Contains(Q.Options[i], ESearchCase::IgnoreCase));
			TestEqual(FString::Printf(TEXT("%s: saying \"%s\""), *Q.Id, *Q.Options[i]), FCornerQuizModel::ParseAnswer(Q.Options[i], Q.Options), i);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraBeatPadsTest, "Nexora.Games.BeatPads.ChartAndJudging", NexoraGamesTest::Flags)
bool FNexoraBeatPadsTest::RunTest(const FString& Parameters)
{
	FBeatConfig C;
	TArray<FBeatNote> A, B;
	FBeatPadsModel::BuildChart(C, 7, A);
	FBeatPadsModel::BuildChart(C, 7, B);
	TestTrue(TEXT("same seed, same chart"), A.Num() == B.Num() && A.Num() > 0 && A.Last().Time == B.Last().Time);
	TestTrue(TEXT("a full song has 120-256 notes"), A.Num() >= 120 && A.Num() <= 256);
	const float Beat = 60.f / C.Bpm, Eighth = Beat * 0.5f;
	TestTrue(TEXT("notes start after the count-in"), A[0].Time >= C.CountInBeats * Beat - 1e-3f);
	TSet<int32> Lanes;
	float LastByLane[5] = { -10.f, -10.f, -10.f, -10.f, -10.f };
	bool bGrid = true, bSorted = true, bSpaced = true;
	for (int32 i = 0; i < A.Num(); ++i)
	{
		const float Slots = (A[i].Time - C.CountInBeats * Beat) / Eighth;
		bGrid &= FMath::Abs(Slots - FMath::RoundToFloat(Slots)) < 1e-3f;
		bSorted &= i == 0 || A[i].Time > A[i - 1].Time;
		const int32 L = static_cast<int32>(A[i].Lane);
		bSpaced &= A[i].Time - LastByLane[L] >= Eighth - 1e-3f;
		LastByLane[L] = A[i].Time;
		Lanes.Add(L);
	}
	TestTrue(TEXT("on the eighth-note grid"), bGrid);
	TestTrue(TEXT("in time order"), bSorted);
	TestTrue(TEXT("a lane never twice within an eighth"), bSpaced);
	TestEqual(TEXT("all five pads used"), Lanes.Num(), 5);

	FBeatConfig D;
	D.CountdownSeconds = 0.f;
	D.Bars = 8;
	FBeatPadsModel M(D, 1);
	M.Start();
	const TArray<FBeatNote> Chart = M.GetChart();
	TArray<FBeatEvent> E;
	M.Tick(Chart[0].Time);
	M.Hit(Chart[0].Lane);
	CountEvents<FBeatEvent>(M, EBeatEventType::Judged, &E);
	TestTrue(TEXT("on the beat: perfect"), E.Num() == 1 && E[0].Judge == EBeatJudge::Perfect && E[0].Points == 300);
	M.Tick(Chart[1].Time - M.MakeSnapshot().SongTime + 0.1f);
	M.Hit(Chart[1].Lane);
	CountEvents<FBeatEvent>(M, EBeatEventType::Judged, &E);
	TestTrue(TEXT("100 ms late: good"), E.Num() == 1 && E[0].Judge == EBeatJudge::Good && E[0].Points == 150);
	M.Tick(Chart[2].Time - M.MakeSnapshot().SongTime + 0.2f);
	CountEvents<FBeatEvent>(M, EBeatEventType::Judged, &E);
	TestTrue(TEXT("left alone: miss, combo broken"), E.ContainsByPredicate([](const FBeatEvent& X) { return X.Judge == EBeatJudge::Miss; }) && M.MakeSnapshot().Combo == 0);
	M.Hit(EBeatLane::Guard);
	M.Hit(EBeatLane::SlipLeft);
	TestTrue(TEXT("moves between notes are only counted"), M.MakeSnapshot().Strays >= 1);
	// Hit the rest perfectly: the 11th in a row scores double.
	int32 Run = 0;
	bool bDouble = false;
	for (const FBeatNote& N : Chart)
	{
		if (N.Time <= M.MakeSnapshot().SongTime + 0.01f) continue;
		M.Tick(N.Time - M.MakeSnapshot().SongTime);
		M.Hit(N.Lane);
		CountEvents<FBeatEvent>(M, EBeatEventType::Judged, &E);
		for (const FBeatEvent& X : E)
		{
			if (X.Judge == EBeatJudge::Miss) { Run = 0; continue; }
			++Run;
			bDouble |= Run == 11 && X.Points == 600;
		}
	}
	TestTrue(TEXT("combo multiplier"), bDouble);
	M.Tick(3.f);
	const FBeatSnapshot S = M.MakeSnapshot();
	TestTrue(TEXT("ends after the last note, every note judged"), S.Phase == EDrillPhase::Finished && S.Perfect + S.Good + S.Miss == S.Notes);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraBeatDelayTest, "Nexora.Games.BeatPads.CameraDelay", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FNexoraBeatDelayTest::RunTest(const FString& Parameters)
{
	auto Play = [](float ReportedLate, float Delay, float InputDelay)
	{
		FBeatConfig C;
		C.CountdownSeconds = 0.01f;
		C.InputDelay = InputDelay;
		FBeatPadsModel M(C, 7);
		M.Start();
		const FBeatNote First = M.GetChart()[0];
		for (int32 I = 0; I < 4000 && M.MakeSnapshot().SongTime < First.Time + ReportedLate; ++I) M.Tick(0.01f);
		M.Hit(First.Lane, Delay);
		return M.MakeSnapshot();
	};
	TestEqual(TEXT("a key press on the beat"), Play(0.f, 0.f, 0.f).Perfect, 1);
	TestEqual(TEXT("the same move, reported 0.2 s late without allowance, is missed"), Play(0.2f, 0.f, 0.f).Miss, 1);
	const FBeatSnapshot S = Play(0.2f, 0.2f, 0.3f);
	TestEqual(TEXT("with the camera's delay it counts as on the beat"), S.Perfect, 1);
	TestEqual(TEXT("and nothing was missed meanwhile"), S.Miss, 0);
	return true;
}

#endif
