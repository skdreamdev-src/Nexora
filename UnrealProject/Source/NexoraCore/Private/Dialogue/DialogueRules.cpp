// Copyright Nexora project.
#include "Dialogue/DialogueRules.h"

namespace
{
	/** " a b c " form, so phrase tests are whole-word: Padded.Contains(" too slow "). */
	FString Pad(const FString& Normalized) { return TEXT(" ") + Normalized + TEXT(" "); }

	bool HasPhrase(const FString& Padded, const TCHAR* Phrase)
	{
		return Padded.Contains(FString::Printf(TEXT(" %s "), Phrase));
	}

	bool HasAny(const FString& Padded, std::initializer_list<const TCHAR*> Phrases)
	{
		for (const TCHAR* P : Phrases)
		{
			if (HasPhrase(Padded, P))
			{
				return true;
			}
		}
		return false;
	}

	bool StartsWithAny(const FString& Normalized, std::initializer_list<const TCHAR*> Phrases)
	{
		const FString Padded = Normalized + TEXT(" ");
		for (const TCHAR* P : Phrases)
		{
			if (Padded.StartsWith(FString(P) + TEXT(" ")))
			{
				return true;
			}
		}
		return false;
	}

	/** Removes politeness and address words so "okay tobi pause the game please" -> "pause the game". */
	FString CoreCommand(const FString& Normalized)
	{
		static const TSet<FString> Filler = {
			TEXT("please"), TEXT("ok"), TEXT("okay"), TEXT("hey"), TEXT("tobi"), TEXT("now"), TEXT("right"), TEXT("so"),
			TEXT("um"), TEXT("uh"), TEXT("can"), TEXT("could"), TEXT("we"), TEXT("you"), TEXT("lets"), TEXT("let's"),
			TEXT("just"), TEXT("i"), TEXT("want"), TEXT("to"), TEXT("would"), TEXT("like"), TEXT("metronome"), TEXT("the") };
		TArray<FString> Words;
		Normalized.ParseIntoArray(Words, TEXT(" "));
		TArray<FString> Kept;
		for (const FString& W : Words)
		{
			if (!Filler.Contains(W))
			{
				Kept.Add(W);
			}
		}
		return FString::Join(Kept, TEXT(" "));
	}

	EVoiceCommand MatchCommand(const FString& Normalized)
	{
		const FString Core = CoreCommand(Normalized);
		static const TSet<FString> Pause = {
			TEXT("pause"), TEXT("pause game"), TEXT("pause fight"), TEXT("pause match"), TEXT("pause session"), TEXT("pause it"),
			TEXT("time out"), TEXT("timeout"), TEXT("hold on"), TEXT("stop"), TEXT("stop fight"), TEXT("stop clock"),
			TEXT("take break"), TEXT("take a break"), TEXT("take a breather"), TEXT("break"), TEXT("wait") };
		static const TSet<FString> Resume = {
			TEXT("resume"), TEXT("unpause"), TEXT("continue"), TEXT("go"), TEXT("time in"), TEXT("back to it"),
			TEXT("keep going"), TEXT("resume game"), TEXT("resume fight"), TEXT("carry on"), TEXT("play"), TEXT("fight") };
		static const TSet<FString> Start = {
			TEXT("start"), TEXT("start fight"), TEXT("start game"), TEXT("start match"), TEXT("start session"),
			TEXT("start round"), TEXT("new fight"), TEXT("new game"), TEXT("new session"), TEXT("restart"), TEXT("rematch"),
			TEXT("again"), TEXT("go again"), TEXT("start again"), TEXT("begin"), TEXT("box"), TEXT("ready"), TEXT("i'm ready"), TEXT("im ready") };
		static const TSet<FString> End = {
			TEXT("end session"), TEXT("end game"), TEXT("end fight"), TEXT("quit"), TEXT("quit game"), TEXT("exit"),
			TEXT("exit game"), TEXT("stop session"), TEXT("stop game"), TEXT("stop training"), TEXT("end training"),
			TEXT("i'm done"), TEXT("im done"), TEXT("i quit"), TEXT("that's enough"), TEXT("thats enough"), TEXT("call it") };
		if (Pause.Contains(Core)) return EVoiceCommand::Pause;
		if (End.Contains(Core) || End.Contains(Normalized)) return EVoiceCommand::EndSession;
		if (Resume.Contains(Core)) return EVoiceCommand::Resume;
		if (Start.Contains(Core) || Start.Contains(Normalized)) return EVoiceCommand::Start;
		return EVoiceCommand::None;
	}

