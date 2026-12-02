// Copyright Nexora project.
#include "Games/CornerQuizModel.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void FCornerQuizModel::Reset(const FQuizConfig& InConfig, const TArray<FQuizQuestion>& Pool, int32 Seed)
{
	Config = InConfig;
	Random.Initialize(Seed);
	Questions = Pool;
	// Shuffle, then keep the first N.
	for (int32 i = Questions.Num() - 1; i > 0; --i)
	{
		Questions.Swap(i, Random.RandRange(0, i));
	}
	if (Questions.Num() > Config.Questions)
	{
		Questions.SetNum(Config.Questions);
	}
	Events.Reset();
	Step = EQuizStep::Ready;
	bPausedFlag = false;
	StepTime = StepDuration = 0.f;
	Index = 0;
	Choice = -1;
	bCorrect = false;
	Correct = Wrong = TimedOut = Score = Streak = BestStreak = Answered = 0;
	AnswerSecondsSum = 0.0;
}

FQuizEvent& FCornerQuizModel::Emit(EQuizEventType Type)
{
	FQuizEvent& E = Events.AddDefaulted_GetRef();
	E.Type = Type;
	E.Index = Index;
	return E;
}

float FCornerQuizModel::RevealSeconds() const
{
	const float Explain = Questions.IsValidIndex(Index) ? Questions[Index].ExplainSeconds : 2.f;
	return Config.ReactSeconds + Explain + Config.RevealPadSeconds;
}

void FCornerQuizModel::Start()
{
	Step = EQuizStep::Countdown;
	StepTime = 0.f;
	StepDuration = Config.CountdownSeconds;
	if (StepDuration <= 0.f)
	{
		Step = EQuizStep::Intro;
		StepDuration = Config.IntroSeconds;
		Emit(EQuizEventType::Go);
	}
}

void FCornerQuizModel::Finish()
{
	if (Step == EQuizStep::Done)
	{
		return;
	}
	Step = EQuizStep::Done;
	StepTime = StepDuration = 0.f;
	Emit(EQuizEventType::Finished);
}

void FCornerQuizModel::Ask(int32 InIndex)
{
	Index = InIndex;
	if (!Questions.IsValidIndex(Index))
	{
		Finish();
		return;
	}
	Step = EQuizStep::Asking;
	StepTime = 0.f;
	StepDuration = Questions[Index].AskSeconds + Config.AnswerSeconds;
	Choice = -1;
	bCorrect = false;
	Emit(EQuizEventType::Ask);
}

void FCornerQuizModel::Tick(float DeltaSeconds)
{
	if (bPausedFlag || DeltaSeconds <= 0.f || Step == EQuizStep::Ready || Step == EQuizStep::Done)
	{
		return;
	}
	StepTime += DeltaSeconds;
	if (StepTime < StepDuration)
	{
		return;
	}
	switch (Step)
	{
	case EQuizStep::Countdown:
		Emit(EQuizEventType::Go);
		Step = EQuizStep::Intro;
		StepTime = 0.f;
		StepDuration = Config.IntroSeconds;
		break;
	case EQuizStep::Intro:
		Ask(0);
		break;
	case EQuizStep::Asking:
	{
		++TimedOut;
		Streak = 0;
		Emit(EQuizEventType::TimedOut);
		Step = EQuizStep::Reveal;
		StepTime = 0.f;
		StepDuration = RevealSeconds();
		break;
	}
	case EQuizStep::Reveal:
		if (Index + 1 < Questions.Num())
		{
			Ask(Index + 1);
		}
		else
		{
			Finish();
		}
		break;
	default:
		break;
	}
}

