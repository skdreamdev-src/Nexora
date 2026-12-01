// Copyright Nexora project. Tests for dialogue, personality and their bounded influence on combat.
#include "Misc/AutomationTest.h"
#include "AI/BoxingDialogueBrain.h"
#include "Combat/BoxingCombatModel.h"
#include "Dialogue/DialogueRules.h"
#include "Dialogue/NexoraPersona.h"
#include "Dialogue/OpponentPersonality.h"
#include "Misc/Base64.h"
#include "Voice/VoiceLink.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NexoraDialogueTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

	const FNexoraPersona& RealPersona()
	{
		static FNexoraPersona P;
		static bool bLoaded = false;
		if (!bLoaded)
		{
			FString Error;
			bLoaded = FNexoraPersona::Load(TEXT("Opponent01"), P, Error);
		}
		return P;
	}

	FBoxingCombatSnapshot DialogueFightSnapshot()
	{
		FBoxingCombatSnapshot S;
		S.Phase = EBoxingSessionPhase::Fighting;
		S.Round = 1;
		S.RoundCount = 3;
		S.PlayerMaxStamina = S.OpponentMaxStamina = 100.f;
		S.PlayerStamina = S.OpponentStamina = 100.f;
		return S;
	}

	/** The brain's outputs since the last call. The array lives until the next Drain, so
	    pointers from Find(Drain(B), ...) stay valid until then. */
	TArray<FBoxingDialogueOutput>& Drain(FBoxingDialogueBrain& B)
	{
		static TArray<FBoxingDialogueOutput> Buffer;
		Buffer.Reset();
		B.ConsumeOutputs(Buffer);
		return Buffer;
	}

	const FBoxingDialogueOutput* Find(const TArray<FBoxingDialogueOutput>& Outs, FBoxingDialogueOutput::EKind Kind)
	{
		return Outs.FindByPredicate([Kind](const FBoxingDialogueOutput& O) { return O.Kind == Kind; });
	}
}

