// Copyright Nexora project.
#include "Audio/BoxingAudioDirectorModel.h"

void FBoxingAudioDirectorModel::Request(EBoxingCue Cue, ECueSpace Space, float VolumeDb, float PitchSpread)
{
	const int32 C = static_cast<int32>(Cue);
	const int32 N = Variants[C];
	if (N <= 0)
	{
		return;
	}
	if (!bLastInit)
	{
		for (int32 i = 0; i < static_cast<int32>(EBoxingCue::Count); ++i)
		{
			Last[i][0] = Last[i][1] = -1;
		}
		bLastInit = true;
	}
	// Never the last variant again; with three or more, not the one before it either.
	int32 V = Random.RandRange(0, N - 1);
	for (int32 Try = 0; Try < 8 && N > 1 && (V == Last[C][0] || (N > 2 && V == Last[C][1])); ++Try)
	{
		V = Random.RandRange(0, N - 1);
	}
	if (N > 1 && V == Last[C][0])
	{
		V = (V + 1) % N;
	}
	Last[C][1] = Last[C][0];
	Last[C][0] = V;
	FBoxingCueRequest R;
	R.Cue = Cue;
	R.Space = Space;
	R.Variant = V;
	// Small random level and pitch changes: the same sample never sounds identical twice.
	R.VolumeDb = VolumeDb + Random.FRandRange(-1.5f, 0.f);
	R.Pitch = 1.f + Random.FRandRange(-PitchSpread, PitchSpread);
	Requests.Add(R);
}

void FBoxingAudioDirectorModel::PlayUi(EBoxingCue Cue)
{
	Request(Cue, ECueSpace::Screen, 0.f, 0.f);
}

void FBoxingAudioDirectorModel::OnCombatEvent(const FBoxingCombatEvent& E)
{
	switch (E.Type)
	{
	case EBoxingEventType::PunchLanded:
		// Combos get a little louder: the rhythm of a flurry is audible.
		Request(EBoxingCue::PunchLand, ECueSpace::Opponent, FMath::Min(2.f, 0.5f * (E.Combo - 1)));
		break;
	case EBoxingEventType::PunchCounter:
		Request(EBoxingCue::PunchCounter, ECueSpace::Opponent, 1.f);
		break;
	case EBoxingEventType::PunchBlocked:
		Request(EBoxingCue::PunchBlocked, ECueSpace::Opponent, -2.f);
		break;
	case EBoxingEventType::PlayerHit:
		Request(EBoxingCue::PlayerHit, ECueSpace::Player);
		break;
	case EBoxingEventType::PlayerBlocked:
		Request(EBoxingCue::PlayerBlock, ECueSpace::Player, -1.f);
		break;
	case EBoxingEventType::PlayerDodged:
		Request(EBoxingCue::Whoosh, ECueSpace::Player, -3.f, 0.08f);
		break;
	case EBoxingEventType::DodgeStarted:
		Request(EBoxingCue::Whoosh, ECueSpace::Player, -9.f, 0.1f);
		break;
	case EBoxingEventType::OpponentWindUp:
		Request(EBoxingCue::StepIn, ECueSpace::Opponent, -4.f, 0.06f);
		break;
	case EBoxingEventType::OpponentGuardBroken:
		Request(EBoxingCue::GuardBreak, ECueSpace::Opponent);
		break;
	case EBoxingEventType::OpponentStunned:
		Request(EBoxingCue::Stagger, ECueSpace::Opponent);
		break;
	case EBoxingEventType::RoundStarted:
		Request(EBoxingCue::BellStart, ECueSpace::Screen, 0.f, 0.f);
		break;
	case EBoxingEventType::RoundEnded:
	case EBoxingEventType::SessionFinished:
		if (E.Type == EBoxingEventType::RoundEnded)
		{
			Request(EBoxingCue::BellEnd, ECueSpace::Screen, 0.f, 0.f);
		}
		break;
	case EBoxingEventType::CountdownStarted:
		LastCountdownSecond = -1;
		break;
	default:
		break;
	}
}

void FBoxingAudioDirectorModel::Tick(float Dt, const FBoxingCombatSnapshot& S, bool bDialogue)
{
	// Countdown ticks on each whole second.
	if (S.Phase == EBoxingSessionPhase::Countdown && !S.bPaused)
	{
		const int32 Second = FMath::CeilToInt(S.PhaseTimeRemaining);
		if (Second != LastCountdownSecond && Second > 0)
		{
			LastCountdownSecond = Second;
			Request(EBoxingCue::CountdownTick, ECueSpace::Screen, 0.f, 0.f);
		}
	}
	// Music: the driving track only while a round runs.
	Mood = S.Phase == EBoxingSessionPhase::Fighting ? EMusicMood::Fight
		: S.Phase == EBoxingSessionPhase::Finished ? EMusicMood::Results : EMusicMood::Calm;
	const float Step = CrossfadeSeconds > 0.f ? Dt / CrossfadeSeconds : 1.f;
	const float CalmTarget = Mood == EMusicMood::Fight ? 0.f : 1.f;
	const float FightTarget = Mood == EMusicMood::Fight ? 1.f : 0.f;
	CalmLayer = CalmLayer < CalmTarget ? FMath::Min(CalmTarget, CalmLayer + Step) : FMath::Max(CalmTarget, CalmLayer - Step);
	FightLayer = FightLayer < FightTarget ? FMath::Min(FightTarget, FightLayer + Step) : FMath::Max(FightTarget, FightLayer - Step);
	const float ScaleTarget = S.bPaused ? 0.45f : Mood == EMusicMood::Results ? 0.7f : 1.f;
	MusicScale = FMath::FInterpTo(MusicScale, ScaleTarget, Dt, 3.f);

	// Ducking with a short release so it does not pump between sentences.
	SinceSpeech = bDialogue ? 0.f : SinceSpeech + Dt;
	const bool bWant = SinceSpeech < DuckReleaseSeconds;
	bDuckStarted = bWant && !bDucking;
	bDuckEnded = !bWant && bDucking;
	bDucking = bWant;
}
