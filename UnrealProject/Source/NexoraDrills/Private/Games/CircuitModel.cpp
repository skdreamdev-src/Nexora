// Copyright Nexora project.
#include "Games/CircuitModel.h"

namespace
{
	using CM = ENexoraMove;
	// Four-move combos from punches and slips (the guard is held, not "thrown", so it is left out).
	const ENexoraMove CircuitCombos[][4] = {
		{ CM::PunchLeft, CM::PunchRight, CM::PunchLeft, CM::PunchRight },
		{ CM::PunchLeft, CM::PunchRight, CM::SlipLeft, CM::PunchRight },
		{ CM::PunchLeft, CM::PunchLeft, CM::PunchRight, CM::SlipRight },
		{ CM::SlipLeft, CM::PunchRight, CM::PunchLeft, CM::PunchRight },
		{ CM::PunchLeft, CM::PunchRight, CM::SlipRight, CM::PunchLeft },
		{ CM::SlipRight, CM::PunchLeft, CM::PunchRight, CM::PunchLeft },
	};
	constexpr int32 CircuitComboCount = UE_ARRAY_COUNT(CircuitCombos);
}

const TCHAR* FCircuitModel::StationName(ECircuitStation S)
{
	switch (S)
	{
	case ECircuitStation::SpeedPunches: return TEXT("Speed punches");
	case ECircuitStation::SlipRhythm: return TEXT("Slip rhythm");
	case ECircuitStation::GuardCounter: return TEXT("Guard and counter");
	case ECircuitStation::ComboFinisher: return TEXT("Combo finisher");
	default: return TEXT("-");
	}
}

const TCHAR* FCircuitModel::MedalName(int32 Medal)
{
	return Medal >= 3 ? TEXT("gold") : Medal == 2 ? TEXT("silver") : Medal == 1 ? TEXT("bronze") : TEXT("no medal");
}

void FCircuitModel::Reset(const FCircuitConfig& InConfig, int32 Seed)
{
	Config = InConfig;
	Random.Initialize(Seed);
	Events.Reset();
	Step = ECircuitStep::Ready;
	bPausedFlag = false;
	Station = ECircuitStation::SpeedPunches;
	StepRemaining = 0.f;
	FMemory::Memzero(Reps);
	FMemory::Memzero(Medals);
	WrongCount = CuesMissed = Score = 0;
	bGuard = false;
	LastHand = -1;
	LastSlip = 0;
	bCue = false;
	CueAge = 0.f;
	CueProgress = 0;
	NextCueIn = 1.5f;
	Combo.Reset();
	ComboProgress = 0;
	LastComboIndex = -1;
}

FCircuitEvent& FCircuitModel::Emit(ECircuitEventType Type)
{
	FCircuitEvent& E = Events.AddDefaulted_GetRef();
	E.Type = Type;
	E.Station = Station;
	E.Reps = Reps[static_cast<int32>(Station)];
	return E;
}

int32 FCircuitModel::MedalFor(ECircuitStation S, int32 InReps) const
{
	const int32 I = static_cast<int32>(S);
	const float K = Config.StationSeconds / 20.f;
	auto Need = [K](int32 N) { return FMath::Max(1, FMath::RoundToInt(N * K)); };
	return InReps >= Need(Config.Gold[I]) ? 3 : InReps >= Need(Config.Silver[I]) ? 2 : InReps >= Need(Config.Bronze[I]) ? 1 : 0;
}

void FCircuitModel::Start()
{
	Reset(Config, Random.GetInitialSeed());
	Step = Config.CountdownSeconds > 0.f ? ECircuitStep::Countdown : ECircuitStep::Station;
	StepRemaining = Config.CountdownSeconds;
	if (Step == ECircuitStep::Station)
	{
		BeginStation(ECircuitStation::SpeedPunches);
	}
}

void FCircuitModel::BeginStation(ECircuitStation S)
{
	Station = S;
	Step = ECircuitStep::Station;
	StepRemaining = Config.StationSeconds;
	LastHand = -1;
	LastSlip = 0;
	bCue = false;
	CueProgress = 0;
	NextCueIn = Random.FRandRange(Config.CueGapMin, Config.CueGapMax);
	if (S == ECircuitStation::ComboFinisher)
	{
		NewCombo();
	}
	Emit(ECircuitEventType::StationStart);
}

void FCircuitModel::EndStation()
{
	const int32 I = static_cast<int32>(Station);
	Medals[I] = MedalFor(Station, Reps[I]);
	Score += Config.MedalPoints[FMath::Clamp(Medals[I], 0, 3)];
	FCircuitEvent& E = Emit(ECircuitEventType::StationEnd);
	E.Medal = Medals[I];
	bCue = false;
	if (I + 1 >= static_cast<int32>(ECircuitStation::Count))
	{
		Finish();
		return;
	}
	Step = ECircuitStep::Rest;
	StepRemaining = Config.RestSeconds;
}

void FCircuitModel::Finish()
{
	if (Step == ECircuitStep::Finished)
	{
		return;
	}
	Step = ECircuitStep::Finished;
	StepRemaining = 0.f;
	bCue = false;
	Emit(ECircuitEventType::Finished);
}

