// Copyright Nexora project.
#include "AI/BoxingDialogueBrain.h"

namespace
{
	float EstimateSeconds(const FNexoraPersona* Persona, const FString& LineId, const FString& Text)
	{
		if (Persona && !LineId.IsEmpty())
		{
			if (const FNexoraVoiceTake* Take = Persona->FindTake(LineId))
			{
				return Take->DurationMs / 1000.f;
			}
		}
		TArray<FString> Words;
		Text.ParseIntoArrayWS(Words);
		return 0.4f + Words.Num() / 2.7f;
	}

	EPersonalityStimulus StimulusFor(EDialogueIntent Intent, bool& bOut)
	{
		bOut = true;
		switch (Intent)
		{
		case EDialogueIntent::Greeting: return EPersonalityStimulus::PlayerGreeting;
		case EDialogueIntent::Taunt: return EPersonalityStimulus::PlayerTaunt;
		case EDialogueIntent::Boast: return EPersonalityStimulus::PlayerBoast;
		case EDialogueIntent::Praise: return EPersonalityStimulus::PlayerPraise;
		case EDialogueIntent::Respect: return EPersonalityStimulus::PlayerRespect;
		case EDialogueIntent::Abuse: return EPersonalityStimulus::PlayerAbuse;
		default: bOut = false; return EPersonalityStimulus::Count;
		}
	}

	const TCHAR* PhaseName(EBoxingSessionPhase P)
	{
		switch (P)
		{
		case EBoxingSessionPhase::NotStarted: return TEXT("not started");
		case EBoxingSessionPhase::Countdown: return TEXT("countdown");
		case EBoxingSessionPhase::Fighting: return TEXT("fighting");
		case EBoxingSessionPhase::RoundBreak: return TEXT("between rounds");
		case EBoxingSessionPhase::Finished: return TEXT("finished");
		}
		return TEXT("?");
	}

	const TCHAR* OpponentStateName(EOpponentCombatState S)
	{
		switch (S)
		{
		case EOpponentCombatState::Idle: return TEXT("moving");
		case EOpponentCombatState::Guarding: return TEXT("guarding");
		case EOpponentCombatState::WindUp: return TEXT("loading a punch");
		case EOpponentCombatState::Striking: return TEXT("punching");
		case EOpponentCombatState::Recovering: return TEXT("recovering");
		case EOpponentCombatState::Stunned: return TEXT("stunned");
		}
		return TEXT("?");
	}
}

FOpponentTactics MakeOpponentTactics(const FPersonalityState& S, EOpponentMood Mood, const FString& ActionBias)
{
	FOpponentTactics T;
	switch (Mood)
	{
	case EOpponentMood::Provoked:
		T.AttackChance = 1.2f; T.IdleTime = 0.88f; T.AttackGap = 0.9f; T.Retaliate = 1.2f; T.GuardChance = 0.85f;
		break;
	case EOpponentMood::Frustrated:
		// Wilder, not unfair: more attacks, but sloppier (longer, more readable wind-ups).
		T.AttackChance = 1.25f; T.WindUp = 1.12f; T.GuardChance = 0.75f; T.IdleTime = 0.9f; T.Retaliate = 1.15f;
		break;
	case EOpponentMood::Confident:
		T.AttackChance = 1.1f; T.GuardChance = 0.85f; T.IdleTime = 0.95f;
		break;
	case EOpponentMood::Tired:
		T.AttackChance = 0.8f; T.WindUp = 1.15f; T.IdleTime = 1.25f; T.AttackGap = 1.2f; T.GuardChance = 1.2f;
		break;
	case EOpponentMood::Respectful:
		T.GuardChance = 1.15f; T.AttackChance = 0.95f;
		break;
	case EOpponentMood::Calm:
		break;
	}
	// Focus tightens or loosens his guard a little.
	T.GuardChance *= 1.f + (S.Focus - 70.f) / 200.f;
	if (ActionBias == TEXT("press"))
	{
		T.AttackChance *= 1.2f; T.IdleTime *= 0.85f; T.AttackGap *= 0.9f;
	}
	else if (ActionBias == TEXT("cover_up"))
	{
		T.GuardChance *= 1.35f; T.AttackChance *= 0.9f;
	}
	else if (ActionBias == TEXT("taunt"))
	{
		T.IdleTime *= 1.15f;
	}
	else if (ActionBias == TEXT("back_off"))
	{
		T.AttackChance *= 0.85f; T.IdleTime *= 1.15f;
	}
	return T.Clamped();
}