	const TArray<FString>& ProfanityStems()
	{
		static const TArray<FString> Stems = {
			TEXT("fuck"), TEXT("shit"), TEXT("bitch"), TEXT("bastard"), TEXT("asshole"), TEXT("arsehole"), TEXT("cunt"),
			TEXT("dickhead"), TEXT("wanker"), TEXT("twat"), TEXT("motherf"), TEXT("bollocks"), TEXT("prick"), TEXT("slut"),
			TEXT("whore"), TEXT("retard") };
		return Stems;
	}

	int32 CountWords(const FString& S)
	{
		TArray<FString> W;
		S.ParseIntoArrayWS(W);
		return W.Num();
	}
}

namespace NexoraDialogue
{
	FString Normalize(const FString& Text)
	{
		FString Out;
		Out.Reserve(Text.Len());
		bool bSpace = true;
		for (TCHAR C : Text)
		{
			if (C == TEXT('\x2019') || C == TEXT('\x2018') || C == TEXT('`'))
			{
				C = TEXT('\'');
			}
			if (FChar::IsAlnum(C) || C == TEXT('\''))
			{
				Out.AppendChar(FChar::ToLower(C));
				bSpace = false;
			}
			else if (!bSpace)
			{
				Out.AppendChar(TEXT(' '));
				bSpace = true;
			}
		}
		Out.TrimEndInline();
		return Out;
	}

	bool ContainsProfanity(const FString& NormalizedText)
	{
		TArray<FString> Words;
		NormalizedText.ParseIntoArray(Words, TEXT(" "));
		for (const FString& W : Words)
		{
			for (const FString& Stem : ProfanityStems())
			{
				if (W.StartsWith(Stem))
				{
					return true;
				}
			}
		}
		return false;
	}

	float Similarity(const FString& A, const FString& B)
	{
		TArray<FString> WA, WB;
		Normalize(A).ParseIntoArray(WA, TEXT(" "));
		Normalize(B).ParseIntoArray(WB, TEXT(" "));
		const TSet<FString> SA(WA), SB(WB);
		if (SA.Num() == 0 && SB.Num() == 0)
		{
			return 1.f;
		}
		const int32 Inter = SA.Intersect(SB).Num();
		const int32 Union = SA.Union(SB).Num();
		return Union > 0 ? static_cast<float>(Inter) / Union : 0.f;
	}

