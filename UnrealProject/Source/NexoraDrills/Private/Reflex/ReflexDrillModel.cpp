// Copyright Nexora project.
#include "Reflex/ReflexDrillModel.h"

void FReflexDrillModel::Reset(const FReflexConfig& InConfig, int32 Seed)
{
	Config = InConfig;
	Config.MaxGapSeconds = FMath::Max(Config.MaxGapSeconds, Config.MinGapSeconds);
	Config.MinWindowSeconds = FMath::Clamp(Config.MinWindowSeconds, 0.2f, Config.MaxWindowSeconds);
	Random.Initialize(Seed);
	Events.Reset();
	Phase = EReflexPhase::Ready;
	bPaused = false;
	PhaseRemaining = GapRemaining = CueElapsed = 0.f;
	Cue = LastCue = EReflexCue::None;
	SameCueRun = 0;
	Window = FMath::Clamp(Config.StartWindowSeconds, Config.MinWindowSeconds, Config.MaxWindowSeconds);
	Score = Streak = BestStreak = Hits = Wrong = Late = FalseStarts = Cues = 0;
	ReactionSumMs = 0.0;
	BestReactionMs = 0.f;
	FMemory::Memzero(HitsByCue);
	FMemory::Memzero(CuesByCue);
}

FReflexEvent& FReflexDrillModel::Emit(EReflexEventType Type)
{
	FReflexEvent& E = Events.AddDefaulted_GetRef();
	E.Type = Type;
	E.Streak = Streak;
	return E;
}

void FReflexDrillModel::Start()
{
	const FReflexConfig C = Config;
	Reset(C, Random.GetInitialSeed());
	Phase = EReflexPhase::Countdown;
	PhaseRemaining = Config.CountdownSeconds;
	Emit(EReflexEventType::Started);
	if (PhaseRemaining <= 0.f)
	{
		Tick(0.f);
	}
}

void FReflexDrillModel::SetPaused(bool bInPaused)
{
	if (bPaused != bInPaused && (Phase == EReflexPhase::Countdown || Phase == EReflexPhase::Running))
	{
		bPaused = bInPaused;
		Emit(EReflexEventType::PauseChanged).bFlag = bPaused;
	}
}

void FReflexDrillModel::Finish()
{
	if (Phase == EReflexPhase::Countdown || Phase == EReflexPhase::Running)
	{
		Cue = EReflexCue::None;
		Phase = EReflexPhase::Finished;
		bPaused = false;
		PhaseRemaining = 0.f;
		Emit(EReflexEventType::Finished);
	}
}

void FReflexDrillModel::Tick(float Dt)
{
	if (bPaused || Dt < 0.f)
	{
		return;
	}
	if (Phase == EReflexPhase::Countdown)
	{
		PhaseRemaining -= Dt;
		if (PhaseRemaining <= 0.f)
		{
			Phase = EReflexPhase::Running;
			PhaseRemaining = Config.SessionSeconds;
			GapRemaining = Random.FRandRange(Config.MinGapSeconds, Config.MaxGapSeconds);
			Emit(EReflexEventType::Go);
		}
		return;
	}
	if (Phase != EReflexPhase::Running)
	{
		return;
	}
	PhaseRemaining -= Dt;
	if (PhaseRemaining <= 0.f)
	{
		Finish();
		return;
	}
	if (Cue != EReflexCue::None)
	{
		CueElapsed += Dt;
		if (CueElapsed >= Window)
		{
			Resolve(EReflexEventType::Late, EReflexCue::None);
		}
		return;
	}
	GapRemaining -= Dt;
	if (GapRemaining <= 0.f)
	{
		ShowNextCue();
	}
}

void FReflexDrillModel::ShowNextCue()
{
	TArray<EReflexCue> Options = { EReflexCue::PunchLeft, EReflexCue::PunchRight, EReflexCue::PunchLeft, EReflexCue::PunchRight };
	if (Config.bSlips) { Options.Add(EReflexCue::SlipLeft); Options.Add(EReflexCue::SlipRight); }
	if (Config.bGuard) { Options.Add(EReflexCue::Guard); }
	EReflexCue Next = Options[Random.RandRange(0, Options.Num() - 1)];
	// Never the same lamp three times in a row: it should not become predictable.
	for (int32 Try = 0; Try < 8 && Next == LastCue && SameCueRun >= 2; ++Try)
	{
		Next = Options[Random.RandRange(0, Options.Num() - 1)];
	}
	SameCueRun = Next == LastCue ? SameCueRun + 1 : 1;
	LastCue = Cue = Next;
	CueElapsed = 0.f;
	++Cues;
	++CuesByCue[static_cast<int32>(Cue)];
	FReflexEvent& E = Emit(EReflexEventType::CueShown);
	E.Cue = Cue;
}

