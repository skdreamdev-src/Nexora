// Copyright Nexora project.
#include "Games/BeatPadsModel.h"

namespace
{
	// One bar = eight eighth-note slots: L/R punch, G guard, < slip left, > slip right, . rest.
	const TCHAR* BeatWarmup[] = { TEXT("L...R..."), TEXT("L...R..."), TEXT("L.L.R..."), TEXT("L...R.R.") };
	const TCHAR* BeatGroove[] = { TEXT("L.R.L.R."), TEXT("L.R.G..."), TEXT("L.L.R.G."), TEXT("R.L.R.L."), TEXT("L.R.L.G.") };
	const TCHAR* BeatSlips[] = { TEXT("L.R.<..."), TEXT("L.R.>..."), TEXT("L.R.L.<."), TEXT("R.L.R.>."), TEXT("<...>...") };
	const TCHAR* BeatCombos[] = { TEXT("LRL.R.G."), TEXT("L.RL.R<."), TEXT("LR.LR.>."), TEXT("L.R.LRG."), TEXT("LRL.<.R.") };
	const TCHAR* BeatFinale[] = { TEXT("LRLR<.>."), TEXT("LRLRG..."), TEXT("L.R.L.R."), TEXT("LRLRLRG.") };

	template <int32 N>
	const TCHAR* PickBar(const TCHAR* (&Bars)[N], FRandomStream& R, int32 Bar)
	{
		// The first bar of a section is always its simplest pattern.
		return Bar % 4 == 0 ? Bars[0] : Bars[R.RandRange(0, N - 1)];
	}
}

void FBeatPadsModel::BuildChart(const FBeatConfig& C, int32 Seed, TArray<FBeatNote>& Out)
{
	Out.Reset();
	FRandomStream R(Seed);
	const float Beat = 60.f / C.Bpm;
	const float Start = C.CountInBeats * Beat;
	int32 Id = 1;
	for (int32 Bar = 0; Bar < C.Bars; ++Bar)
	{
		// Sections over the song: warm-up, groove, slips, combos, finale (scaled to its length).
		const float P = C.Bars > 1 ? static_cast<float>(Bar) / C.Bars : 0.f;
		const TCHAR* Pattern = P < 0.125f ? PickBar(BeatWarmup, R, Bar) : P < 0.375f ? PickBar(BeatGroove, R, Bar)
			: P < 0.625f ? PickBar(BeatSlips, R, Bar) : P < 0.875f ? PickBar(BeatCombos, R, Bar) : PickBar(BeatFinale, R, Bar);
		for (int32 Slot = 0; Slot < 8 && Pattern[Slot]; ++Slot)
		{
			EBeatLane Lane;
			switch (Pattern[Slot])
			{
			case TEXT('L'): Lane = EBeatLane::Left; break;
			case TEXT('R'): Lane = EBeatLane::Right; break;
			case TEXT('G'): Lane = EBeatLane::Guard; break;
			case TEXT('<'): Lane = EBeatLane::SlipLeft; break;
			case TEXT('>'): Lane = EBeatLane::SlipRight; break;
			default: continue;
			}
			FBeatNote& N = Out.AddDefaulted_GetRef();
			N.Id = Id++;
			N.Time = Start + (Bar * 8 + Slot) * Beat * 0.5f;
			N.Lane = Lane;
		}
	}
}

const TCHAR* FBeatPadsModel::Grade(float Accuracy)
{
	return Accuracy >= 0.95f ? TEXT("S") : Accuracy >= 0.85f ? TEXT("A") : Accuracy >= 0.7f ? TEXT("B") : Accuracy >= 0.5f ? TEXT("C") : TEXT("D");
}

bool FBeatPadsModel::LaneFor(ENexoraMove Move, EBeatLane& OutLane)
{
	switch (Move)
	{
	case ENexoraMove::PunchLeft: OutLane = EBeatLane::Left; return true;
	case ENexoraMove::PunchRight: OutLane = EBeatLane::Right; return true;
	case ENexoraMove::Guard: OutLane = EBeatLane::Guard; return true;
	case ENexoraMove::SlipLeft: OutLane = EBeatLane::SlipLeft; return true;
	case ENexoraMove::SlipRight: OutLane = EBeatLane::SlipRight; return true;
	default: return false;
	}
}

ENexoraMove FBeatPadsModel::MoveFor(EBeatLane Lane)
{
	switch (Lane)
	{
	case EBeatLane::Left: return ENexoraMove::PunchLeft;
	case EBeatLane::Right: return ENexoraMove::PunchRight;
	case EBeatLane::Guard: return ENexoraMove::Guard;
	case EBeatLane::SlipLeft: return ENexoraMove::SlipLeft;
	case EBeatLane::SlipRight: return ENexoraMove::SlipRight;
	default: return ENexoraMove::None;
	}
}