using namespace NexoraDialogueTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraDialogueClassifierTest, "Nexora.Dialogue.Classifier", NexoraDialogueTest::Flags)
bool FNexoraDialogueClassifierTest::RunTest(const FString& Parameters)
{
	using namespace NexoraDialogue;
	auto Intent = [](const TCHAR* Text, float Conf = 0.9f, bool bCommands = true) { return ClassifyUtterance(Text, Conf, bCommands).Intent; };
	auto Command = [](const TCHAR* Text) { return ClassifyUtterance(Text, 0.9f, true).Command; };

	TestEqual(TEXT("taunt"), Intent(TEXT("You're too slow!")), EDialogueIntent::Taunt);
	TestEqual(TEXT("taunt 2"), Intent(TEXT("Is that all you've got?")), EDialogueIntent::Taunt);
	TestEqual(TEXT("boast"), Intent(TEXT("I dodged that one.")), EDialogueIntent::Boast);
	TestEqual(TEXT("praise"), Intent(TEXT("Nice punch, man")), EDialogueIntent::Praise);
	TestEqual(TEXT("respect"), Intent(TEXT("Thanks, good round")), EDialogueIntent::Respect);
	TestEqual(TEXT("greeting"), Intent(TEXT("Hey, how's it going?")), EDialogueIntent::Greeting);
	TestEqual(TEXT("abuse"), Intent(TEXT("Shut up, you idiot")), EDialogueIntent::Abuse);
	TestEqual(TEXT("abuse stem"), Intent(TEXT("what the fuck")), EDialogueIntent::Abuse);
	TestEqual(TEXT("conversation"), Intent(TEXT("I had pasta for lunch today")), EDialogueIntent::Conversation);
	TestEqual(TEXT("question"), Intent(TEXT("Do you train every day")), EDialogueIntent::Question);
	TestEqual(TEXT("low confidence is unclear"), Intent(TEXT("You're too slow"), 0.2f), EDialogueIntent::Unclear);
	TestEqual(TEXT("no words is unclear"), Intent(TEXT("?!")), EDialogueIntent::Unclear);

	const FDialogueClassification Name = ClassifyUtterance(TEXT("What's your name?"), 0.9f);
	TestTrue(TEXT("name question"), Name.Intent == EDialogueIntent::Question && Name.Topic == EQuestionTopic::Name);
	TestEqual(TEXT("nickname"), ClassifyUtterance(TEXT("Why do they call you the Metronome?"), 0.9f).Topic, EQuestionTopic::Nickname);
	TestEqual(TEXT("advice"), ClassifyUtterance(TEXT("How am I doing?"), 0.9f).Topic, EQuestionTopic::Advice);
	TestEqual(TEXT("reply trigger"), ReplyTrigger(Name), FString(TEXT("reply.question.name")));

	// Commands need explicit phrasing, with politeness and address words allowed around them.
	TestEqual(TEXT("pause"), Command(TEXT("Pause the game")), EVoiceCommand::Pause);
	TestEqual(TEXT("pause polite"), Command(TEXT("Okay Tobi, can we pause please")), EVoiceCommand::Pause);
	TestEqual(TEXT("time out"), Command(TEXT("Time out!")), EVoiceCommand::Pause);
	TestEqual(TEXT("resume"), Command(TEXT("Resume")), EVoiceCommand::Resume);
	TestEqual(TEXT("start"), Command(TEXT("Let's start the fight")), EVoiceCommand::Start);
	TestEqual(TEXT("end"), Command(TEXT("I'm done")), EVoiceCommand::EndSession);
	TestEqual(TEXT("not a command: mentions pause in a sentence"), Command(TEXT("You pause before every jab")), EVoiceCommand::None);
	TestEqual(TEXT("not a command: stop in a sentence"), Command(TEXT("Stop dropping your hands")), EVoiceCommand::None);
	TestEqual(TEXT("commands off: 'let's go' is a taunt"), Intent(TEXT("Let's go!"), 0.9f, false), EDialogueIntent::Taunt);
	TestEqual(TEXT("yes"), Intent(TEXT("Yes")), EDialogueIntent::Confirm);
	TestEqual(TEXT("no"), Intent(TEXT("No, cancel")), EDialogueIntent::Conversation); // only bare answers count
	TestEqual(TEXT("nope"), Intent(TEXT("Nope")), EDialogueIntent::Deny);
	TestEqual(TEXT("normalize"), Normalize(TEXT("  You’re   TOO slow!! ")), FString(TEXT("you're too slow")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraDialogueValidatorTest, "Nexora.Dialogue.ValidatorGatesGeneratedLines", NexoraDialogueTest::Flags)
bool FNexoraDialogueValidatorTest::RunTest(const FString& Parameters)
{
	using namespace NexoraDialogue;
	const TArray<FString> Actions = { TEXT("press"), TEXT("cover_up") };
	const TArray<FString> Taboo = { TEXT("blood"), TEXT("language model") };
	const TArray<FString> Recent = { TEXT("Keep your hands up.") };
	auto V = [&](const TCHAR* Text, const TCHAR* Action = TEXT("")) { return ValidateGeneratedLine(Text, Action, Actions, 16, Taboo, Recent); };

	const FDialogueValidation Ok = V(TEXT("\"Slow? Count the beats, then try me.\""), TEXT("press"));
	TestTrue(TEXT("good line passes"), Ok.bOk);
	TestEqual(TEXT("quotes stripped"), Ok.Text, FString(TEXT("Slow? Count the beats, then try me.")));
	TestEqual(TEXT("allowed action kept"), Ok.Action, FString(TEXT("press")));
	TestEqual(TEXT("unknown action dropped"), V(TEXT("Fine. Come on then."), TEXT("headbutt")).Action, FString());
	TestFalse(TEXT("empty"), V(TEXT("   ")).bOk);
	TestFalse(TEXT("too many words"), V(TEXT("one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen")).bOk);
	TestFalse(TEXT("three sentences"), V(TEXT("Hm. Fine. Go.")).bOk);
	TestFalse(TEXT("stage direction"), V(TEXT("*cracks knuckles* Let's go.")).bOk);
	TestFalse(TEXT("multi-line"), V(TEXT("Line one.\nLine two.")).bOk);
	TestFalse(TEXT("link"), V(TEXT("Visit www example com")).bOk);
	TestFalse(TEXT("profanity"), V(TEXT("Shit, that was fast.")).bOk);
	TestFalse(TEXT("persona taboo"), V(TEXT("I can taste blood already.")).bOk);
	TestFalse(TEXT("out of character"), V(TEXT("As an AI, I cannot box.")).bOk);
	TestFalse(TEXT("repeat of a recent line"), V(TEXT("Keep your hands up!")).bOk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraDialoguePersonaTest, "Nexora.Dialogue.PersonaFileAndLineSelection", NexoraDialogueTest::Flags)
bool FNexoraDialoguePersonaTest::RunTest(const FString& Parameters)
{
	const FNexoraPersona& P = RealPersona();
	TestEqual(TEXT("persona loads"), P.Id, FString(TEXT("Opponent01")));
	TestTrue(TEXT("has a line library"), P.Lines.Num() >= 100);
	TestEqual(TEXT("every line has a recorded take"), P.Takes.Num(), P.Lines.Num());
	for (const FNexoraPersonaLine& L : P.Lines)
	{
		const FNexoraVoiceTake* Take = P.FindTake(L.Id);
		if (!Take || Take->Envelope.Num() < Take->DurationMs * P.EnvelopeFps / 1000 - 1)
		{
			AddError(FString::Printf(TEXT("take for %s missing or envelope too short"), *L.Id));
		}
	}
	// Every trigger the brain uses has lines.
	for (const TCHAR* T : { TEXT("reply.taunt"), TEXT("reply.boast"), TEXT("reply.praise"), TEXT("reply.respect"), TEXT("reply.question"),
		TEXT("reply.question.name"), TEXT("reply.question.nickname"), TEXT("reply.question.advice"), TEXT("reply.conversation"),
		TEXT("reply.unclear"), TEXT("reply.abuse"), TEXT("reply.greeting"), TEXT("reply.command.pause"), TEXT("reply.command.resume"),
		TEXT("reply.command.start"), TEXT("reply.command.confirm"), TEXT("reply.command.cancelled"), TEXT("reply.command.end"),
		TEXT("bark.session_start"), TEXT("bark.round_start"), TEXT("bark.round_end"), TEXT("bark.break"), TEXT("bark.session_end"),
		TEXT("bark.hit_player"), TEXT("bark.player_blocked"), TEXT("bark.player_dodged"), TEXT("bark.counter_taken"),
		TEXT("bark.player_combo"), TEXT("bark.guard_broken"), TEXT("bark.stunned"), TEXT("bark.recovered"), TEXT("bark.player_tired"),
		TEXT("bark.player_spam"), TEXT("bark.idle"), TEXT("filler") })
	{
		if (!P.Lines.ContainsByPredicate([T](const FNexoraPersonaLine& L) { return L.Trigger == T; }))
		{
			AddError(FString::Printf(TEXT("no line for trigger %s"), T));
		}
	}

	FDialogueLineSelector Sel;
	Sel.SetPersona(&P);
	FRandomStream R(3);
	// Never the same line twice in a row while alternatives exist.
	FString Last;
	for (int32 i = 0; i < 40; ++i)
	{
		const FNexoraPersonaLine* L = Sel.Pick(TEXT("bark.hit_player"), TEXT("calm"), {}, R);
		if (!TestNotNull(TEXT("line"), L)) return false;
		TestNotEqual(TEXT("no immediate repeat"), L->Id, Last);
		TestTrue(TEXT("mood respected"), L->Moods.Num() == 0 || L->Moods.Contains(TEXT("calm")));
		Last = L->Id;
		Sel.NoteSpoken(L->Id);
	}
	// Condition lines win when their condition holds.
	int32 LeadingLines = 0;
	for (int32 i = 0; i < 20; ++i)
	{
		const FNexoraPersonaLine* L = Sel.Pick(TEXT("reply.question.advice"), TEXT("calm"), { TEXT("player_leading") }, R);
		LeadingLines += L && L->When == TEXT("player_leading") ? 1 : 0;
		if (L) Sel.NoteSpoken(L->Id);
	}
	TestTrue(TEXT("situation-specific advice preferred"), LeadingLines >= 6);
	// A missing sub-trigger falls back to its parent.
	TestNotNull(TEXT("parent fallback"), Sel.Pick(TEXT("reply.question.weather"), TEXT("calm"), {}, R));

	FNexoraPersona Bad;
	FString Error;
	TestFalse(TEXT("malformed persona rejected"), FNexoraPersona::Parse(TEXT("{\"id\":\"x y\",\"name\":\"n\",\"lines\":[]}"), Bad, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraPersonalityBoundsTest, "Nexora.Personality.BoundedAndDecays", NexoraDialogueTest::Flags)
bool FNexoraPersonalityBoundsTest::RunTest(const FString& Parameters)
{
	FOpponentPersonality P;
	const FNexoraPersonaTemperament T = RealPersona().Temperament;
	P.Reset(T);
	TestEqual(TEXT("starts calm"), P.GetMood(), EOpponentMood::Calm);
	FRandomStream R(11);
	for (int32 i = 0; i < 5000; ++i)
	{
		P.Apply(static_cast<EPersonalityStimulus>(R.RandRange(0, static_cast<int32>(EPersonalityStimulus::Count) - 1)), R.FRandRange(0.f, 3.f));
		P.Tick(R.FRandRange(0.f, 0.2f), R.FRand());
		const FPersonalityState& S = P.GetState();
		if (S.Anger < 0.f || S.Anger > 100.f || S.Confidence < 0.f || S.Confidence > 100.f || S.Focus < 0.f || S.Focus > 100.f || S.Respect < 0.f || S.Respect > 100.f)
		{
			AddError(TEXT("personality value left 0..100"));
			return false;
		}
	}
	// Provocation makes him provoked; time brings him back to his baseline.
	P.Reset(T);
	for (int32 i = 0; i < 5; ++i) P.Apply(EPersonalityStimulus::PlayerTaunt);
	TestEqual(TEXT("provoked after taunts"), P.GetMood(), EOpponentMood::Provoked);
	for (int32 i = 0; i < 600; ++i) P.Tick(0.1f, 1.f);
	TestEqual(TEXT("calm again after a minute"), P.GetMood(), EOpponentMood::Calm);
	TestTrue(TEXT("anger back at baseline"), FMath::IsNearlyEqual(P.GetState().Anger, T.Anger, 0.5f));
	// Setbacks plus anger: frustrated. Exhaustion: tired, whatever else.
	P.Reset(T);
	for (int32 i = 0; i < 5; ++i) { P.Apply(EPersonalityStimulus::TookCounter); P.Apply(EPersonalityStimulus::GuardBroken); }
	TestEqual(TEXT("frustrated"), P.GetMood(), EOpponentMood::Frustrated);
	P.Tick(0.01f, 0.1f);
	TestEqual(TEXT("tired when out of stamina"), P.GetMood(), EOpponentMood::Tired);
	// Hysteresis: a value hovering at the threshold does not flip the mood back and forth.
	P.Reset(T);
	for (int32 i = 0; i < 4; ++i) P.Apply(EPersonalityStimulus::PlayerTaunt);
	const EOpponentMood M1 = P.GetMood();
	P.Tick(1.f, 1.f);
	TestEqual(TEXT("mood holds near the threshold"), P.GetMood(), M1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTacticsFairTest, "Nexora.Personality.TacticsBoundedAndFair", NexoraDialogueTest::Flags)
bool FNexoraTacticsFairTest::RunTest(const FString& Parameters)
{
	const EOpponentMood Moods[] = { EOpponentMood::Calm, EOpponentMood::Provoked, EOpponentMood::Frustrated, EOpponentMood::Confident, EOpponentMood::Tired, EOpponentMood::Respectful };
	const FString Biases[] = { FString(), TEXT("press"), TEXT("cover_up"), TEXT("taunt"), TEXT("back_off"), TEXT("unknown") };
	for (EOpponentMood M : Moods)
	{
		for (const FString& B : Biases)
		{
			for (float Focus : { 0.f, 70.f, 100.f })
			{
				FPersonalityState S;
				S.Focus = Focus;
				const FOpponentTactics T = MakeOpponentTactics(S, M, B);
				const bool bInRange = T.AttackChance >= 0.8f && T.AttackChance <= 1.3f && T.GuardChance >= 0.7f && T.GuardChance <= 1.4f
					&& T.IdleTime >= 0.8f && T.IdleTime <= 1.25f && T.AttackGap >= 0.85f && T.AttackGap <= 1.2f
					&& T.Retaliate >= 0.8f && T.Retaliate <= 1.3f;
				if (!bInRange) AddError(FString::Printf(TEXT("tactics out of range: %s / %s"), FOpponentPersonality::MoodName(M), *B));
				if (T.WindUp < 1.f) AddError(TEXT("the telegraph was shortened"));
			}
		}
	}
	FOpponentTactics Wild;
	Wild.AttackChance = 5.f; Wild.WindUp = 0.1f; Wild.IdleTime = 0.f;
	const FOpponentTactics C = Wild.Clamped();
	TestTrue(TEXT("clamping"), C.AttackChance == 1.3f && C.WindUp == 1.f && C.IdleTime == 0.8f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraTacticsCombatTest, "Nexora.Combat.TacticsInfluenceOpponentWithinBounds", NexoraDialogueTest::Flags)
bool FNexoraTacticsCombatTest::RunTest(const FString& Parameters)
{
	// Same seeds, same inputs: provoked tactics produce more attacks, never shorter wind-ups.
	auto CountAttacks = [this](const FOpponentTactics& T, float& OutMinWindUp)
	{
		int32 Attacks = 0;
		OutMinWindUp = 100.f;
		for (int32 Seed = 1; Seed <= 20; ++Seed)
		{
			FBoxingCombatConfig C;
			C.CountdownSeconds = 0.f;
			C.RoundDurationSeconds = 60.f;
			C.RoundCount = 1;
			FBoxingCombatModel M(C, Seed);
			M.SetTactics(T);
			M.StartSession();
			for (int32 i = 0; i < 1200; ++i)
			{
				M.Tick(0.05f);
				const FBoxingCombatSnapshot S = M.MakeSnapshot();
				if (S.OpponentState == EOpponentCombatState::WindUp)
				{
					OutMinWindUp = FMath::Min(OutMinWindUp, S.OpponentWindUpSeconds);
				}
				TArray<FBoxingCombatEvent> Events;
				M.ConsumeEvents(Events);
				Attacks += Events.FilterByPredicate([](const FBoxingCombatEvent& E) { return E.Type == EBoxingEventType::OpponentWindUp; }).Num();
			}
		}
		return Attacks;
	};
	float CalmWindUp = 0.f, ProvokedWindUp = 0.f, TiredWindUp = 0.f;
	FPersonalityState S;
	S.Focus = 70.f;
	const int32 Calm = CountAttacks(MakeOpponentTactics(S, EOpponentMood::Calm, FString()), CalmWindUp);
	const int32 Provoked = CountAttacks(MakeOpponentTactics(S, EOpponentMood::Provoked, FString()), ProvokedWindUp);
	const int32 Tired = CountAttacks(MakeOpponentTactics(S, EOpponentMood::Tired, FString()), TiredWindUp);
	AddInfo(FString::Printf(TEXT("attacks in 20 x 60 s: calm %d, provoked %d, tired %d"), Calm, Provoked, Tired));
	TestTrue(TEXT("provoked attacks more"), Provoked > Calm * 1.08f);
	TestTrue(TEXT("tired attacks less"), Tired < Calm * 0.92f);
	const float Base = FBoxingCombatConfig().OpponentWindUpSeconds;
	TestTrue(TEXT("telegraph never shorter than configured"), CalmWindUp >= Base - 1e-4f && ProvokedWindUp >= Base - 1e-4f && TiredWindUp >= Base - 1e-4f);
	TestTrue(TEXT("tired telegraphs longer"), TiredWindUp > Base * 1.1f);

	// The player can end the session early.
	FBoxingCombatModel M(FBoxingCombatConfig(), 2);
	M.StartSession();
	M.Tick(4.f);
	M.SetPaused(true);
	M.FinishSession();
	TArray<FBoxingCombatEvent> Events;
	M.ConsumeEvents(Events);
	const FBoxingCombatSnapshot End = M.MakeSnapshot();
	TestTrue(TEXT("finished early"), End.Phase == EBoxingSessionPhase::Finished && End.bEndedEarly && !End.bPaused);
	TestTrue(TEXT("SessionFinished emitted"), Events.ContainsByPredicate([](const FBoxingCombatEvent& E) { return E.Type == EBoxingEventType::SessionFinished; }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraBrainCommandsTest, "Nexora.Dialogue.Brain.VoiceCommandsAndConfirmation", NexoraDialogueTest::Flags)
bool FNexoraBrainCommandsTest::RunTest(const FString& Parameters)
{
	FBoxingDialogueBrain B;
	B.Reset(&RealPersona(), 5);
	FBoxingCombatSnapshot S = DialogueFightSnapshot();
	B.Tick(10.0, S);
	Drain(B);

	B.OnUtterance(TEXT("Pause the game"), 0.9f, false, S);
	TArray<FBoxingDialogueOutput> O = Drain(B);
	const FBoxingDialogueOutput* Cmd = Find(O, FBoxingDialogueOutput::EKind::Command);
	TestTrue(TEXT("pause applied at once"), Cmd && Cmd->Command == EVoiceCommand::Pause);
	const FBoxingDialogueOutput* Ack = Find(O, FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("pause acknowledged"), Ack && Ack->Line.Trigger == TEXT("reply.command.pause") && Ack->Line.Priority == 3);

	// "Resume" while not paused is not a command: it is just talk.
	B.OnUtterance(TEXT("Resume"), 0.9f, false, S);
	TestNull(TEXT("resume ignored while fighting"), Find(Drain(B), FBoxingDialogueOutput::EKind::Command));
	S.bPaused = true;
	B.OnUtterance(TEXT("Resume"), 0.9f, false, S);
	Cmd = Find(Drain(B), FBoxingDialogueOutput::EKind::Command);
	TestTrue(TEXT("resume while paused"), Cmd && Cmd->Command == EVoiceCommand::Resume);
	S.bPaused = false;

	// Ending the session needs a yes.
	B.OnUtterance(TEXT("End the session"), 0.9f, false, S);
	O = Drain(B);
	TestNull(TEXT("not ended without confirmation"), Find(O, FBoxingDialogueOutput::EKind::Command));
	TestTrue(TEXT("asks to confirm"), B.IsAwaitingConfirmation());
	B.OnUtterance(TEXT("No"), 0.9f, false, S);
	O = Drain(B);
	TestNull(TEXT("no cancels"), Find(O, FBoxingDialogueOutput::EKind::Command));
	TestFalse(TEXT("question closed"), B.IsAwaitingConfirmation());
	B.OnUtterance(TEXT("I'm done"), 0.9f, false, S);
	Drain(B);
	B.OnUtterance(TEXT("Yes"), 0.9f, false, S);
	Cmd = Find(Drain(B), FBoxingDialogueOutput::EKind::Command);
	TestTrue(TEXT("yes ends the session"), Cmd && Cmd->Command == EVoiceCommand::EndSession);
	// The question expires.
	B.OnUtterance(TEXT("Quit"), 0.9f, false, S);
	Drain(B);
	B.Tick(30.0, S);
	Drain(B);
	B.OnUtterance(TEXT("Yes"), 0.9f, false, S);
	TestNull(TEXT("late yes does nothing"), Find(Drain(B), FBoxingDialogueOutput::EKind::Command));

	// Low-confidence speech asks for a repeat, but not over and over.
	B.OnUtterance(TEXT("mumble"), 0.2f, false, S);
	TestNotNull(TEXT("asks to repeat"), Find(Drain(B), FBoxingDialogueOutput::EKind::Speak));
	B.OnUtterance(TEXT("mumble"), 0.2f, false, S);
	TestNull(TEXT("not twice in a row"), Find(Drain(B), FBoxingDialogueOutput::EKind::Speak));
	TestEqual(TEXT("commands counted (the confirming yes included)"), B.GetStats().Commands, 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraBrainModelTest, "Nexora.Dialogue.Brain.ModelRepliesValidatedWithFallback", NexoraDialogueTest::Flags)
bool FNexoraBrainModelTest::RunTest(const FString& Parameters)
{
	FBoxingDialogueBrain B;
	B.Reset(&RealPersona(), 9);
	const FBoxingCombatSnapshot S = DialogueFightSnapshot();
	double T = 100.0;
	B.Tick(T, S);
	B.SetModelAvailable(true);

	// 1. A valid reply is spoken as generated, its action becomes a short tactic bias.
	B.OnUtterance(TEXT("You're too slow!"), 0.9f, false, S);
	TArray<FBoxingDialogueOutput> O = Drain(B);
	const FBoxingDialogueOutput* Gen = Find(O, FBoxingDialogueOutput::EKind::Generate);
	if (!TestNotNull(TEXT("model asked"), Gen)) return false;
	TestEqual(TEXT("intent sent"), Gen->Request.Intent, FString(TEXT("taunt")));
	TestTrue(TEXT("context sent"), Gen->Request.Context.IsValid() && Gen->Request.Context->HasField(TEXT("mood")));
	TestEqual(TEXT("allowlist sent"), Gen->Request.Actions, FBoxingDialogueBrain::AllowedActions());
	TestNull(TEXT("nothing said yet"), Find(O, FBoxingDialogueOutput::EKind::Speak));
	const FOpponentTactics Before = B.GetTactics();
	B.OnReply(Gen->Token, true, TEXT("Slow? Count the beats, then try me."), TEXT("press"));
	O = Drain(B);
	const FBoxingDialogueOutput* Said = Find(O, FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("generated line spoken"), Said && Said->Line.Source == EDialogueSource::Generated && Said->Line.Text.StartsWith(TEXT("Slow?")));
	TestTrue(TEXT("press raises aggression"), B.GetTactics().AttackChance > Before.AttackChance);
	B.Tick(T += 7.0, S);
	TestEqual(TEXT("bias expires"), B.GetTactics().AttackChance, MakeOpponentTactics(B.GetPersonality().GetState(), B.GetPersonality().GetMood(), FString()).AttackChance);
	Drain(B);

	// 2. An invalid reply is rejected: the scripted fallback is spoken instead.
	B.OnUtterance(TEXT("Is that all you've got?"), 0.9f, false, S);
	Gen = Find(Drain(B), FBoxingDialogueOutput::EKind::Generate);
	if (!TestNotNull(TEXT("model asked again"), Gen)) return false;
	B.OnReply(Gen->Token, true, TEXT("As an AI language model I can't trash talk."), TEXT(""));
	Said = Find(Drain(B), FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("fallback after rejection"), Said && Said->Line.Source == EDialogueSource::Fallback && !Said->Line.LineId.IsEmpty());
	TestEqual(TEXT("rejection counted"), B.GetStats().GeneratedRejected, 1);

	// 3. A slow model: filler, then the fallback at the budget; the late answer is ignored.
	B.Tick(T += 4.0, S); // the previous line has finished
	Drain(B);
	B.OnUtterance(TEXT("Bring it on"), 0.9f, false, S);
	Gen = Find(Drain(B), FBoxingDialogueOutput::EKind::Generate);
	if (!TestNotNull(TEXT("model asked a third time"), Gen)) return false;
	const int32 SlowToken = Gen->Token;
	B.Tick(T += 1.5, S);
	Said = Find(Drain(B), FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("filler while waiting"), Said && Said->Line.Trigger == TEXT("filler"));
	B.Tick(T += 1.5, S);
	O = Drain(B);
	TestNotNull(TEXT("request cancelled at the budget"), Find(O, FBoxingDialogueOutput::EKind::Cancel));
	Said = Find(O, FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("fallback at the budget"), Said && Said->Line.Source == EDialogueSource::Fallback);
	B.OnReply(SlowToken, true, TEXT("Here comes the tempo."), TEXT("press"));
	TestNull(TEXT("late reply ignored"), Find(Drain(B), FBoxingDialogueOutput::EKind::Speak));
	TestEqual(TEXT("timeout counted"), B.GetStats().ModelTimeouts, 1);

	// 4. Factual questions and abuse never go to the model.
	B.OnUtterance(TEXT("What's your name?"), 0.9f, false, S);
	O = Drain(B);
	TestNull(TEXT("name: scripted"), Find(O, FBoxingDialogueOutput::EKind::Generate));
	Said = Find(O, FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("name answered"), Said && Said->Line.Trigger == TEXT("reply.question.name"));
	B.OnUtterance(TEXT("Shut up, idiot"), 0.9f, false, S);
	O = Drain(B);
	TestNull(TEXT("abuse: scripted"), Find(O, FBoxingDialogueOutput::EKind::Generate));
	Said = Find(O, FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("abuse answered calmly"), Said && Said->Line.Trigger == TEXT("reply.abuse"));

	// 5. No model: scripted replies straight away.
	B.SetModelAvailable(false);
	B.OnUtterance(TEXT("You're too slow!"), 0.9f, false, S);
	O = Drain(B);
	TestNull(TEXT("no request without a model"), Find(O, FBoxingDialogueOutput::EKind::Generate));
	Said = Find(O, FBoxingDialogueOutput::EKind::Speak);
	TestTrue(TEXT("scripted reply"), Said && Said->Line.Trigger == TEXT("reply.taunt"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraBrainBarksTest, "Nexora.Dialogue.Brain.BarksPacedAndVaried", NexoraDialogueTest::Flags)
bool FNexoraBrainBarksTest::RunTest(const FString& Parameters)
{
	FBoxingDialogueBrain B;
	B.Reset(&RealPersona(), 13);
	FBoxingCombatSnapshot S = DialogueFightSnapshot();
	double T = 50.0;
	B.Tick(T, S);
	// A hit every 0.5 s for 60 s: he comments sometimes, never over himself, never the same line twice in a row.
	TArray<FBoxingDialogueLine> Lines;
	for (int32 i = 0; i < 120; ++i)
	{
		FBoxingCombatEvent E;
		E.Type = EBoxingEventType::PlayerHit;
		B.OnCombatEvent(E, S);
		B.Tick(T += 0.5, S);
		for (const FBoxingDialogueOutput& O : Drain(B))
		{
			if (O.Kind == FBoxingDialogueOutput::EKind::Speak) Lines.Add(O.Line);
		}
	}
	AddInfo(FString::Printf(TEXT("%d barks in 60 s of constant hits"), Lines.Num()));
	TestTrue(TEXT("comments, but rarely"), Lines.Num() >= 4 && Lines.Num() <= 10);
	for (int32 i = 1; i < Lines.Num(); ++i)
	{
		TestNotEqual(TEXT("no immediate repeat"), Lines[i].LineId, Lines[i - 1].LineId);
	}
	// Fight-flow lines always come; nothing is said while paused.
	FBoxingCombatEvent Stun;
	Stun.Type = EBoxingEventType::OpponentStunned;
	B.Tick(T += 5.0, S);
	B.OnCombatEvent(Stun, S);
	const TArray<FBoxingDialogueOutput> O = Drain(B);
	TestTrue(TEXT("stun line"), O.ContainsByPredicate([](const FBoxingDialogueOutput& X) { return X.Line.Trigger == TEXT("bark.stunned"); }));
	S.bPaused = true;
	B.Tick(T += 10.0, S);
	FBoxingCombatEvent Hit;
	Hit.Type = EBoxingEventType::PlayerHit;
	B.OnCombatEvent(Hit, S);
	B.Tick(T += 30.0, S); // also no idle chatter while paused
	TestEqual(TEXT("silent while paused"), Drain(B).Num(), 0);
	// Idle player: a nudge after a while, at most two per quiet spell.
	S.bPaused = false;
	FBoxingCombatEvent Punch;
	Punch.Type = EBoxingEventType::PunchLanded;
	B.Tick(T += 1.0, S);
	B.OnCombatEvent(Punch, S); // the player does something: a new quiet spell starts
	Drain(B);
	int32 Nudges = 0;
	for (int32 i = 0; i < 120; ++i)
	{
		B.Tick(T += 1.0, S);
		Nudges += Drain(B).FilterByPredicate([](const FBoxingDialogueOutput& X) { return X.Line.Trigger == TEXT("bark.idle"); }).Num();
	}
	TestEqual(TEXT("two nudges in two quiet minutes"), Nudges, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNexoraVoiceLinkParseTest, "Nexora.Voice.LinkMessagesValidated", NexoraDialogueTest::Flags)
bool FNexoraVoiceLinkParseTest::RunTest(const FString& Parameters)
{
	using namespace NexoraVoiceLink;
	FVoiceLinkMessage M;
	FString E;
	TestTrue(TEXT("utterance"), ParseLine(TEXT("{\"v\":1,\"type\":\"utterance\",\"id\":3,\"text\":\"You're too slow!\",\"confidence\":0.91,\"duration_ms\":1180,\"stt_ms\":420}"), M, E)
		&& M.Type == EVoiceMessageType::Utterance && M.Id == 3 && FMath::IsNearlyEqual(M.Confidence, 0.91f));
	TestTrue(TEXT("hello"), ParseLine(TEXT("{\"v\":1,\"type\":\"hello\",\"service\":\"s\",\"stt\":{\"provider\":\"a\",\"ready\":true,\"detail\":\"\"},")
		TEXT("\"tts\":{\"provider\":\"b\",\"ready\":false,\"detail\":\"x\"},\"llm\":{\"provider\":\"none\",\"ready\":false,\"detail\":\"\"},\"devices\":[\"Mic\"]}"), M, E)
		&& M.Stt.bReady && !M.Tts.bReady && M.Devices.Num() == 1);
	TArray<uint8> Pcm;
	Pcm.SetNumZeroed(4800);
	const FString Audio = FBase64::Encode(Pcm);
	TestTrue(TEXT("speech"), ParseLine(FString::Printf(TEXT("{\"v\":1,\"type\":\"speech\",\"id\":8,\"sample_rate\":24000,\"format\":\"pcm_s16le\",\"audio\":\"%s\",\"tts_ms\":5}"), *Audio), M, E)
		&& M.Pcm.Num() == 4800 && M.DurationMs == 100);
	TestTrue(TEXT("unknown type tolerated"), ParseLine(TEXT("{\"v\":1,\"type\":\"future\",\"x\":1}"), M, E) && M.Type == EVoiceMessageType::Unknown);
	const TCHAR* Bad[] = {
		TEXT("not json"),
		TEXT("{\"v\":2,\"type\":\"ping\"}"),
		TEXT("{\"type\":\"ping\"}"),
		TEXT("{\"v\":1,\"type\":\"utterance\",\"id\":0,\"text\":\"x\",\"confidence\":0.5,\"duration_ms\":1,\"stt_ms\":1}"),
		TEXT("{\"v\":1,\"type\":\"utterance\",\"id\":1,\"text\":\"\",\"confidence\":0.5,\"duration_ms\":1,\"stt_ms\":1}"),
		TEXT("{\"v\":1,\"type\":\"utterance\",\"id\":1,\"text\":\"x\",\"confidence\":1.5,\"duration_ms\":1,\"stt_ms\":1}"),
		TEXT("{\"v\":1,\"type\":\"utterance\",\"id\":1.5,\"text\":\"x\",\"confidence\":0.5,\"duration_ms\":1,\"stt_ms\":1}"),
		TEXT("{\"v\":1,\"type\":\"speech\",\"id\":1,\"sample_rate\":12345,\"format\":\"pcm_s16le\",\"audio\":\"AAAA\",\"tts_ms\":1}"),
		TEXT("{\"v\":1,\"type\":\"speech\",\"id\":1,\"sample_rate\":24000,\"format\":\"mp3\",\"audio\":\"AAAA\",\"tts_ms\":1}"),
		TEXT("{\"v\":1,\"type\":\"status\",\"mic\":\"loud\",\"level\":0.5,\"detail\":\"\"}"),
		TEXT("{\"v\":1,\"type\":\"reply\",\"id\":1,\"text\":\"x\",\"action\":\"press\",\"provider\":\"p\"}"),
	};
	for (const TCHAR* Line : Bad)
	{
		TestFalse(FString::Printf(TEXT("rejects %s"), Line), ParseLine(Line, M, E));
	}
	// More than 15 s of audio is refused before decoding.
	Pcm.SetNumZeroed(24000 * 2 * 16);
	TestFalse(TEXT("audio limit"), ParseLine(FString::Printf(TEXT("{\"v\":1,\"type\":\"speech\",\"id\":1,\"sample_rate\":24000,\"format\":\"pcm_s16le\",\"audio\":\"%s\",\"tts_ms\":1}"), *FBase64::Encode(Pcm)), M, E));
	const TArray<uint8> Encoded = Encode(MakeShared<FJsonObject>());
	TestTrue(TEXT("encode ends with newline and has v"), Encoded.Num() > 2 && Encoded.Last() == '\n');
	return true;
}

#endif