void FCircuitModel::NewCombo()
{
	int32 Index = Random.RandRange(0, CircuitComboCount - 1);
	if (Index == LastComboIndex)
	{
		Index = (Index + 1) % CircuitComboCount;
	}
	LastComboIndex = Index;
	Combo.Reset();
	for (ENexoraMove Mv : CircuitCombos[Index])
	{
		Combo.Add(Mv);
	}
	ComboProgress = 0;
}

void FCircuitModel::Wrong(const TCHAR* Note)
{
	++WrongCount;
	FCircuitEvent& E = Emit(ECircuitEventType::Wrong);
	E.Note = Note;
}

void FCircuitModel::Rep()
{
	const int32 I = static_cast<int32>(Station);
	++Reps[I];
	Score += Config.RepPoints[I];
	Emit(ECircuitEventType::Rep);
}

void FCircuitModel::Tick(float DeltaSeconds)
{
	if (bPausedFlag || DeltaSeconds <= 0.f || Step == ECircuitStep::Ready || Step == ECircuitStep::Finished)
	{
		return;
	}
	StepRemaining -= DeltaSeconds;
	if (Step == ECircuitStep::Countdown)
	{
		if (StepRemaining <= 0.f)
		{
			Emit(ECircuitEventType::Go);
			BeginStation(ECircuitStation::SpeedPunches);
		}
		return;
	}
	if (Step == ECircuitStep::Rest)
	{
		if (StepRemaining <= 0.f)
		{
			BeginStation(static_cast<ECircuitStation>(static_cast<int32>(Station) + 1));
		}
		return;
	}
	// A station.
	if (Station == ECircuitStation::GuardCounter)
	{
		if (bCue)
		{
			CueAge += DeltaSeconds;
			if (CueAge > Config.CueWindow)
			{
				bCue = false;
				++CuesMissed;
				Emit(ECircuitEventType::CueMissed);
				NextCueIn = Random.FRandRange(Config.CueGapMin, Config.CueGapMax);
			}
		}
		else if (bGuard)
		{
			// The light only comes on while the guard is up.
			NextCueIn -= DeltaSeconds;
			if (NextCueIn <= 0.f)
			{
				bCue = true;
				CueAge = 0.f;
				CueProgress = 0;
				Emit(ECircuitEventType::CueShown);
			}
		}
	}
	if (StepRemaining <= 0.f)
	{
		EndStation();
	}
}

void FCircuitModel::Move(ENexoraMove Mv)
{
	if (bPausedFlag || Step != ECircuitStep::Station)
	{
		return;
	}
	const bool bPunch = Mv == ENexoraMove::PunchLeft || Mv == ENexoraMove::PunchRight;
	const bool bSlip = Mv == ENexoraMove::SlipLeft || Mv == ENexoraMove::SlipRight;
	switch (Station)
	{
	case ECircuitStation::SpeedPunches:
		if (bPunch)
		{
			const int32 Hand = Mv == ENexoraMove::PunchLeft ? 0 : 1;
			if (Hand != LastHand) Rep(); else Wrong(TEXT("alternate your hands"));
			LastHand = Hand;
		}
		break;
	case ECircuitStation::SlipRhythm:
		if (bSlip)
		{
			const int32 Dir = Mv == ENexoraMove::SlipLeft ? -1 : 1;
			if (Dir != LastSlip) Rep(); else Wrong(TEXT("alternate the sides"));
			LastSlip = Dir;
		}
		break;
	case ECircuitStation::GuardCounter:
		if (bCue && bPunch)
		{
			if (CueProgress == 0 && Mv == ENexoraMove::PunchLeft)
			{
				CueProgress = 1;
			}
			else if (CueProgress == 1 && Mv == ENexoraMove::PunchRight)
			{
				bCue = false;
				Rep();
				NextCueIn = Random.FRandRange(Config.CueGapMin, Config.CueGapMax);
			}
			else
			{
				bCue = false;
				Wrong(TEXT("the counter is left, then right"));
				NextCueIn = Random.FRandRange(Config.CueGapMin, Config.CueGapMax);
			}
		}
		break;
	case ECircuitStation::ComboFinisher:
		if ((bPunch || bSlip) && Combo.Num())
		{
			if (Mv == Combo[ComboProgress])
			{
				if (++ComboProgress >= Combo.Num())
				{
					Rep();
					NewCombo();
				}
			}
			else
			{
				ComboProgress = 0;
				Wrong(TEXT("start the combo again"));
			}
		}
		break;
	default:
		break;
	}
}

FCircuitSnapshot FCircuitModel::MakeSnapshot() const
{
	FCircuitSnapshot S;
	S.Step = Step;
	S.bPaused = bPausedFlag;
	S.Station = Station;
	S.StepRemaining = FMath::Max(0.f, StepRemaining);
	FMemory::Memcpy(S.Reps, Reps, sizeof(Reps));
	FMemory::Memcpy(S.Medals, Medals, sizeof(Medals));
	S.Wrong = WrongCount;
	S.CuesMissed = CuesMissed;
	S.Score = Score;
	S.bGuard = bGuard;
	S.bCue = bCue;
	S.CueAge = CueAge;
	S.CueProgress = CueProgress;
	S.Combo = Combo;
	S.ComboProgress = ComboProgress;
	return S;
}