	FDialogueClassification ClassifyUtterance(const FString& Text, float Confidence, bool bAllowCommands)
	{
		FDialogueClassification C;
		C.Normalized = Normalize(Text);
		const bool bHasLetters = C.Normalized.Len() >= 2;
		if (!bHasLetters || Confidence < MinRecognitionConfidence)
		{
			C.Intent = EDialogueIntent::Unclear;
			return C;
		}
		const FString& N = C.Normalized;
		const FString P = Pad(N);
		const bool bQuestionMark = Text.TrimEnd().EndsWith(TEXT("?"));

		if (ContainsProfanity(N) || HasAny(P, { TEXT("shut up"), TEXT("you suck"), TEXT("loser"), TEXT("idiot"), TEXT("moron"), TEXT("stupid") }))
		{
			C.Intent = EDialogueIntent::Abuse;
			return C;
		}
		if (bAllowCommands)
		{
			C.Command = MatchCommand(N);
			if (C.Command != EVoiceCommand::None)
			{
				C.Intent = EDialogueIntent::Command;
				return C;
			}
		}
		static const TSet<FString> Yes = { TEXT("yes"), TEXT("yeah"), TEXT("yep"), TEXT("yes please"), TEXT("confirm"), TEXT("do it"), TEXT("sure"), TEXT("correct") };
		static const TSet<FString> No = { TEXT("no"), TEXT("nope"), TEXT("nah"), TEXT("cancel"), TEXT("never mind"), TEXT("no thanks"), TEXT("don't"), TEXT("dont") };
		if (Yes.Contains(N)) { C.Intent = EDialogueIntent::Confirm; return C; }
		if (No.Contains(N)) { C.Intent = EDialogueIntent::Deny; return C; }

		if (StartsWithAny(N, { TEXT("hi"), TEXT("hello"), TEXT("hey"), TEXT("yo"), TEXT("good morning"), TEXT("good evening"),
			TEXT("good afternoon"), TEXT("what's up"), TEXT("whats up"), TEXT("sup"), TEXT("how are you"), TEXT("how's it going"), TEXT("hiya") })
			&& CountWords(N) <= 5)
		{
			C.Intent = EDialogueIntent::Greeting;
			return C;
		}
		// Questions about him and requests for advice have scripted, factual answers.
		if (HasAny(P, { TEXT("your name"), TEXT("who are you"), TEXT("what do they call you"), TEXT("what should i call you") }))
		{
			C.Intent = EDialogueIntent::Question;
			C.Topic = EQuestionTopic::Name;
			return C;
		}
		if (HasAny(P, { TEXT("metronome"), TEXT("nickname"), TEXT("why do they call you"), TEXT("why are you called") }))
		{
			C.Intent = EDialogueIntent::Question;
			C.Topic = EQuestionTopic::Nickname;
			return C;
		}
		if (HasAny(P, { TEXT("how am i doing"), TEXT("how'm i doing"), TEXT("any tips"), TEXT("tips"), TEXT("advice"), TEXT("what should i do"),
			TEXT("how do i"), TEXT("how can i"), TEXT("how should i"), TEXT("help me"), TEXT("what am i doing wrong"), TEXT("teach me") }))
		{
			C.Intent = EDialogueIntent::Question;
			C.Topic = EQuestionTopic::Advice;
			return C;
		}
		if (HasAny(P, { TEXT("i dodged"), TEXT("i slipped"), TEXT("i blocked"), TEXT("got you"), TEXT("gotcha"), TEXT("did you see that"),
			TEXT("i'm the best"), TEXT("i'm faster"), TEXT("i'm better"), TEXT("i'm winning"), TEXT("too easy"), TEXT("can't touch me"),
			TEXT("cant touch me"), TEXT("you can't hit me"), TEXT("missed me"), TEXT("that's how it's done"), TEXT("i got you"), TEXT("easy") }))
		{
			C.Intent = EDialogueIntent::Boast;
			return C;
		}
		if (HasAny(P, { TEXT("too slow"), TEXT("so slow"), TEXT("slow"), TEXT("weak"), TEXT("is that all"), TEXT("that all you got"),
			TEXT("come on"), TEXT("you're done"), TEXT("you're finished"), TEXT("i'll knock"), TEXT("i'll beat"), TEXT("i'll destroy"),
			TEXT("you can't"), TEXT("you hit like"), TEXT("bring it"), TEXT("try me"), TEXT("scared"), TEXT("going down"), TEXT("soft"),
			TEXT("pathetic"), TEXT("old man"), TEXT("hit me"), TEXT("show me"), TEXT("you're tired"), TEXT("getting tired"), TEXT("tired already"),
			TEXT("my grandma"), TEXT("my nan"), TEXT("let's go"), TEXT("lets go"), TEXT("you're nothing") }))
		{
			C.Intent = EDialogueIntent::Taunt;
			return C;
		}
		if (HasAny(P, { TEXT("thank you"), TEXT("thanks"), TEXT("sorry"), TEXT("my bad"), TEXT("good fight"), TEXT("good session"),
			TEXT("good round"), TEXT("gg"), TEXT("well fought"), TEXT("fair play"), TEXT("touch gloves"), TEXT("respect"), TEXT("apologies") }))
		{
			C.Intent = EDialogueIntent::Respect;
			return C;
		}
		if (HasAny(P, { TEXT("nice"), TEXT("good shot"), TEXT("good punch"), TEXT("good one"), TEXT("good job"), TEXT("good move"),
			TEXT("great"), TEXT("well done"), TEXT("impressive"), TEXT("you're good"), TEXT("you're fast"), TEXT("strong"), TEXT("that hurt"),
			TEXT("ouch"), TEXT("wow"), TEXT("awesome") }))
		{
			C.Intent = EDialogueIntent::Praise;
			return C;
		}
		if (bQuestionMark || StartsWithAny(N, { TEXT("what"), TEXT("why"), TEXT("how"), TEXT("who"), TEXT("where"), TEXT("when"),
			TEXT("can"), TEXT("could"), TEXT("do"), TEXT("does"), TEXT("did"), TEXT("are"), TEXT("is"), TEXT("will"), TEXT("would"),
			TEXT("should"), TEXT("have") }))
		{
			C.Intent = EDialogueIntent::Question;
			return C;
		}
		C.Intent = EDialogueIntent::Conversation;
		return C;
	}

