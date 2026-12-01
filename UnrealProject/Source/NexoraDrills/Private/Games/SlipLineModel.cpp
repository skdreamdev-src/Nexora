// Copyright Nexora project.
#include "Games/SlipLineModel.h"

void FSlipLineModel::Reset(const FSlipConfig& InConfig, int32 Seed)
{
	Config = InConfig;
	Random.Initialize(Seed);
	Session = FDrillSession();
	Session.CountdownSeconds = Config.CountdownSeconds;
	Session.SessionSeconds = Config.SessionSeconds;
	Events.Reset();
	Bags.Reset();
	SpawnIn = 0.2f;
	LastImpactAt = -10.f;
	LastSlipAt = -100.f;
	LastSlipDir = 0;
	bGuard = false;
	NextId = 1;
	LastLane = EBagLane::Center;
	SameLaneRun = 0;
	Score = Dodged = Blocked = Hits = Streak = BestStreak = 0;
	Lives = Config.Lives;
}

FSlipEvent& FSlipLineModel::Emit(ESlipEventType Type)
{
	FSlipEvent& E = Events.AddDefaulted_GetRef();
	E.Type = Type;
	E.Lives = Lives;
	return E;
}

void FSlipLineModel::Start()
{
	Session.Start();
}

void FSlipLineModel::Finish()
{
	if (Session.Phase == EDrillPhase::Finished)
	{
		return;
	}
	Session.Finish();
	Bags.Reset();
	Emit(ESlipEventType::Finished);
}

int32 FSlipLineModel::AddBag(EBagLane Lane, bool bHeavy, float TimeToImpact)
{
	FIncomingBag& B = Bags.AddDefaulted_GetRef();
	B.Id = NextId++;
	B.Lane = bHeavy ? EBagLane::Center : Lane;
	B.bHeavy = bHeavy;
	B.TimeToImpact = TimeToImpact;
	B.Approach = TimeToImpact;
	LastImpactAt = FMath::Max(LastImpactAt, Session.Elapsed + TimeToImpact);
	return B.Id;
}

void FSlipLineModel::Spawn()
{
	const float P = Session.Progress();
	const float Approach = FMath::Lerp(Config.StartApproach, Config.EndApproach, P);
	// Keep impacts apart so a slip can be finished before the next bag arrives.
	if (Session.Elapsed + Approach < LastImpactAt + Config.MinImpactSpacing)
	{
		SpawnIn = LastImpactAt + Config.MinImpactSpacing - (Session.Elapsed + Approach) + 0.01f;
		return;
	}
	const bool bHeavy = Random.FRand() < Config.HeavyChance;
	EBagLane Lane = EBagLane::Center;
	if (!bHeavy)
	{
		Lane = static_cast<EBagLane>(Random.RandRange(0, 2));
		if (Lane == LastLane && SameLaneRun >= 2)
		{
			Lane = static_cast<EBagLane>((static_cast<int32>(Lane) + 1 + Random.RandRange(0, 1)) % 3);
		}
	}
	SameLaneRun = Lane == LastLane ? SameLaneRun + 1 : 1;
	LastLane = Lane;
	FSlipEvent& E = Emit(ESlipEventType::Spawned);
	E.BagId = AddBag(Lane, bHeavy, Approach);
	E.Lane = Lane;
	E.bHeavy = bHeavy;
	SpawnIn = FMath::Lerp(Config.StartGap, Config.EndGap, P) * Random.FRandRange(0.85f, 1.15f);
}

void FSlipLineModel::Slip(int32 Direction)
{
	if (!Session.IsRunning() || Direction == 0)
	{
		return;
	}
	LastSlipAt = Session.Elapsed;
	LastSlipDir = Direction > 0 ? 1 : -1;
}

void FSlipLineModel::Impact(const FIncomingBag& Bag)
{
	const float SlipAge = Session.Elapsed - LastSlipAt;
	const int32 Escape = EscapeDirection(Bag.Lane);
	const bool bSlipOk = SlipAge >= 0.f && SlipAge <= Config.SlipWindow && (Escape == 0 ? LastSlipDir != 0 : LastSlipDir == Escape);
	ESlipEventType Result = ESlipEventType::Hit;
	int32 Points = 0;
	if (Bag.bHeavy ? bGuard : bSlipOk)
	{
		Result = Bag.bHeavy ? ESlipEventType::Blocked : ESlipEventType::Dodged;
		Points = (Bag.bHeavy ? Config.BlockPoints : Config.DodgePoints) + Streak * Config.StreakBonus;
		Score += Points;
		++Streak;
		BestStreak = FMath::Max(BestStreak, Streak);
		(Bag.bHeavy ? Blocked : Dodged)++;
	}
	else
	{
		++Hits;
		--Lives;
		Streak = 0;
	}
	FSlipEvent& E = Emit(Result);
	E.BagId = Bag.Id;
	E.Lane = Bag.Lane;
	E.bHeavy = Bag.bHeavy;
	E.Points = Points;
	E.Lives = Lives;
}

void FSlipLineModel::Tick(float DeltaSeconds)
{
	bool bLive = false, bTimeUp = false;
	const float Dt = Session.Advance(DeltaSeconds, bLive, bTimeUp);
	if (bLive)
	{
		Emit(ESlipEventType::Go);
	}
	if (Dt <= 0.f)
	{
		if (bTimeUp) Finish();
		return;
	}
	for (int32 i = 0; i < Bags.Num();)
	{
		Bags[i].TimeToImpact -= Dt;
		if (Bags[i].TimeToImpact <= 0.f)
		{
			const FIncomingBag Bag = Bags[i];
			Bags.RemoveAt(i);
			Impact(Bag);
			if (Lives <= 0)
			{
				Finish();
				return;
			}
			continue;
		}
		++i;
	}
	SpawnIn -= Dt;
	if (Config.bAutoSpawn && SpawnIn <= 0.f)
	{
		Spawn();
	}
	if (bTimeUp)
	{
		Finish();
	}
}

FSlipSnapshot FSlipLineModel::MakeSnapshot() const
{
	FSlipSnapshot S;
	S.Phase = Session.Phase;
	S.bPaused = Session.bPaused;
	S.PhaseRemaining = Session.PhaseRemaining;
	S.Elapsed = Session.Elapsed;
	S.Score = Score;
	S.Lives = Lives;
	S.Dodged = Dodged;
	S.Blocked = Blocked;
	S.Hits = Hits;
	S.Streak = Streak;
	S.BestStreak = BestStreak;
	S.bGuard = bGuard;
	S.Bags = Bags;
	return S;
}
