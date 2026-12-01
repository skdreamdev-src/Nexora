// Copyright Nexora project.
#include "Games/GoalkeeperModel.h"

const TCHAR* FGoalkeeperModel::AimName(EShotAim A)
{
	return A == EShotAim::Left ? TEXT("LEFT") : A == EShotAim::Right ? TEXT("RIGHT") : TEXT("HIGH MIDDLE");
}

bool FGoalkeeperModel::DiveFor(ENexoraMove Move, EShotAim& OutDive)
{
	switch (Move)
	{
	case ENexoraMove::PunchLeft:
	case ENexoraMove::SlipLeft: OutDive = EShotAim::Left; return true;
	case ENexoraMove::PunchRight:
	case ENexoraMove::SlipRight: OutDive = EShotAim::Right; return true;
	case ENexoraMove::Guard: OutDive = EShotAim::Center; return true;
	default: return false;
	}
}

void FGoalkeeperModel::Reset(const FKeeperConfig& InConfig, int32 Seed)
{
	Config = InConfig;
	Random.Initialize(Seed);
	Session = FDrillSession();
	Session.CountdownSeconds = Config.CountdownSeconds;
	Session.SessionSeconds = 0.f; // ends after the last shot
	Events.Reset();
	Stage = EShotStage::Waiting;
	StageTime = 0.f;
	StageDuration = 1.f;
	Shot = 0;
	Aim = LastAim = EShotAim::Center;
	SameAimRun = 0;
	Saves = Goals = Score = Streak = BestStreak = 0;
	ReactionSumMs = 0.0;
	Record.Reset();
}

FKeeperEvent& FGoalkeeperModel::Emit(EKeeperEventType Type)
{
	FKeeperEvent& E = Events.AddDefaulted_GetRef();
	E.Type = Type;
	E.Shot = Shot;
	E.Aim = Aim;
	return E;
}

void FGoalkeeperModel::Start()
{
	Session.Start();
	Stage = EShotStage::Waiting;
	StageTime = 0.f;
	StageDuration = 1.f;
}

void FGoalkeeperModel::Finish()
{
	if (Session.Phase == EDrillPhase::Finished)
	{
		return;
	}
	Session.Finish();
	Emit(EKeeperEventType::Finished);
}

void FGoalkeeperModel::NextShot()
{
	EShotAim A = static_cast<EShotAim>(Random.RandRange(0, 2));
	if (A == LastAim && SameAimRun >= 2)
	{
		A = static_cast<EShotAim>((static_cast<int32>(A) + 1 + Random.RandRange(0, 1)) % 3);
	}
	SameAimRun = A == LastAim ? SameAimRun + 1 : 1;
	LastAim = Aim = A;
	Stage = EShotStage::Aiming;
	StageTime = 0.f;
	StageDuration = FMath::Lerp(Config.AimStart, Config.AimEnd, Ramp());
	Emit(EKeeperEventType::Aiming);
}

void FGoalkeeperModel::Resolve(bool bSaved, EShotAim Dive, bool bTooLate)
{
	const float Flight = StageDuration;
	FKeeperEvent& E = Emit(bSaved ? EKeeperEventType::Saved : EKeeperEventType::Goal);
	E.Dive = Dive;
	E.bTooLate = bTooLate;
	E.ReactionMs = StageTime * 1000.f;
	if (bSaved)
	{
		++Saves;
		const float Quick = 1.f - FMath::Clamp(StageTime / FMath::Max(Flight, 0.01f), 0.f, 1.f);
		E.Points = Config.SavePoints + FMath::RoundToInt(Config.QuickBonus * Quick) + Streak * Config.StreakBonus;
		Score += E.Points;
		++Streak;
		BestStreak = FMath::Max(BestStreak, Streak);
		ReactionSumMs += E.ReactionMs;
	}
	else
	{
		++Goals;
		Streak = 0;
	}
	Record.Add(bSaved);
	++Shot;
	Stage = EShotStage::Waiting;
	StageTime = 0.f;
	StageDuration = Config.WaitSeconds;
}

void FGoalkeeperModel::Tick(float DeltaSeconds)
{
	bool bLive = false, bTimeUp = false;
	const float Dt = Session.Advance(DeltaSeconds, bLive, bTimeUp);
	if (bLive)
	{
		Emit(EKeeperEventType::Go);
	}
	if (Dt <= 0.f)
	{
		return;
	}
	StageTime += Dt;
	if (StageTime < StageDuration)
	{
		return;
	}
	switch (Stage)
	{
	case EShotStage::Waiting:
		if (Shot >= Config.Shots)
		{
			Finish();
		}
		else
		{
			NextShot();
		}
		break;
	case EShotStage::Aiming:
		Stage = EShotStage::Flying;
		StageTime = 0.f;
		StageDuration = FMath::Lerp(Config.FlightStart, Config.FlightEnd, Ramp());
		Emit(EKeeperEventType::Kick);
		break;
	case EShotStage::Flying:
		StageTime = StageDuration;
		Resolve(false, Aim, true);
		break;
	}
}

void FGoalkeeperModel::Act(ENexoraMove Move)
{
	EShotAim Dive;
	if (!Session.IsRunning() || !DiveFor(Move, Dive))
	{
		return;
	}
	if (Stage != EShotStage::Flying)
	{
		if (Stage == EShotStage::Aiming)
		{
			Emit(EKeeperEventType::Early);
		}
		return;
	}
	Resolve(Dive == Aim, Dive, false);
}

FKeeperSnapshot FGoalkeeperModel::MakeSnapshot() const
{
	FKeeperSnapshot S;
	S.Phase = Session.Phase;
	S.bPaused = Session.bPaused;
	S.PhaseRemaining = Session.PhaseRemaining;
	S.Shot = Shot;
	S.Stage = Stage;
	S.StageTime = StageTime;
	S.StageDuration = StageDuration;
	S.Aim = Aim;
	S.Saves = Saves;
	S.Goals = Goals;
	S.Score = Score;
	S.Streak = Streak;
	S.BestStreak = BestStreak;
	S.AverageReactionMs = Saves > 0 ? static_cast<float>(ReactionSumMs / Saves) : 0.f;
	S.Record = Record;
	return S;
}