void FBeatPadsModel::Reset(const FBeatConfig& InConfig, int32 Seed)
{
	Config = InConfig;
	Session = FDrillSession();
	Session.CountdownSeconds = Config.CountdownSeconds;
	Session.SessionSeconds = 0.f; // ends after the last note
	BuildChart(Config, Seed, Chart);
	Events.Reset();
	SongTime = 0.f;
	SongLength = Chart.Num() ? Chart.Last().Time + 1.5f : 1.f;
	Score = Combo = MaxCombo = Perfect = Good = Miss = Strays = 0;
}

FBeatEvent& FBeatPadsModel::Emit(EBeatEventType Type)
{
	FBeatEvent& E = Events.AddDefaulted_GetRef();
	E.Type = Type;
	return E;
}

void FBeatPadsModel::Start()
{
	Session.Start();
}

void FBeatPadsModel::Finish()
{
	if (Session.Phase == EDrillPhase::Finished)
	{
		return;
	}
	Session.Finish();
	Emit(EBeatEventType::Finished);
}

void FBeatPadsModel::Judge(FBeatNote& Note, EBeatJudge J, float OffsetSeconds)
{
	Note.bJudged = true;
	FBeatEvent& E = Emit(EBeatEventType::Judged);
	E.NoteId = Note.Id;
	E.Lane = Note.Lane;
	E.Judge = J;
	E.OffsetMs = OffsetSeconds * 1000.f;
	if (J == EBeatJudge::Miss)
	{
		++Miss;
		Combo = 0;
	}
	else
	{
		(J == EBeatJudge::Perfect ? Perfect : Good)++;
		const int32 Multiplier = 1 + FMath::Min(Combo / 10, 3);
		E.Points = (J == EBeatJudge::Perfect ? Config.PerfectPoints : Config.GoodPoints) * Multiplier;
		Score += E.Points;
		++Combo;
		MaxCombo = FMath::Max(MaxCombo, Combo);
	}
	E.Combo = Combo;
}

void FBeatPadsModel::Tick(float DeltaSeconds)
{
	bool bLive = false, bTimeUp = false;
	const float Dt = Session.Advance(DeltaSeconds, bLive, bTimeUp);
	if (bLive)
	{
		Emit(EBeatEventType::Go);
	}
	if (Dt <= 0.f)
	{
		return;
	}
	SongTime += Dt;
	for (FBeatNote& N : Chart)
	{
		if (!N.bJudged && SongTime > N.Time + Config.GoodWindow + Config.InputDelay)
		{
			Judge(N, EBeatJudge::Miss, SongTime - N.Time);
		}
	}
	if (SongTime >= SongLength)
	{
		Finish();
	}
}

void FBeatPadsModel::SyncSongTime(float AudioSeconds)
{
	if (Session.IsRunning() && AudioSeconds > 0.f && FMath::Abs(AudioSeconds - SongTime) > 0.03f)
	{
		// Follow the audio, but never jump back over notes already judged.
		SongTime = FMath::Max(SongTime - 0.05f, AudioSeconds);
	}
}

void FBeatPadsModel::Hit(EBeatLane Lane, float Delay)
{
	if (!Session.IsRunning())
	{
		return;
	}
	const float When = SongTime - FMath::Max(0.f, Delay);
	FBeatNote* Best = nullptr;
	float BestOffset = 0.f;
	for (FBeatNote& N : Chart)
	{
		if (N.bJudged || N.Lane != Lane)
		{
			continue;
		}
		const float Offset = When - N.Time;
		if (FMath::Abs(Offset) <= Config.GoodWindow && (!Best || N.Time < Best->Time))
		{
			Best = &N;
			BestOffset = Offset;
		}
		if (N.Time > When + Config.GoodWindow)
		{
			break;
		}
	}
	if (!Best)
	{
		// A move between notes: no penalty (forgiving for webcam play), just counted.
		++Strays;
		FBeatEvent& E = Emit(EBeatEventType::Stray);
		E.Lane = Lane;
		return;
	}
	Judge(*Best, FMath::Abs(BestOffset) <= Config.PerfectWindow ? EBeatJudge::Perfect : EBeatJudge::Good, BestOffset);
}

FBeatSnapshot FBeatPadsModel::MakeSnapshot() const
{
	FBeatSnapshot S;
	S.Phase = Session.Phase;
	S.bPaused = Session.bPaused;
	S.PhaseRemaining = Session.PhaseRemaining;
	S.SongTime = SongTime;
	S.SongLength = SongLength;
	S.Score = Score;
	S.Combo = Combo;
	S.MaxCombo = MaxCombo;
	S.Perfect = Perfect;
	S.Good = Good;
	S.Miss = Miss;
	S.Strays = Strays;
	S.Notes = Chart.Num();
	const int32 Judged = Perfect + Good + Miss;
	S.Accuracy = Judged > 0 ? (Perfect + 0.5f * Good) / Judged : 0.f;
	const float Beat = 60.f / Config.Bpm;
	S.Beat = FMath::FloorToInt(SongTime / Beat);
	S.BeatPhase = FMath::Fractional(SongTime / Beat);
	for (const FBeatNote& N : Chart)
	{
		if (N.Time > SongTime + Config.LookAhead)
		{
			break;
		}
		if (!N.bJudged)
		{
			S.Upcoming.Add(N);
		}
	}
	return S;
}
