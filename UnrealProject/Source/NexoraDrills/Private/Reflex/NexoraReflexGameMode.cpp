// Copyright Nexora project.
#include "Reflex/NexoraReflexGameMode.h"

#include "HAL/PlatformTime.h"
#include "NexoraLog.h"
#include "Reflex/NexoraReflexActors.h"
#include "Sound/SoundBase.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

static_assert(static_cast<uint8>(EReflexCue::PunchLeft) == static_cast<uint8>(ENexoraMove::PunchLeft)
	&& static_cast<uint8>(EReflexCue::Guard) == static_cast<uint8>(ENexoraMove::Guard), "Reflex cues mirror the drill moves");

ANexoraReflexGameMode::ANexoraReflexGameMode()
{
	ActivityId = TEXT("ReflexLights");
	Title = LOCTEXT("ReflexTitle", "Reflex Lights");
}

void ANexoraReflexGameMode::SetupScene()
{
	for (int32 i = 1; i <= 5; ++i)
	{
		if (USoundBase* S = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_PunchBlocked_%02d"), i))) HitSounds.Add(S);
	}
	// The board stands where the opponent usually is, facing the player (its +X toward the player).
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Board = GetWorld()->SpawnActor<ANexoraReflexBoard>(ANexoraReflexBoard::StaticClass(), Floor + Fwd * 175.f, (-Fwd).Rotation(), P);
}

void ANexoraReflexGameMode::BeginSession()
{
	FReflexConfig C;
	if (bSmoke)
	{
		C.CountdownSeconds = 1.f;
		C.SessionSeconds = 20.f;
		Model.Reset(C, 4242);
	}
	else
	{
		const float K = DifficultyFactor();
		C.StartWindowSeconds /= K;
		C.MinWindowSeconds /= K;
		Model.Reset(C, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	}
	Model.Start();
	SmokeCueAge = -1.f;
}

void ANexoraReflexGameMode::OnMove(ENexoraMove Move)
{
	Model.Act(static_cast<EReflexCue>(Move));
}

EDrillPhase ANexoraReflexGameMode::GetPhase() const
{
	return static_cast<EDrillPhase>(Model.MakeSnapshot().Phase);
}

float ANexoraReflexGameMode::GetPhaseRemaining() const
{
	return Model.MakeSnapshot().PhaseTimeRemaining;
}

void ANexoraReflexGameMode::HandleEvent(const FReflexEvent& E)
{
	switch (E.Type)
	{
	case EReflexEventType::Go: PlayCue(SoundBellStart); break;
	case EReflexEventType::CueShown: PlayCue(SoundTick, 0.8f, E.Cue == EReflexCue::Guard ? 0.8f : 1.1f); break;
	case EReflexEventType::Hit:
		if (HitSounds.Num()) PlayCue(HitSounds[HitSoundIndex++ % HitSounds.Num()], 0.9f, 1.f + 0.02f * FMath::Min(E.Streak, 10));
		if (Board) Board->Flash(true);
		Feedback(FString::Printf(TEXT("%.0f ms   +%d"), E.ReactionMs, E.Points), FLinearColor(0.3f, 1.f, 0.45f));
		break;
	case EReflexEventType::Wrong:
		PlayCue(SoundBack, 0.9f);
		if (Board) Board->Flash(false);
		Feedback(FString::Printf(TEXT("WRONG - it was %s"), FReflexDrillModel::CueName(E.Cue)), FLinearColor(1.f, 0.25f, 0.2f));
		break;
	case EReflexEventType::Late:
		PlayCue(SoundBack, 0.9f);
		if (Board) Board->Flash(false);
		Feedback(TEXT("TOO LATE"), FLinearColor(1.f, 0.55f, 0.1f));
		break;
	case EReflexEventType::Finished:
		PlayCue(SoundBellEnd);
		break;
	default:
		break;
	}
}

void ANexoraReflexGameMode::TickSession(float DeltaSeconds)
{
	Model.Tick(DeltaSeconds);
	TArray<FReflexEvent> Events;
	Model.ConsumeEvents(Events);
	for (const FReflexEvent& E : Events)
	{
		HandleEvent(E);
	}
	const FReflexSnapshot S = Model.MakeSnapshot();
	if (Board)
	{
		Board->ShowCue(S.Cue, S.CueProgress);
	}
}

void ANexoraReflexGameMode::FillHud(FNexoraDrillHud& Out) const
{
	const FReflexSnapshot S = Model.MakeSnapshot();
	const int32 Secs = FMath::CeilToInt(S.PhaseTimeRemaining);
	Out.Title = TEXT("REFLEX LIGHTS");
	Out.Status = FString::Printf(TEXT("%d:%02d     %d pts     streak %d"), Secs / 60, Secs % 60, S.Score, S.Streak);
	Out.Instructions = TEXT("Answer each lamp: punch the lit pad, slip toward the arrow, guard on red.");
	if (S.Phase == EReflexPhase::Running && S.Cue != EReflexCue::None)
	{
		// The call on screen too (accessibility): the lamp's word and a shrinking timer.
		Out.Call = FString(FReflexDrillModel::CueName(S.Cue)) + TEXT("!");
		Out.CallBar = 1.f - S.CueProgress;
	}
	Out.Footer = FString::Printf(TEXT("Hits %d   wrong %d   late %d   average %s"), S.Hits, S.Wrong, S.Late,
		S.AverageReactionMs > 0.f ? *FString::Printf(TEXT("%.0f ms"), S.AverageReactionMs) : TEXT("-"));
	Out.Hints = TEXT("Q / E punch   A / D slip   SPACE guard   Esc pause   (or the webcam)");
}

void ANexoraReflexGameMode::GetResults(TArray<FText>& OutLines) const
{
	const FReflexSnapshot S = Model.MakeSnapshot();
	auto CueLine = [&S](EReflexCue C)
	{
		const int32 I = static_cast<int32>(C);
		return FString::Printf(TEXT("%s %d/%d"), FReflexDrillModel::CueName(C), S.HitsByCue[I], S.CuesByCue[I]);
	};
	OutLines = {
		FText::Format(LOCTEXT("RScore", "Score   {0}"), S.Score),
		FText::Format(LOCTEXT("RHits", "Hits   {0} of {1} ({2}%)   best streak {3}"), S.Hits, S.Cues, S.Cues > 0 ? FMath::RoundToInt(100.f * S.Hits / S.Cues) : 0, S.BestStreak),
		FText::Format(LOCTEXT("RTime", "Reaction   average {0} ms, best {1} ms (from the lamp to your move as the game received it)"),
			FMath::RoundToInt(S.AverageReactionMs), FMath::RoundToInt(S.BestReactionMs)),
		FText::FromString(FString::Printf(TEXT("By lamp   %s   %s   %s   %s   %s"), *CueLine(EReflexCue::PunchLeft), *CueLine(EReflexCue::PunchRight),
			*CueLine(EReflexCue::SlipLeft), *CueLine(EReflexCue::SlipRight), *CueLine(EReflexCue::Guard))),
	};
}

// ---------------------------------------------------------------- smoke test

void ANexoraReflexGameMode::SmokeStep(float DeltaSeconds)
{
	const FReflexSnapshot S = Model.MakeSnapshot();
	if (S.Phase != EReflexPhase::Running || S.Cue == EReflexCue::None)
	{
		SmokeCueAge = -1.f;
		return;
	}
	bSmokeLitSeen |= Board && Board->GetLampLevel(S.Cue) > 0.5f;
	SmokeCueAge = SmokeCueAge < 0.f ? 0.f : SmokeCueAge + DeltaSeconds;
	// A scripted player: answers after 350 ms; every tenth answer is deliberately wrong.
	if (SmokeCueAge >= 0.35f)
	{
		++SmokeAnswers;
		const EReflexCue Wrong = S.Cue == EReflexCue::PunchLeft ? EReflexCue::PunchRight : EReflexCue::PunchLeft;
		Move(static_cast<ENexoraMove>(SmokeAnswers % 10 == 0 ? Wrong : S.Cue));
		GuardReleased();
		SmokeCueAge = -1.f;
	}
}

bool ANexoraReflexGameMode::SmokeWantsShot() const
{
	const FReflexSnapshot S = Model.MakeSnapshot();
	return S.Cue != EReflexCue::None && SmokeCueAge > 0.05f && Board && Board->GetLampLevel(S.Cue) > 0.5f;
}

FString ANexoraReflexGameMode::SmokeVerdict() const
{
	const FReflexSnapshot S = Model.MakeSnapshot();
	if (S.Cues < 8) return FString::Printf(TEXT("only %d cues in 20 s"), S.Cues);
	if (S.Hits < S.Cues * 0.7f) return FString::Printf(TEXT("only %d hits of %d"), S.Hits, S.Cues);
	if (S.Wrong < 1) return TEXT("the deliberately wrong answers were not counted");
	if (S.AverageReactionMs < 300.f || S.AverageReactionMs > 700.f) return FString::Printf(TEXT("average reaction %.0f ms, expected about 350-450"), S.AverageReactionMs);
	if (!bSmokeLitSeen) return TEXT("the board never lit a lamp");
	return FString();
}

FString ANexoraReflexGameMode::SmokeSummary() const
{
	const FReflexSnapshot S = Model.MakeSnapshot();
	return FString::Printf(TEXT("cues=%d hits=%d wrong=%d late=%d score=%d avg_ms=%.0f best_streak=%d"),
		S.Cues, S.Hits, S.Wrong, S.Late, S.Score, S.AverageReactionMs, S.BestStreak);
}

#undef LOCTEXT_NAMESPACE