void FReflexDrillModel::Resolve(EReflexEventType Type, EReflexCue Answer)
{
	FReflexEvent E;
	E.Type = Type;
	E.Cue = Cue;
	E.Answer = Answer;
	if (Type == EReflexEventType::Hit)
	{
		const float ReactionS = CueElapsed;
		const float Speed = FMath::Clamp(1.f - ReactionS / FMath::Max(0.01f, Window), 0.f, 1.f);
		E.Points = Config.BasePoints + FMath::RoundToInt(Config.BasePoints * Speed) + Streak * Config.StreakBonus;
		E.ReactionMs = ReactionS * 1000.f;
		Score += E.Points;
		++Hits;
		++HitsByCue[static_cast<int32>(Cue)];
		++Streak;
		BestStreak = FMath::Max(BestStreak, Streak);
		ReactionSumMs += E.ReactionMs;
		BestReactionMs = BestReactionMs <= 0.f ? E.ReactionMs : FMath::Min(BestReactionMs, E.ReactionMs);
		Window = FMath::Max(Config.MinWindowSeconds, Window - Config.WindowStepOnHit);
	}
	else
	{
		Type == EReflexEventType::Wrong ? ++Wrong : ++Late;
		Streak = 0;
		Window = FMath::Min(Config.MaxWindowSeconds, Window + Config.WindowStepOnMiss);
	}
	E.Streak = Streak;
	Events.Add(E);
	Cue = EReflexCue::None;
	GapRemaining = Random.FRandRange(Config.MinGapSeconds, Config.MaxGapSeconds);
}

void FReflexDrillModel::Act(EReflexCue Move)
{
	if (Phase != EReflexPhase::Running || bPaused || Move == EReflexCue::None)
	{
		return;
	}
	if (Cue == EReflexCue::None)
	{
		++FalseStarts;
		Emit(EReflexEventType::FalseStart).Answer = Move;
		return;
	}
	Resolve(Move == Cue ? EReflexEventType::Hit : EReflexEventType::Wrong, Move);
}

FReflexSnapshot FReflexDrillModel::MakeSnapshot() const
{
	FReflexSnapshot S;
	S.Phase = Phase;
	S.bPaused = bPaused;
	S.PhaseTimeRemaining = FMath::Max(0.f, PhaseRemaining);
	S.Score = Score;
	S.Streak = Streak;
	S.BestStreak = BestStreak;
	S.Hits = Hits;
	S.Wrong = Wrong;
	S.Late = Late;
	S.FalseStarts = FalseStarts;
	S.Cues = Cues;
	S.AverageReactionMs = Hits > 0 ? static_cast<float>(ReactionSumMs / Hits) : 0.f;
	S.BestReactionMs = BestReactionMs;
	S.Cue = Cue;
	S.CueProgress = Cue != EReflexCue::None ? FMath::Clamp(CueElapsed / FMath::Max(0.01f, Window), 0.f, 1.f) : 0.f;
	S.WindowSeconds = Window;
	FMemory::Memcpy(S.HitsByCue, HitsByCue, sizeof(HitsByCue));
	FMemory::Memcpy(S.CuesByCue, CuesByCue, sizeof(CuesByCue));
	return S;
}

const TCHAR* FReflexDrillModel::CueName(EReflexCue Cue)
{
	switch (Cue)
	{
	case EReflexCue::PunchLeft: return TEXT("LEFT");
	case EReflexCue::PunchRight: return TEXT("RIGHT");
	case EReflexCue::SlipLeft: return TEXT("SLIP LEFT");
	case EReflexCue::SlipRight: return TEXT("SLIP RIGHT");
	case EReflexCue::Guard: return TEXT("GUARD");
	default: return TEXT("");
	}
}