void FCornerQuizModel::Answer(int32 InChoice)
{
	if (bPausedFlag || Step != EQuizStep::Asking || !Questions.IsValidIndex(Index) || InChoice < 0 || InChoice > 2 || StepTime < 0.3f)
	{
		return;
	}
	const FQuizQuestion& Q = Questions[Index];
	Choice = InChoice;
	bCorrect = InChoice == Q.Answer;
	const float After = FMath::Max(0.f, StepTime - Q.AskSeconds);
	FQuizEvent& E = Emit(EQuizEventType::Answered);
	E.Choice = InChoice;
	E.bCorrect = bCorrect;
	E.AnswerSeconds = After;
	if (bCorrect)
	{
		E.Points = Config.BasePoints + FMath::RoundToInt(Config.TimeBonus * (1.f - FMath::Clamp(After / Config.AnswerSeconds, 0.f, 1.f))) + Streak * Config.StreakBonus;
		Score += E.Points;
		++Correct;
		++Streak;
		BestStreak = FMath::Max(BestStreak, Streak);
	}
	else
	{
		++Wrong;
		Streak = 0;
	}
	++Answered;
	AnswerSecondsSum += After;
	Step = EQuizStep::Reveal;
	StepTime = 0.f;
	StepDuration = RevealSeconds();
}

FQuizSnapshot FCornerQuizModel::MakeSnapshot() const
{
	FQuizSnapshot S;
	S.Step = Step;
	S.bPaused = bPausedFlag;
	S.StepRemaining = FMath::Max(0.f, StepDuration - StepTime);
	S.StepTime = StepTime;
	S.Index = Index;
	S.Total = Questions.Num();
	if (Questions.IsValidIndex(Index))
	{
		S.Question = Questions[Index];
	}
	S.Choice = Choice;
	S.bCorrect = bCorrect;
	S.Correct = Correct;
	S.Wrong = Wrong;
	S.TimedOut = TimedOut;
	S.Score = Score;
	S.Streak = Streak;
	S.BestStreak = BestStreak;
	S.AverageAnswerSeconds = Answered > 0 ? static_cast<float>(AnswerSecondsSum / Answered) : 0.f;
	return S;
}

// ---------------------------------------------------------------- answers

namespace
{
	void QuizWords(const FString& Text, TArray<FString>& Out)
	{
		FString Clean;
		for (TCHAR C : Text.ToLower())
		{
			Clean.AppendChar(FChar::IsAlnum(C) ? C : TEXT(' '));
		}
		Clean.ParseIntoArray(Out, TEXT(" "), true);
	}

	bool QuizIsStopWord(const FString& W)
	{
		static const TSet<FString> Stop = { TEXT("the"), TEXT("and"), TEXT("with"), TEXT("your"), TEXT("for"), TEXT("from"), TEXT("that"), TEXT("this"),
			TEXT("only"), TEXT("you"), TEXT("its"), TEXT("think"), TEXT("answer"), TEXT("option"), TEXT("letter") };
		return W.Len() < 3 || Stop.Contains(W);
	}

	/** Index 0-2 for a word in one of the three lists, -1 for none, -2 for conflicting words. */
	int32 QuizPickFrom(const TArray<FString>& T, const TArray<TArray<FString>>& Lists, bool bAll)
	{
		static const TSet<FString> Cue = { TEXT("answer"), TEXT("option"), TEXT("letter"), TEXT("number"), TEXT("is"), TEXT("s"), TEXT("its"), TEXT("say"), TEXT("pick"), TEXT("choose") };
		int32 Found = -1;
		for (int32 i = 0; i < T.Num(); ++i)
		{
			if (!bAll && !(i > 0 && Cue.Contains(T[i - 1])))
			{
				continue;
			}
			for (int32 k = 0; k < 3; ++k)
			{
				if (Lists[k].Contains(T[i]))
				{
					if (Found >= 0 && Found != k) return -2;
					Found = k;
				}
			}
		}
		return Found;
	}
}