const TArray<FString>& FBoxingDialogueBrain::AllowedActions()
{
	static const TArray<FString> Actions = { TEXT("press"), TEXT("cover_up"), TEXT("taunt"), TEXT("back_off") };
	return Actions;
}

void FBoxingDialogueBrain::Reset(const FNexoraPersona* InPersona, int32 Seed)
{
	Persona = InPersona;
	Selector.SetPersona(InPersona);
	Personality.Reset(InPersona ? InPersona->Temperament : FNexoraPersonaTemperament());
	Random.Initialize(Seed);
	Outputs.Reset();
	Stats = FBoxingDialogueStats();
	bClockStarted = false;
	SpeakingUntil = -1.0;
	LastBarkTime = LastUnclearTime = -100.0;
	ConfirmDeadline = -1.0;
	BreakStartTime = -1.0;
	bBreakAdviceGiven = false;
	RoundHitsTaken = 0;
	TriggerTimes.Reset();
	BlockedPunchTimes.Reset();
	RecentEvents.Reset();
	RecentTexts.Reset();
	Pending = FPendingReply();
	ActionBias.Reset();
	ActionBiasUntil = -1.0;
}

FOpponentTactics FBoxingDialogueBrain::GetTactics() const
{
	return MakeOpponentTactics(Personality.GetState(), Personality.GetMood(), ActionBiasUntil > Now ? ActionBias : FString());
}

FString FBoxingDialogueBrain::StyleForMood() const
{
	switch (Personality.GetMood())
	{
	case EOpponentMood::Provoked:
	case EOpponentMood::Frustrated: return TEXT("provoked");
	case EOpponentMood::Confident: return TEXT("confident");
	case EOpponentMood::Tired: return TEXT("tired");
	case EOpponentMood::Respectful: return TEXT("respect");
	default: return TEXT("calm");
	}
}

void FBoxingDialogueBrain::RememberEvent(const FString& Text)
{
	RecentEvents.Add(Text);
	if (RecentEvents.Num() > 6)
	{
		RecentEvents.RemoveAt(0);
	}
}

void FBoxingDialogueBrain::NoteSpeaking(double InNow, float Seconds)
{
	SpeakingUntil = FMath::Max(SpeakingUntil, InNow + Seconds);
}

void FBoxingDialogueBrain::Speak(FBoxingDialogueLine&& Line)
{
	Line.Seconds = EstimateSeconds(Persona, Line.LineId, Line.Text);
	if (Line.Priority < 2)
	{
		LastBarkTime = Now;
		++Stats.Barks;
	}
	SpeakingUntil = FMath::Max(SpeakingUntil, Now) + Line.Seconds;
	RecentTexts.Add(Line.Text);
	if (RecentTexts.Num() > 8)
	{
		RecentTexts.RemoveAt(0);
	}
	if (!Line.LineId.IsEmpty())
	{
		Selector.NoteSpoken(Line.LineId);
	}
	if (Line.Source != EDialogueSource::Generated)
	{
		++Stats.ScriptedLines;
	}
	FBoxingDialogueOutput Out;
	Out.Kind = FBoxingDialogueOutput::EKind::Speak;
	Out.Line = MoveTemp(Line);
	Outputs.Add(MoveTemp(Out));
}

bool FBoxingDialogueBrain::SpeakScripted(const FString& Trigger, int32 Priority, EDialogueSource Source, const FString& StyleOverride)
{
	const FNexoraPersonaLine* L = Selector.Pick(Trigger, FOpponentPersonality::MoodName(Personality.GetMood()), Conditions(LastSnapshot), Random);
	if (!L)
	{
		return false;
	}
	FBoxingDialogueLine Line;
	Line.Text = L->Text;
	Line.LineId = L->Id;
	Line.Trigger = Trigger;
	Line.Priority = Priority;
	Line.Source = Source;
	const FNexoraVoiceTake* Take = Persona ? Persona->FindTake(L->Id) : nullptr;
	Line.Style = !StyleOverride.IsEmpty() ? StyleOverride : (Take ? Take->Style : StyleForMood());
	Speak(MoveTemp(Line));
	return true;
}