	const TCHAR* IntentName(EDialogueIntent Intent)
	{
		switch (Intent)
		{
		case EDialogueIntent::Unclear: return TEXT("unclear");
		case EDialogueIntent::Command: return TEXT("command");
		case EDialogueIntent::Confirm: return TEXT("confirm");
		case EDialogueIntent::Deny: return TEXT("deny");
		case EDialogueIntent::Greeting: return TEXT("greeting");
		case EDialogueIntent::Taunt: return TEXT("taunt");
		case EDialogueIntent::Boast: return TEXT("boast");
		case EDialogueIntent::Praise: return TEXT("praise");
		case EDialogueIntent::Respect: return TEXT("respect");
		case EDialogueIntent::Question: return TEXT("question");
		case EDialogueIntent::Abuse: return TEXT("abuse");
		case EDialogueIntent::Conversation: return TEXT("conversation");
		}
		return TEXT("?");
	}

	const TCHAR* CommandName(EVoiceCommand Command)
	{
		switch (Command)
		{
		case EVoiceCommand::None: return TEXT("none");
		case EVoiceCommand::Pause: return TEXT("pause");
		case EVoiceCommand::Resume: return TEXT("resume");
		case EVoiceCommand::Start: return TEXT("start");
		case EVoiceCommand::EndSession: return TEXT("end_session");
		}
		return TEXT("?");
	}

	FString ReplyTrigger(const FDialogueClassification& C)
	{
		switch (C.Intent)
		{
		case EDialogueIntent::Question:
			switch (C.Topic)
			{
			case EQuestionTopic::Name: return TEXT("reply.question.name");
			case EQuestionTopic::Nickname: return TEXT("reply.question.nickname");
			case EQuestionTopic::Advice: return TEXT("reply.question.advice");
			default: return TEXT("reply.question");
			}
		case EDialogueIntent::Confirm:
		case EDialogueIntent::Deny:
			return TEXT("reply.conversation");
		default:
			return FString(TEXT("reply.")) + IntentName(C.Intent);
		}
	}

	FDialogueValidation ValidateGeneratedLine(const FString& InText, const FString& Action,
		const TArray<FString>& AllowedActions, int32 MaxWords, const TArray<FString>& Taboo, const TArray<FString>& RecentLines)
	{
		FDialogueValidation V;
		FString T = InText.TrimStartAndEnd();
		// Wrapping quotes are harmless: strip them.
		while (T.Len() >= 2 && (T[0] == TEXT('"') || T[0] == TEXT('\x201C')) && (T[T.Len() - 1] == TEXT('"') || T[T.Len() - 1] == TEXT('\x201D')))
		{
			T = T.Mid(1, T.Len() - 2).TrimStartAndEnd();
		}
		auto Fail = [&V](const TCHAR* Why) { V.bOk = false; V.Reason = Why; return V; };
		if (T.IsEmpty()) return Fail(TEXT("empty"));
		if (T.Len() > 160) return Fail(TEXT("too long"));
		int32 Sentences = 0;
		bool bInEnd = false;
		for (TCHAR C : T)
		{
			if (C == TEXT('\n') || C == TEXT('\r') || C == TEXT('\t')) return Fail(TEXT("multi-line"));
			const bool bAllowed = FChar::IsAlnum(C) || C == TEXT(' ') || C == TEXT('\'') || C == TEXT('\x2019') || C == TEXT(',')
				|| C == TEXT('.') || C == TEXT('!') || C == TEXT('?') || C == TEXT('-') || C == TEXT('\x2014') || C == TEXT(':')
				|| C == TEXT(';') || C == TEXT('\x2026') || C == TEXT('"');
			if (!bAllowed) return Fail(TEXT("markup or unusual characters"));
			const bool bEnd = C == TEXT('.') || C == TEXT('!') || C == TEXT('?') || C == TEXT('\x2026');
			if (bEnd && !bInEnd) ++Sentences;
			bInEnd = bEnd;
		}
		Sentences += bInEnd ? 0 : 1; // trailing words without a full stop are a sentence too
		if (Sentences > 2) return Fail(TEXT("more than two sentences"));
		if (CountWords(T) > MaxWords + 2) return Fail(TEXT("too many words"));
		const FString N = Normalize(T);
		const FString P = Pad(N);
		if (ContainsProfanity(N)) return Fail(TEXT("profanity"));
		if (HasAny(P, { TEXT("http"), TEXT("www"), TEXT("com") })) return Fail(TEXT("link"));
		if (HasAny(P, { TEXT("as an ai"), TEXT("an ai"), TEXT("language model"), TEXT("chatbot"), TEXT("assistant"), TEXT("chatgpt"),
			TEXT("openai"), TEXT("anthropic"), TEXT("claude"), TEXT("prompt"), TEXT("i cannot"), TEXT("i can't help") }))
		{
			return Fail(TEXT("out of character"));
		}
		for (const FString& Word : Taboo)
		{
			if (!Word.IsEmpty() && HasPhrase(P, *Normalize(Word)))
			{
				return Fail(TEXT("persona taboo word"));
			}
		}
		for (const FString& Recent : RecentLines)
		{
			if (Similarity(T, Recent) >= 0.75f)
			{
				return Fail(TEXT("repeats a recent line"));
			}
		}
		V.bOk = true;
		V.Text = T;
		V.Action = AllowedActions.Contains(Action) ? Action : FString();
		return V;
	}
}