int32 FCornerQuizModel::ParseAnswer(const FString& Text, const TArray<FString>& Options)
{
	TArray<FString> T;
	QuizWords(Text, T);
	if (T.Num() == 0)
	{
		return -1;
	}
	// Letters as Whisper tends to write them ("B." "Be." "See."), alone or after "answer", "it's" ...
	static const TArray<TArray<FString>> Letters = {
		{ TEXT("a"), TEXT("ay"), TEXT("eh") },
		{ TEXT("b"), TEXT("be"), TEXT("bee") },
		{ TEXT("c"), TEXT("see"), TEXT("sea"), TEXT("si") },
	};
	static const TArray<TArray<FString>> Numbers = {
		{ TEXT("one"), TEXT("1"), TEXT("first") },
		{ TEXT("two"), TEXT("2"), TEXT("second") },
		{ TEXT("three"), TEXT("3"), TEXT("third") },
	};
	const bool bShort = T.Num() <= 2;
	const int32 Letter = QuizPickFrom(T, Letters, bShort);
	if (Letter >= 0)
	{
		return Letter;
	}
	// The words of an option (numbers included: "three" can be the option "Three"): the option
	// with the most matching words, when it is the only one.
	TSet<FString> Heard;
	for (const FString& W : T)
	{
		Heard.Add(W);
	}
	int32 Best = -1, BestScore = 0;
	bool bTie = false;
	for (int32 k = 0; k < Options.Num() && k < 3; ++k)
	{
		TArray<FString> OptionWords;
		QuizWords(Options[k], OptionWords);
		int32 Score = 0;
		for (const FString& W : OptionWords)
		{
			if (!QuizIsStopWord(W) && (Heard.Contains(W) || Heard.Contains(W + TEXT("s")) || (W.EndsWith(TEXT("s")) && Heard.Contains(W.LeftChop(1)))))
			{
				++Score;
			}
		}
		if (Score > BestScore)
		{
			Best = k;
			BestScore = Score;
			bTie = false;
		}
		else if (Score == BestScore && Score > 0)
		{
			bTie = true;
		}
	}
	if (BestScore > 0 && !bTie)
	{
		return Best;
	}
	// Positions: "two", "option three", "the first one".
	const int32 Number = QuizPickFrom(T, Numbers, T.Num() <= 3);
	return Number >= 0 ? Number : -1;
}

bool FCornerQuizModel::LoadQuestions(const FString& PersonaJsonPath, TArray<FQuizQuestion>& Out, FString& OutError)
{
	Out.Reset();
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *PersonaJsonPath))
	{
		OutError = FString::Printf(TEXT("cannot read %s"), *PersonaJsonPath);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("persona file is not valid JSON");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Lines = nullptr;
	if (!Root->TryGetArrayField(TEXT("lines"), Lines))
	{
		OutError = TEXT("persona file has no lines");
		return false;
	}
	TMap<FString, FString> Texts;
	for (const TSharedPtr<FJsonValue>& V : *Lines)
	{
		const TSharedPtr<FJsonObject>* L = nullptr;
		FString Id, Text;
		if (V->TryGetObject(L) && (*L)->TryGetStringField(TEXT("id"), Id) && (*L)->TryGetStringField(TEXT("text"), Text))
		{
			Texts.Add(Id, Text);
		}
	}
	for (const TSharedPtr<FJsonValue>& V : *Lines)
	{
		const TSharedPtr<FJsonObject>* L = nullptr;
		FString Trigger;
		if (!V->TryGetObject(L) || !(*L)->TryGetStringField(TEXT("trigger"), Trigger) || Trigger != TEXT("quiz.question"))
		{
			continue;
		}
		const TSharedPtr<FJsonObject>* Quiz = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Options = nullptr;
		FQuizQuestion Q;
		(*L)->TryGetStringField(TEXT("id"), Q.Id);
		(*L)->TryGetStringField(TEXT("text"), Q.AskText);
		if (!(*L)->TryGetObjectField(TEXT("quiz"), Quiz) || !(*Quiz)->TryGetStringField(TEXT("question"), Q.Question)
			|| !(*Quiz)->TryGetArrayField(TEXT("options"), Options) || !(*Quiz)->TryGetNumberField(TEXT("answer"), Q.Answer)
			|| !(*Quiz)->TryGetStringField(TEXT("explain"), Q.ExplainId))
		{
			OutError = FString::Printf(TEXT("quiz line %s is incomplete"), *Q.Id);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& O : *Options)
		{
			Q.Options.Add(O->AsString());
		}
		if (Q.Options.Num() != 3 || Q.Answer < 0 || Q.Answer > 2 || !Texts.Contains(Q.ExplainId))
		{
			OutError = FString::Printf(TEXT("quiz line %s: needs 3 options, an answer 0-2 and an existing explain line"), *Q.Id);
			return false;
		}
		Q.ExplainText = Texts[Q.ExplainId];
		Out.Add(MoveTemp(Q));
	}
	if (Out.Num() == 0)
	{
		OutError = TEXT("no quiz questions in the persona file");
		return false;
	}
	return true;
}