bool FBoxingDialogueBrain::Bark(const FString& Trigger, float Chance, float CooldownSeconds, int32 Priority)
{
	const bool bQuietEnough = Now >= SpeakingUntil && Now - LastBarkTime >= Config.MinBarkGapSeconds;
	const double* Last = TriggerTimes.Find(Trigger);
	const bool bCooledDown = !Last || Now - *Last >= CooldownSeconds;
	// Fight-flow barks (priority 1) ignore the chatter gap but never talk over him or the player.
	const bool bAllowed = LastSnapshot.bPaused ? false : (Priority >= 1 ? Now >= SpeakingUntil - 0.2 : bQuietEnough);
	if (!bAllowed || !bCooledDown || Pending.Token != 0 || Random.FRand() > Chance)
	{
		++Stats.BarksSuppressed;
		return false;
	}
	TriggerTimes.Add(Trigger, Now);
	return SpeakScripted(Trigger, Priority);
}

TSet<FString> FBoxingDialogueBrain::Conditions(const FBoxingCombatSnapshot& S) const
{
	TSet<FString> C;
	const int32 Landed = S.PunchesLanded;
	if (Landed >= 3 && Landed >= 2 * S.HitsTaken) C.Add(TEXT("player_leading"));
	if (S.HitsTaken >= 3 && S.HitsTaken * 2 > Landed) C.Add(TEXT("player_trailing"));
	if (RoundHitsTaken >= 2) C.Add(TEXT("player_dropped_guard"));
	return C;
}

TSharedRef<FJsonObject> FBoxingDialogueBrain::BuildContext(const FBoxingCombatSnapshot& S) const
{
	TSharedRef<FJsonObject> C = MakeShared<FJsonObject>();
	const FPersonalityState& P = Personality.GetState();
	C->SetStringField(TEXT("phase"), S.bPaused ? TEXT("paused") : PhaseName(S.Phase));
	C->SetNumberField(TEXT("round"), S.Round);
	C->SetNumberField(TEXT("rounds"), S.RoundCount);
	C->SetNumberField(TEXT("clock_s"), FMath::RoundToInt(S.PhaseTimeRemaining));
	C->SetNumberField(TEXT("score"), S.Score);
	C->SetNumberField(TEXT("player_stamina"), FMath::RoundToInt(100.f * S.PlayerStamina / FMath::Max(1.f, S.PlayerMaxStamina)));
	C->SetNumberField(TEXT("opponent_stamina"), FMath::RoundToInt(100.f * S.OpponentStamina / FMath::Max(1.f, S.OpponentMaxStamina)));
	C->SetStringField(TEXT("opponent_state"), OpponentStateName(S.OpponentState));
	C->SetStringField(TEXT("mood"), FOpponentPersonality::MoodName(Personality.GetMood()));
	C->SetNumberField(TEXT("anger"), FMath::RoundToInt(P.Anger));
	C->SetNumberField(TEXT("confidence"), FMath::RoundToInt(P.Confidence));
	C->SetNumberField(TEXT("focus"), FMath::RoundToInt(P.Focus));
	C->SetNumberField(TEXT("respect"), FMath::RoundToInt(P.Respect));
	TArray<TSharedPtr<FJsonValue>> Events;
	for (const FString& E : RecentEvents)
	{
		Events.Add(MakeShared<FJsonValueString>(E));
	}
	C->SetArrayField(TEXT("last_events"), Events);
	return C;
}

bool FBoxingDialogueBrain::CommandApplies(EVoiceCommand Command, const FBoxingCombatSnapshot& S) const
{
	const bool bActive = S.Phase == EBoxingSessionPhase::Countdown || S.Phase == EBoxingSessionPhase::Fighting || S.Phase == EBoxingSessionPhase::RoundBreak;
	switch (Command)
	{
	case EVoiceCommand::Pause: return bActive && !S.bPaused;
	case EVoiceCommand::Resume: return bActive && S.bPaused;
	case EVoiceCommand::Start: return S.Phase == EBoxingSessionPhase::NotStarted || S.Phase == EBoxingSessionPhase::Finished;
	case EVoiceCommand::EndSession: return bActive;
	default: return false;
	}
}

