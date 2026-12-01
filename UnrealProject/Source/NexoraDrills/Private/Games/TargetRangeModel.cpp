// Copyright Nexora project.
#include "Games/TargetRangeModel.h"

void FTargetRangeModel::Reset(const FRangeConfig& InConfig, int32 Seed)
{
	Config = InConfig;
	Random.Initialize(Seed);
	Session = FDrillSession();
	Session.CountdownSeconds = Config.CountdownSeconds;
	Session.SessionSeconds = Config.SessionSeconds;
	Events.Reset();
	Targets.Reset();
	SpawnIn = 0.3f;
	NextId = 1;
	DecoysInRow = 0;
	Score = Hits = Perfect = GoldHits = Whiffs = Escaped = DecoyHits = DecoysAvoided = Streak = BestStreak = 0;
	AccuracySum = 0.0;
}

FRangeEvent& FTargetRangeModel::Emit(ERangeEventType Type)
{
	FRangeEvent& E = Events.AddDefaulted_GetRef();
	E.Type = Type;
	return E;
}

void FTargetRangeModel::Start()
{
	Session.Start();
}

void FTargetRangeModel::Finish()
{
	if (Session.Phase == EDrillPhase::Finished)
	{
		return;
	}
	Session.Finish();
	Targets.Reset();
	Emit(ERangeEventType::Finished);
}

int32 FTargetRangeModel::AddTarget(float X, float Speed, ETargetKind Kind)
{
	FRangeTarget& T = Targets.AddDefaulted_GetRef();
	T.Id = NextId++;
	T.X = X;
	T.Speed = Speed;
	T.Kind = Kind;
	return T.Id;
}

void FTargetRangeModel::Spawn()
{
	const float P = Session.Progress();
	const float Dir = Random.FRand() < 0.5f ? 1.f : -1.f;
	const float Speed = FMath::Lerp(Config.StartSpeed, Config.EndSpeed, P) * Random.FRandRange(0.85f, 1.15f);
	ETargetKind Kind = ETargetKind::Normal;
	const float Roll = Random.FRand();
	if (Roll < Config.DecoyChance && DecoysInRow < 2)
	{
		Kind = ETargetKind::Decoy;
	}
	else if (Roll < Config.DecoyChance + Config.GoldChance)
	{
		Kind = ETargetKind::Gold;
	}
	DecoysInRow = Kind == ETargetKind::Decoy ? DecoysInRow + 1 : 0;
	FRangeEvent& E = Emit(ERangeEventType::Spawned);
	E.TargetId = AddTarget(-Dir * Config.Extent, Dir * Speed, Kind);
	E.Kind = Kind;
}

void FTargetRangeModel::Tick(float DeltaSeconds)
{
	bool bLive = false, bTimeUp = false;
	const float Dt = Session.Advance(DeltaSeconds, bLive, bTimeUp);
	if (bLive)
	{
		Emit(ERangeEventType::Go);
	}
	if (Dt <= 0.f)
	{
		if (bTimeUp) Finish();
		return;
	}
	for (FRangeTarget& T : Targets)
	{
		T.X += T.Speed * Dt;
	}
	for (int32 i = Targets.Num() - 1; i >= 0; --i)
	{
		const FRangeTarget& T = Targets[i];
		if (FMath::Abs(T.X) <= Config.Extent + 1.f)
		{
			continue;
		}
		if (T.Kind == ETargetKind::Decoy)
		{
			++DecoysAvoided;
		}
		else
		{
			++Escaped;
			Streak = 0;
			FRangeEvent& E = Emit(ERangeEventType::Escaped);
			E.TargetId = T.Id;
			E.Kind = T.Kind;
		}
		Targets.RemoveAt(i);
	}
	SpawnIn -= Dt;
	if (Config.bAutoSpawn && SpawnIn <= 0.f && Targets.Num() < Config.MaxTargets)
	{
		Spawn();
		SpawnIn = FMath::Lerp(Config.StartGap, Config.EndGap, Session.Progress()) * Random.FRandRange(0.8f, 1.2f);
	}
	if (bTimeUp)
	{
		Finish();
	}
}

void FTargetRangeModel::Punch(int32 Hand)
{
	if (!Session.IsRunning())
	{
		return;
	}
	Hand = FMath::Clamp(Hand, 0, 1);
	const float Centre = ZoneCentre(Hand);
	int32 Best = INDEX_NONE;
	float BestDist = Config.ZoneHalf;
	for (int32 i = 0; i < Targets.Num(); ++i)
	{
		const float D = FMath::Abs(Targets[i].X - Centre);
		if (D <= BestDist)
		{
			BestDist = D;
			Best = i;
		}
	}
	if (Best == INDEX_NONE)
	{
		++Whiffs;
		Streak = 0;
		FRangeEvent& E = Emit(ERangeEventType::Whiff);
		E.Hand = Hand;
		return;
	}
	const FRangeTarget T = Targets[Best];
	Targets.RemoveAt(Best);
	if (T.Kind == ETargetKind::Decoy)
	{
		++DecoyHits;
		Streak = 0;
		Score = FMath::Max(0, Score - Config.DecoyPenalty);
		FRangeEvent& E = Emit(ERangeEventType::DecoyHit);
		E.TargetId = T.Id;
		E.Kind = T.Kind;
		E.Hand = Hand;
		E.X = T.X;
		E.Points = -Config.DecoyPenalty;
		return;
	}
	const float Accuracy = 1.f - BestDist / Config.ZoneHalf;
	int32 Points = FMath::RoundToInt(Config.BasePoints * (0.5f + 0.5f * Accuracy));
	if (T.Kind == ETargetKind::Gold)
	{
		Points *= 2;
		++GoldHits;
	}
	Points += Streak * Config.StreakBonus;
	Score += Points;
	++Hits;
	++Streak;
	BestStreak = FMath::Max(BestStreak, Streak);
	AccuracySum += Accuracy;
	if (Accuracy >= Config.PerfectAccuracy)
	{
		++Perfect;
	}
	FRangeEvent& E = Emit(ERangeEventType::Hit);
	E.TargetId = T.Id;
	E.Kind = T.Kind;
	E.Hand = Hand;
	E.X = T.X;
	E.Accuracy = Accuracy;
	E.Points = Points;
}

FRangeSnapshot FTargetRangeModel::MakeSnapshot() const
{
	FRangeSnapshot S;
	S.Phase = Session.Phase;
	S.bPaused = Session.bPaused;
	S.PhaseRemaining = Session.PhaseRemaining;
	S.Score = Score;
	S.Hits = Hits;
	S.Perfect = Perfect;
	S.GoldHits = GoldHits;
	S.Whiffs = Whiffs;
	S.Escaped = Escaped;
	S.DecoyHits = DecoyHits;
	S.DecoysAvoided = DecoysAvoided;
	S.Streak = Streak;
	S.BestStreak = BestStreak;
	S.AverageAccuracy = Hits > 0 ? static_cast<float>(AccuracySum / Hits) : 0.f;
	S.Targets = Targets;
	return S;
}
