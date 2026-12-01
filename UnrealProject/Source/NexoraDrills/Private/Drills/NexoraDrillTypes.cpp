// Copyright Nexora project.
#include "Drills/NexoraDrillTypes.h"

const TCHAR* NexoraMoveName(ENexoraMove Move)
{
	switch (Move)
	{
	case ENexoraMove::PunchLeft: return TEXT("LEFT PUNCH");
	case ENexoraMove::PunchRight: return TEXT("RIGHT PUNCH");
	case ENexoraMove::SlipLeft: return TEXT("SLIP LEFT");
	case ENexoraMove::SlipRight: return TEXT("SLIP RIGHT");
	case ENexoraMove::Guard: return TEXT("GUARD");
	default: return TEXT("-");
	}
}

void FDrillSession::Start()
{
	bPaused = false;
	Elapsed = 0.f;
	if (CountdownSeconds > 0.f)
	{
		Phase = EDrillPhase::Countdown;
		PhaseRemaining = CountdownSeconds;
	}
	else
	{
		Phase = EDrillPhase::Running;
		PhaseRemaining = SessionSeconds;
	}
}

float FDrillSession::Advance(float DeltaSeconds, bool& bWentLive, bool& bTimeUp)
{
	bWentLive = false;
	bTimeUp = false;
	if (bPaused || DeltaSeconds <= 0.f)
	{
		return 0.f;
	}
	if (Phase == EDrillPhase::Countdown)
	{
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining > 0.f)
		{
			return 0.f;
		}
		DeltaSeconds = -PhaseRemaining;
		Phase = EDrillPhase::Running;
		PhaseRemaining = SessionSeconds;
		bWentLive = true;
	}
	if (Phase != EDrillPhase::Running)
	{
		return 0.f;
	}
	Elapsed += DeltaSeconds;
	if (SessionSeconds > 0.f)
	{
		PhaseRemaining -= DeltaSeconds;
		if (PhaseRemaining <= 0.f)
		{
			PhaseRemaining = 0.f;
			bTimeUp = true;
		}
	}
	return DeltaSeconds;
}

void FDrillSession::Finish()
{
	Phase = EDrillPhase::Finished;
	PhaseRemaining = 0.f;
	bPaused = false;
}