void FBoxingDialogueBrain::OnUtterance(const FString& Text, float Confidence, bool bTyped, const FBoxingCombatSnapshot& S)
{
	LastSnapshot = S;
	++Stats.Utterances;
	LastPlayerActivity = Now; // talking is taking part
	IdleBarks = 0;
	FDialogueClassification C = NexoraDialogue::ClassifyUtterance(Text, Confidence, true);
	if (C.Intent == EDialogueIntent::Command && !CommandApplies(C.Command, S))
	{
		C = NexoraDialogue::ClassifyUtterance(Text, Confidence, false);
	}
	Stats.LastIntent = NexoraDialogue::IntentName(C.Intent);

	// A pending "end the session?" question takes the next answer.
	if (ConfirmDeadline > Now)
	{
		ConfirmDeadline = -1.0;
		if (C.Intent == EDialogueIntent::Confirm)
		{
			++Stats.Commands;
			FBoxingDialogueOutput Out;
			Out.Kind = FBoxingDialogueOutput::EKind::Command;
			Out.Command = EVoiceCommand::EndSession;
			Outputs.Add(Out);
			SpeakScripted(TEXT("reply.command.end"), 3);
			return;
		}
		if (C.Intent == EDialogueIntent::Deny)
		{
			SpeakScripted(TEXT("reply.command.cancelled"), 3);
			return;
		}
	}

	switch (C.Intent)
	{
	case EDialogueIntent::Unclear:
		if (Now - LastUnclearTime >= Config.UnclearCooldownSeconds)
		{
			LastUnclearTime = Now;
			SpeakScripted(TEXT("reply.unclear"), 2);
		}
		return;
	case EDialogueIntent::Command:
	{
		++Stats.Commands;
		if (C.Command == EVoiceCommand::EndSession)
		{
			ConfirmDeadline = Now + Config.ConfirmWindowSeconds;
			SpeakScripted(TEXT("reply.command.confirm"), 3);
			return;
		}
		FBoxingDialogueOutput Out;
		Out.Kind = FBoxingDialogueOutput::EKind::Command;
		Out.Command = C.Command;
		Outputs.Add(Out);
		const TCHAR* Ack = C.Command == EVoiceCommand::Pause ? TEXT("reply.command.pause")
			: C.Command == EVoiceCommand::Resume ? TEXT("reply.command.resume") : TEXT("reply.command.start");
		SpeakScripted(Ack, 3);
		return;
	}
	case EDialogueIntent::Abuse:
		Personality.Apply(EPersonalityStimulus::PlayerAbuse);
		SpeakScripted(TEXT("reply.abuse"), 2); // never handed to the model
		return;
	default:
		break;
	}

	bool bHasStimulus = false;
	const EPersonalityStimulus Stimulus = StimulusFor(C.Intent, bHasStimulus);
	if (bHasStimulus)
	{
		Personality.Apply(Stimulus);
	}
	RememberEvent(FString::Printf(TEXT("player said something (%s)"), NexoraDialogue::IntentName(C.Intent)));

	// A newer utterance supersedes a reply still being generated.
	if (Pending.Token != 0)
	{
		FBoxingDialogueOutput Cancel;
		Cancel.Kind = FBoxingDialogueOutput::EKind::Cancel;
		Cancel.Token = Pending.Token;
		Outputs.Add(Cancel);
		Pending = FPendingReply();
	}

	const bool bFactual = C.Topic != EQuestionTopic::None;
	if (bFactual || !bModelAvailable)
	{
		SpeakScripted(NexoraDialogue::ReplyTrigger(C), 2);
		return;
	}
	Pending.Token = ++NextToken;
	Pending.Classification = C;
	Pending.Started = Now;
	Pending.Deadline = Now + Config.ModelBudgetSeconds;
	FBoxingDialogueOutput Gen;
	Gen.Kind = FBoxingDialogueOutput::EKind::Generate;
	Gen.Token = Pending.Token;
	Gen.Request.Utterance = Text.Left(300);
	Gen.Request.Intent = NexoraDialogue::IntentName(C.Intent);
	Gen.Request.Context = BuildContext(S);
	Gen.Request.RecentLines = RecentTexts;
	Gen.Request.MaxWords = Config.MaxWords;
	Gen.Request.Actions = AllowedActions();
	Outputs.Add(MoveTemp(Gen));
}

void FBoxingDialogueBrain::Fallback()
{
	++Stats.Fallbacks;
	const FDialogueClassification C = Pending.Classification;
	Pending = FPendingReply();
	SpeakScripted(NexoraDialogue::ReplyTrigger(C), 2, EDialogueSource::Fallback);
}

