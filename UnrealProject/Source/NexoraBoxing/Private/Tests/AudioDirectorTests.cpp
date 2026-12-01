// Copyright Nexora project. Tests for the audio director's decisions (cue choice, variation,
// music state, ducking). The mix itself is verified by recording the game's output in the
// audio smoke test (Scripts/run_audio_smoke_test.ps1).
#include "Misc/AutomationTest.h"
#include "Audio/BoxingAudioDirectorModel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NexoraAudioTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	FBoxingCombatEvent AudioEvent(EBoxingEventType Type, int32 Combo = 0)
	{
		FBoxingCombatEvent E;
		E.Type = Type;
		E.Combo = Combo;
		return E;
	}

	FBoxingAudioDirectorModel WithAssets(int32 Seed = 3)
	{
		FBoxingAudioDirectorModel M(Seed);
		for (int32 i = 0; i < static_cast<int32>(EBoxingCue::Count); ++i)
		{
			M.SetVariantCount(static_cast<EBoxingCue>(i), 5);
		}
		return M;
	}
}

using namespace NexoraAudioTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraAudioCuesTest, "Nexora.Audio.CuesForCombatEventsVaried", NexoraAudioTest::Flags)
bool FNexoraAudioCuesTest::RunTest(const FString& Parameters)
{
	FBoxingAudioDirectorModel M = WithAssets();
	const TPair<EBoxingEventType, EBoxingCue> Map[] = {
		{ EBoxingEventType::PunchLanded, EBoxingCue::PunchLand }, { EBoxingEventType::PunchCounter, EBoxingCue::PunchCounter },
		{ EBoxingEventType::PunchBlocked, EBoxingCue::PunchBlocked }, { EBoxingEventType::PlayerHit, EBoxingCue::PlayerHit },
		{ EBoxingEventType::PlayerBlocked, EBoxingCue::PlayerBlock }, { EBoxingEventType::PlayerDodged, EBoxingCue::Whoosh },
		{ EBoxingEventType::OpponentWindUp, EBoxingCue::StepIn }, { EBoxingEventType::OpponentGuardBroken, EBoxingCue::GuardBreak },
		{ EBoxingEventType::OpponentStunned, EBoxingCue::Stagger }, { EBoxingEventType::RoundStarted, EBoxingCue::BellStart },
		{ EBoxingEventType::RoundEnded, EBoxingCue::BellEnd },
	};
	for (const auto& P : Map)
	{
		M.OnCombatEvent(AudioEvent(P.Key));
		TArray<FBoxingCueRequest> R;
		M.ConsumeRequests(R);
		TestTrue(FString::Printf(TEXT("cue for event %d"), static_cast<int32>(P.Key)), R.Num() == 1 && R[0].Cue == P.Value);
	}
	// The player's own hits are close; the opponent's sounds come from him.
	TArray<FBoxingCueRequest> R;
	M.OnCombatEvent(AudioEvent(EBoxingEventType::PlayerHit));
	M.OnCombatEvent(AudioEvent(EBoxingEventType::PunchLanded));
	M.ConsumeRequests(R);
	TestTrue(TEXT("spaces"), R[0].Space == ECueSpace::Player && R[1].Space == ECueSpace::Opponent);

	// 200 landed punches: no variant twice in a row, none twice within three, all variants used,
	// pitch within +-4 %, level within -1.5..+2 dB.
	R.Reset();
	for (int32 i = 0; i < 200; ++i)
	{
		M.OnCombatEvent(AudioEvent(EBoxingEventType::PunchLanded, 1 + i % 5));
	}
	M.ConsumeRequests(R);
	TSet<int32> Used;
	for (int32 i = 0; i < R.Num(); ++i)
	{
		Used.Add(R[i].Variant);
		if (i > 0 && R[i].Variant == R[i - 1].Variant) AddError(TEXT("same variant twice in a row"));
		if (i > 1 && R[i].Variant == R[i - 2].Variant) AddError(TEXT("same variant within three"));
		if (R[i].Pitch < 0.96f || R[i].Pitch > 1.04f) AddError(TEXT("pitch variation out of range"));
		if (R[i].VolumeDb < -1.5f || R[i].VolumeDb > 2.f) AddError(TEXT("level variation out of range"));
	}
	TestEqual(TEXT("all variants used"), Used.Num(), 5);

	// A cue without assets is silently skipped.
	FBoxingAudioDirectorModel Empty(1);
	Empty.OnCombatEvent(AudioEvent(EBoxingEventType::PunchLanded));
	R.Reset();
	Empty.ConsumeRequests(R);
	TestEqual(TEXT("no asset, no request"), R.Num(), 0);
	// One variant: always that one.
	Empty.SetVariantCount(EBoxingCue::BellStart, 1);
	Empty.OnCombatEvent(AudioEvent(EBoxingEventType::RoundStarted));
	Empty.OnCombatEvent(AudioEvent(EBoxingEventType::RoundStarted));
	Empty.ConsumeRequests(R);
	TestTrue(TEXT("single variant repeats"), R.Num() == 2 && R[0].Variant == 0 && R[1].Variant == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraAudioMusicDuckTest, "Nexora.Audio.MusicStatesAndDialogueDuck", NexoraAudioTest::Flags)
bool FNexoraAudioMusicDuckTest::RunTest(const FString& Parameters)
{
	FBoxingAudioDirectorModel M = WithAssets();
	FBoxingCombatSnapshot S;
	S.Phase = EBoxingSessionPhase::Countdown;
	S.PhaseTimeRemaining = 3.f;
	TArray<FBoxingCueRequest> R;
	// Countdown: one tick per second.
	for (float T = 3.f; T > 0.f; T -= 0.1f)
	{
		S.PhaseTimeRemaining = T;
		M.Tick(0.1f, S, false);
	}
	M.ConsumeRequests(R);
	TestEqual(TEXT("three countdown ticks"), R.FilterByPredicate([](const FBoxingCueRequest& X) { return X.Cue == EBoxingCue::CountdownTick; }).Num(), 3);
	TestEqual(TEXT("calm music before the round"), M.GetMusicMood(), EMusicMood::Calm);

	// A round: the fight layer fades in over the crossfade time, the calm layer out.
	S.Phase = EBoxingSessionPhase::Fighting;
	M.Tick(1.f, S, false);
	TestTrue(TEXT("crossfading"), M.GetFightLayer() > 0.f && M.GetFightLayer() < 1.f && M.GetCalmLayer() > 0.f);
	for (int32 i = 0; i < 30; ++i) M.Tick(0.1f, S, false);
	TestTrue(TEXT("fight music"), M.GetFightLayer() == 1.f && M.GetCalmLayer() == 0.f);
	// Pause muffles the music; the break returns to the calm layer.
	S.bPaused = true;
	for (int32 i = 0; i < 30; ++i) M.Tick(0.1f, S, false);
	TestTrue(TEXT("paused music quieter"), M.GetMusicMasterScale() < 0.5f);
	S.bPaused = false;
	S.Phase = EBoxingSessionPhase::RoundBreak;
	for (int32 i = 0; i < 30; ++i) M.Tick(0.1f, S, false);
	TestTrue(TEXT("break: calm again"), M.GetCalmLayer() == 1.f && M.GetMusicMasterScale() > 0.9f);

	// Ducking: starts with speech, holds over short gaps, releases after it.
	M.Tick(0.05f, S, true);
	TestTrue(TEXT("duck starts"), M.IsDucking() && M.DuckStarted());
	M.Tick(0.05f, S, true);
	TestFalse(TEXT("start reported once"), M.DuckStarted());
	M.Tick(0.3f, S, false);
	TestTrue(TEXT("holds across a pause between sentences"), M.IsDucking());
	M.Tick(0.4f, S, false);
	TestTrue(TEXT("releases after speech"), !M.IsDucking() && M.DuckEnded());
	return true;
}

#endif