// ---------------------------------------------------------------- line selection

const FNexoraPersonaLine* FDialogueLineSelector::Pick(const FString& Trigger, const FString& Mood, const TSet<FString>& Conditions, FRandomStream& Random) const
{
	FString T = Trigger;
	while (!T.IsEmpty())
	{
		if (const FNexoraPersonaLine* Line = PickExact(T, Mood, Conditions, Random))
		{
			return Line;
		}
		int32 Dot = INDEX_NONE;
		if (!T.FindLastChar(TEXT('.'), Dot) || Dot <= T.Find(TEXT(".")))
		{
			break; // keep at least "reply.x" / "bark.x"
		}
		T.LeftInline(Dot);
	}
	return nullptr;
}

const FNexoraPersonaLine* FDialogueLineSelector::PickExact(const FString& Trigger, const FString& Mood, const TSet<FString>& Conditions, FRandomStream& Random) const
{
	if (!Persona)
	{
		return nullptr;
	}
	struct FCandidate { const FNexoraPersonaLine* Line; float Weight; int32 LastUse; };
	TArray<FCandidate> All;
	for (const FNexoraPersonaLine& L : Persona->Lines)
	{
		if (L.Trigger != Trigger)
		{
			continue;
		}
		const bool bMoodOk = L.Moods.Num() == 0 || L.Moods.Contains(Mood);
		const bool bWhenOk = L.When.IsEmpty() || Conditions.Contains(L.When);
		if (!bMoodOk || !bWhenOk)
		{
			continue;
		}
		// Specific lines (for this mood or situation) are preferred over generic ones.
		const float Weight = 1.f + (L.Moods.Num() > 0 ? 2.f : 0.f) + (L.When.IsEmpty() ? 0.f : 3.f);
		const int32 LastUse = History.FindLast(L.Id);
		All.Add({ &L, Weight, LastUse });
	}
	if (All.Num() == 0)
	{
		return nullptr;
	}
	const int32 RecentStart = FMath::Max(0, History.Num() - RecentWindow);
	TArray<FCandidate> Fresh = All.FilterByPredicate([RecentStart](const FCandidate& C) { return C.LastUse < RecentStart; });
	if (Fresh.Num() == 0)
	{
		// Everything was said recently: the least recently used line.
		All.Sort([](const FCandidate& A, const FCandidate& B) { return A.LastUse < B.LastUse; });
		return All[0].Line;
	}
	float Total = 0.f;
	for (const FCandidate& C : Fresh) Total += C.Weight;
	float Roll = Random.FRand() * Total;
	for (const FCandidate& C : Fresh)
	{
		Roll -= C.Weight;
		if (Roll <= 0.f)
		{
			return C.Line;
		}
	}
	return Fresh.Last().Line;
}

void FDialogueLineSelector::NoteSpoken(const FString& LineId)
{
	History.Add(LineId);
	if (History.Num() > 64)
	{
		History.RemoveAt(0, History.Num() - 64);
	}
}