void FBoxingDialogueBrain::OnReply(int32 Token, bool bOk, const FString& Text, const FString& Action)
{
	if (Token == 0 || Token != Pending.Token)
	{
		return; // late answer to a request already given up on
	}
	if (!bOk)
	{
		++Stats.ModelFailures;
		Fallback();
		return;
	}
	const FDialogueValidation V = NexoraDialogue::ValidateGeneratedLine(Text, Action, AllowedActions(), Config.MaxWords,
		Persona ? Persona->Taboo : TArray<FString>(), RecentTexts);
	if (!V.bOk)
	{
		++Stats.GeneratedRejected;
		Stats.LastRejectReason = V.Reason;
		Fallback();
		return;
	}
	++Stats.GeneratedAccepted;
	const FDialogueClassification C = Pending.Classification;
	Pending = FPendingReply();
	if (!V.Action.IsEmpty())
	{
		ActionBias = V.Action;
		ActionBiasUntil = Now + Config.ActionBiasSeconds;
	}
	FBoxingDialogueLine Line;
	Line.Text = V.Text;
	Line.Trigger = NexoraDialogue::ReplyTrigger(C);
	Line.Source = EDialogueSource::Generated;
	Line.Priority = 2;
	Line.Style = C.Intent == EDialogueIntent::Taunt ? TEXT("taunt") : StyleForMood();
	Speak(MoveTemp(Line));
}

void FBoxingDialogueBrain::OnCombatEvent(const FBoxingCombatEvent& E, const FBoxingCombatSnapshot& S)
{
	LastSnapshot = S;
	switch (E.Type)
	{
	case EBoxingEventType::CountdownStarted:
		Personality.Reset(Persona ? Persona->Temperament : FNexoraPersonaTemperament());
		RoundHitsTaken = 0;
		ConfirmDeadline = -1.0;
		RecentEvents.Reset();
		Bark(TEXT("bark.session_start"), 1.f, 0.f, 1);
		break;
	case EBoxingEventType::RoundStarted:
		RoundHitsTaken = 0;
		bBreakAdviceGiven = false;
		LastPlayerActivity = Now;
		if (E.Round > 1)
		{
			Bark(TEXT("bark.round_start"), 1.f, 0.f, 1);
		}
		RememberEvent(FString::Printf(TEXT("round %d started"), E.Round));
		break;
	case EBoxingEventType::RoundEnded:
		BreakStartTime = Now;
		if (E.Round < S.RoundCount)
		{
			Bark(TEXT("bark.round_end"), 1.f, 0.f, 1);
		}
		RememberEvent(FString::Printf(TEXT("round %d ended"), E.Round));
		break;
	case EBoxingEventType::SessionFinished:
		if (Pending.Token != 0)
		{
			FBoxingDialogueOutput Cancel;
			Cancel.Kind = FBoxingDialogueOutput::EKind::Cancel;
			Cancel.Token = Pending.Token;
			Outputs.Add(Cancel);
			Pending = FPendingReply();
		}
		Bark(TEXT("bark.session_end"), 1.f, 0.f, 1);
		break;
	case EBoxingEventType::PlayerHit:
		++RoundHitsTaken;
		Personality.Apply(EPersonalityStimulus::LandedHit);
		RememberEvent(TEXT("he landed a punch on the player"));
		Bark(TEXT("bark.hit_player"), 0.45f, 10.f);
		break;
	case EBoxingEventType::PlayerBlocked:
		Personality.Apply(EPersonalityStimulus::StrikeBlocked);
		RememberEvent(TEXT("the player blocked his punch"));
		Bark(TEXT("bark.player_blocked"), 0.35f, 10.f);
		break;
	case EBoxingEventType::PlayerDodged:
		Personality.Apply(EPersonalityStimulus::StrikeDodged);
		RememberEvent(TEXT("the player slipped his punch"));
		Bark(TEXT("bark.player_dodged"), 0.45f, 10.f);
		break;
	case EBoxingEventType::PunchLanded:
		LastPlayerActivity = Now;
		IdleBarks = 0;
		Personality.Apply(EPersonalityStimulus::TookHit);
		if (E.Combo >= 3)
		{
			RememberEvent(FString::Printf(TEXT("the player landed a %d-punch combination"), E.Combo));
			Bark(TEXT("bark.player_combo"), 0.7f, 10.f);
		}
		break;
	case EBoxingEventType::PunchCounter:
		LastPlayerActivity = Now;
		IdleBarks = 0;
		Personality.Apply(EPersonalityStimulus::TookCounter);
		RememberEvent(TEXT("the player countered him"));
		Bark(TEXT("bark.counter_taken"), 0.6f, 8.f);
		break;
	case EBoxingEventType::PunchBlocked:
	{
		LastPlayerActivity = Now;
		IdleBarks = 0;
		Personality.Apply(EPersonalityStimulus::BlockedPlayerPunch);
		BlockedPunchTimes.Add(Now);
		BlockedPunchTimes.RemoveAll([this](double T) { return Now - T > 6.0; });
		if (BlockedPunchTimes.Num() >= 5)
		{
			BlockedPunchTimes.Reset();
			Bark(TEXT("bark.player_spam"), 1.f, 25.f);
		}
		break;
	}
	case EBoxingEventType::DodgeStarted:
	case EBoxingEventType::GuardChanged:
		LastPlayerActivity = Now;
		IdleBarks = 0;
		break;
	case EBoxingEventType::OpponentGuardBroken:
		Personality.Apply(EPersonalityStimulus::GuardBroken);
		RememberEvent(TEXT("the player broke his guard"));
		Bark(TEXT("bark.guard_broken"), 0.8f, 6.f, 1);
		break;
	case EBoxingEventType::OpponentStunned:
		Personality.Apply(EPersonalityStimulus::Stunned);
		RememberEvent(TEXT("he was staggered"));
		Bark(TEXT("bark.stunned"), 1.f, 0.f, 1);
		break;
	case EBoxingEventType::OpponentRecovered:
		Bark(TEXT("bark.recovered"), 0.7f, 0.f, 1);
		break;
	case EBoxingEventType::PunchRejected:
		if (E.RejectReason == EBoxingRejectReason::Stamina)
		{
			RememberEvent(TEXT("the player is out of breath"));
			Bark(TEXT("bark.player_tired"), 0.6f, 20.f);
		}
		break;
	default:
		break;
	}
}

void FBoxingDialogueBrain::Tick(double InNow, const FBoxingCombatSnapshot& S)
{
	const float Dt = bClockStarted ? static_cast<float>(FMath::Clamp(InNow - Now, 0.0, 0.5)) : 0.f;
	Now = InNow;
	if (!bClockStarted)
	{
		bClockStarted = true;
		LastPlayerActivity = Now;
	}
	LastSnapshot = S;
	if (!S.bPaused)
	{
		Personality.Tick(Dt, S.OpponentStamina / FMath::Max(1.f, S.OpponentMaxStamina));
	}
	if (Pending.Token != 0)
	{
		if (Now > Pending.Deadline)
		{
			++Stats.ModelTimeouts;
			FBoxingDialogueOutput Cancel;
			Cancel.Kind = FBoxingDialogueOutput::EKind::Cancel;
			Cancel.Token = Pending.Token;
			Outputs.Add(Cancel);
			Fallback();
		}
		else if (!Pending.bFillerSaid && Now - Pending.Started >= Config.FillerAfterSeconds && Now >= SpeakingUntil)
		{
			Pending.bFillerSaid = true;
			const FPendingReply Keep = Pending;
			SpeakScripted(TEXT("filler"), 2);
			Pending = Keep;
		}
	}
	// The idle timer only runs while the round is live.
	if (S.bPaused || S.Phase != EBoxingSessionPhase::Fighting)
	{
		LastPlayerActivity = Now;
	}
	else if (Now - LastPlayerActivity >= Config.IdleBarkAfterSeconds && IdleBarks < 2)
	{
		// At most two nudges per quiet spell: after that he lets it be.
		if (Bark(TEXT("bark.idle"), 1.f, 20.f))
		{
			LastPlayerActivity = Now;
			++IdleBarks;
		}
	}
	if (!S.bPaused && S.Phase == EBoxingSessionPhase::RoundBreak && !bBreakAdviceGiven && BreakStartTime >= 0.0
		&& Now - BreakStartTime >= Config.BreakAdviceAfterSeconds)
	{
		bBreakAdviceGiven = Bark(TEXT("bark.break"), 1.f, 0.f, 1) || Now - BreakStartTime > Config.BreakAdviceAfterSeconds + 6.0;
	}
}
