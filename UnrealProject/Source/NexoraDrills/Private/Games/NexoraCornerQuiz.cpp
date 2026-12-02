// Copyright Nexora project.
#include "Games/NexoraCornerQuiz.h"

#include "Characters/NexoraTalker.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/PlatformTime.h"
#include "NexoraLog.h"
#include "NexoraTime.h"
#include "Settings/NexoraUserSettings.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "Visual/NexoraShapeKit.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

using namespace NexoraShapes;

namespace
{
	const TCHAR* QuizPersonaId = TEXT("Opponent01");
	const FVector QuizBoardPos(235.f, 125.f, 0.f);
	const TCHAR* QuizLetter[3] = { TEXT("A"), TEXT("B"), TEXT("C") };
}

// ---------------------------------------------------------------- board

FLinearColor AQuizBoard::OptionColor(int32 Option)
{
	// The colours of the moves that answer: left punch, guard, right punch.
	return Option == 0 ? FLinearColor(0.2f, 0.85f, 1.f) : Option == 1 ? FLinearColor(1.f, 0.2f, 0.15f) : FLinearColor(1.f, 0.6f, 0.1f);
}

AQuizBoard::AQuizBoard()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	auto Part = [this](const TCHAR* Name, EShape Shape)
	{
		UStaticMeshComponent* P = CreatePart(this, Root, Name, Shape);
		Stand.Add(P);
		return P;
	};
	PlaceRod(Part(TEXT("Post"), EShape::Cylinder), QuizBoardPos, QuizBoardPos + FVector(0.f, 0.f, 128.f), 7.f);
	PlaceBox(Part(TEXT("Foot"), EShape::Cube), QuizBoardPos + FVector(0.f, 0.f, 2.f), FVector(50.f, 50.f, 4.f));
	PlaceBox(Part(TEXT("Panel"), EShape::Cube), QuizBoardPos + FVector(-2.f, 0.f, 150.f), FVector(6.f, 34.f, 92.f));
	for (int32 i = 0; i < 3; ++i)
	{
		UStaticMeshComponent* L = CreatePart(this, Root, *FString::Printf(TEXT("Lamp%d"), i), EShape::Cylinder, false);
		L->SetRelativeTransform(FTransform(FRotator(90.f, 0.f, 0.f), QuizBoardPos + FVector(-5.5f, 0.f, 180.f - 29.f * i), FVector(0.2f, 0.2f, 0.02f)));
		Lamps.Add(L);
	}
}

void AQuizBoard::BeginPlay()
{
	Super::BeginPlay();
	for (UStaticMeshComponent* P : Stand)
	{
		ApplySurface(P, FLinearColor(0.07f, 0.075f, 0.08f), 0.35f, 0.9f);
	}
}

void AQuizBoard::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (int32 i = 0; i < 3; ++i)
	{
		FLinearColor E = OptionColor(i) * 40.f;
		if (Shown.Step == EQuizStep::Asking)
		{
			E = OptionColor(i) * (220.f + 120.f * FMath::Sin(Clock * 4.f + i));
		}
		else if (Shown.Step == EQuizStep::Reveal)
		{
			if (i == Shown.Question.Answer) E = FLinearColor(0.2f, 1.f, 0.35f) * 900.f;
			else if (i == Shown.Choice) E = FLinearColor(1.f, 0.08f, 0.05f) * (FMath::Fmod(Clock, 0.4f) < 0.2f ? 700.f : 150.f);
			else E = FLinearColor::Black;
		}
		ApplySurface(Lamps[i], FLinearColor(0.03f, 0.035f, 0.04f), 0.3f, 0.f, E);
	}
}

// ---------------------------------------------------------------- game mode

ANexoraCornerQuizGameMode::ANexoraCornerQuizGameMode()
{
	ActivityId = TEXT("CornerQuiz");
	Title = LOCTEXT("QuizTitle", "Corner Quiz");
	bChat = true;
	bVoiceInput = true;
}

float ANexoraCornerQuizGameMode::TakeSeconds(const FString& LineId, float Fallback) const
{
	const FNexoraVoiceTake* T = Persona.FindTake(LineId);
	return T && T->DurationMs > 0 ? T->DurationMs / 1000.f : Fallback;
}

void ANexoraCornerQuizGameMode::SetupScene()
{
	SoundRight = LoadGameSound(TEXT("Sfx/SFX_QuizRight"));
	SoundWrong = LoadGameSound(TEXT("Sfx/SFX_QuizWrong"));
	FString Error;
	if (!FNexoraPersona::Load(QuizPersonaId, Persona, Error))
	{
		LoadError = Error;
	}
	if (!FCornerQuizModel::LoadQuestions(FPaths::Combine(FNexoraPersona::PersonaDirectory(), FString(QuizPersonaId) + TEXT(".json")), Pool, Error))
	{
		LoadError = Error;
	}
	for (FQuizQuestion& Q : Pool)
	{
		Q.AskSeconds = TakeSeconds(Q.Id, 2.f + Q.AskText.Len() / 15.f);
		Q.ExplainSeconds = TakeSeconds(Q.ExplainId, 1.f + Q.ExplainText.Len() / 15.f);
	}
	for (const FNexoraPersonaLine& L : Persona.Lines)
	{
		if (L.Trigger == TEXT("quiz.intro")) IntroIds.Add(L.Id);
		else if (L.Trigger == TEXT("quiz.right")) RightIds.Add(L.Id);
		else if (L.Trigger == TEXT("quiz.wrong")) WrongIds.Add(L.Id);
		else if (L.Trigger == TEXT("quiz.timeout")) TimeoutIds.Add(L.Id);
		else if (L.Trigger == TEXT("quiz.outro.high")) OutroHigh = L.Id;
		else if (L.Trigger == TEXT("quiz.outro.mid")) OutroMid = L.Id;
		else if (L.Trigger == TEXT("quiz.outro.low")) OutroLow = L.Id;
	}
	// The recorded takes, as imported by Scripts/import_audio.ps1.
	for (const FNexoraPersonaLine& L : Persona.Lines)
	{
		if (!L.Id.StartsWith(TEXT("quiz_")))
		{
			continue;
		}
		const FString Name = FString::Printf(TEXT("VO_%s_%s"), QuizPersonaId, *L.Id);
		USoundWave* Wave = LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Nexora/Audio/Voice/%s/%s.%s"), QuizPersonaId, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Wave) Voice.Add(L.Id, Wave); else ++SoundsMissing;
	}
	UE_LOG(LogNexora, Log, TEXT("Corner Quiz: %d questions, %d recorded quiz lines (%d missing)%s%s"), Pool.Num(), Voice.Num(), SoundsMissing,
		LoadError.IsEmpty() ? TEXT("") : TEXT(", error: "), *LoadError);
	Board = SpawnProp<AQuizBoard>();
}

void ANexoraCornerQuizGameMode::BeginSession()
{
	FQuizConfig C;
	C.IntroSeconds = IntroIds.Num() ? TakeSeconds(IntroIds[0], 6.f) + 0.4f : 1.f;
	C.ReactSeconds = 1.5f;
	if (bSmoke)
	{
		C.CountdownSeconds = 1.f;
		C.Questions = 4;
		Model.Reset(C, Pool, 5150);
	}
	else
	{
		C.AnswerSeconds /= DifficultyFactor();
		Model.Reset(C, Pool, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	}
	Model.Start();
	SpeechQueue.Reset();
	SpeechEnd = -1.0;
	SpokenText.Reset();
	SmokeDoneIndex = -1;
}

EDrillPhase ANexoraCornerQuizGameMode::GetPhase() const
{
	switch (Model.MakeSnapshot().Step)
	{
	case EQuizStep::Countdown: return EDrillPhase::Countdown;
	case EQuizStep::Intro:
	case EQuizStep::Asking:
	case EQuizStep::Reveal: return EDrillPhase::Running;
	case EQuizStep::Done: return EDrillPhase::Finished;
	default: return EDrillPhase::Ready;
	}
}

FString ANexoraCornerQuizGameMode::PickLine(const TArray<FString>& Ids, int32& Last)
{
	if (Ids.Num() == 0)
	{
		return FString();
	}
	int32 I = FMath::RandRange(0, Ids.Num() - 1);
	if (Ids.Num() > 1 && I == Last)
	{
		I = (I + 1) % Ids.Num();
	}
	Last = I;
	return Ids[I];
}

void ANexoraCornerQuizGameMode::Say(const FString& LineId)
{
	const FNexoraPersonaLine* Line = Persona.FindLine(LineId);
	if (!Line)
	{
		return;
	}
	const FNexoraVoiceTake* Take = Persona.FindTake(LineId);
	const float Seconds = TakeSeconds(LineId, 1.f + Line->Text.Len() / 15.f);
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	TObjectPtr<USoundBase>* Sound = Voice.Find(LineId);
	USoundBase* Play = Sound && (!S || S->bOpponentVoice) ? Sound->Get() : nullptr;
	if (INexoraTalker* Talker = Cast<INexoraTalker>(FindCharacter()))
	{
		Talker->TalkerSpeak(Play, Take ? Take->Envelope : TArray<uint8>(), Persona.EnvelopeFps, Seconds);
	}
	SpokenText = Line->Text;
	SpeechEnd = NexoraTime::Now() + Seconds + 0.25;
	++LinesSpoken;
	if (NexoraTime::CueLogEnabled())
	{
		UE_LOG(LogNexora, Display, TEXT("NEXORA_CUE frame=%llu voice=%s seconds=%.2f"), static_cast<unsigned long long>(GFrameCounter), *LineId, Seconds);
	}
}

void ANexoraCornerQuizGameMode::AnswerWith(int32 Choice, const TCHAR* How)
{
	if (Model.MakeSnapshot().Step == EQuizStep::Asking)
	{
		LastHeardHow = How;
		Model.Answer(Choice);
	}
}

void ANexoraCornerQuizGameMode::OnMove(ENexoraMove Move)
{
	switch (Move)
	{
	case ENexoraMove::PunchLeft: AnswerWith(0, TEXT("move")); break;
	case ENexoraMove::Guard: AnswerWith(1, TEXT("move")); break;
	case ENexoraMove::PunchRight: AnswerWith(2, TEXT("move")); break;
	default: break;
	}
}

void ANexoraCornerQuizGameMode::OnText(const FString& Line, bool bTyped)
{
	const FQuizSnapshot S = Model.MakeSnapshot();
	if (S.Step != EQuizStep::Asking)
	{
		return;
	}
	const int32 Choice = FCornerQuizModel::ParseAnswer(Line, S.Question.Options);
	if (Choice < 0)
	{
		Feedback(FString::Printf(TEXT("\"%s\" - say A, B or C"), *Line.Left(40)), FLinearColor(1.f, 0.6f, 0.15f));
		return;
	}
	AnswerWith(Choice, bTyped ? TEXT("typed") : TEXT("voice"));
}

void ANexoraCornerQuizGameMode::TickSession(float DeltaSeconds)
{
	Model.Tick(DeltaSeconds);
	TArray<FQuizEvent> Events;
	Model.ConsumeEvents(Events);
	const FQuizSnapshot S = Model.MakeSnapshot();
	for (const FQuizEvent& E : Events)
	{
		switch (E.Type)
		{
		case EQuizEventType::Go:
			PlayCue(SoundBellStart, 0.7f);
			if (IntroIds.Num()) SpeechQueue.Add(IntroIds[0]);
			break;
		case EQuizEventType::Ask:
			SpeechQueue.Reset();
			SpeechQueue.Add(S.Question.Id);
			break;
		case EQuizEventType::Answered:
			PlayCue(E.bCorrect ? (SoundRight ? SoundRight.Get() : SoundSelect.Get()) : (SoundWrong ? SoundWrong.Get() : SoundBack.Get()));
			Feedback(E.bCorrect ? FString::Printf(TEXT("CORRECT  +%d"), E.Points) : FString::Printf(TEXT("NOT QUITE - it was %s"), QuizLetter[S.Question.Answer]),
				E.bCorrect ? FLinearColor(0.3f, 1.f, 0.45f) : FLinearColor(1.f, 0.3f, 0.25f));
			SpeechQueue.Reset();
			SpeechQueue.Add(E.bCorrect ? PickLine(RightIds, LastRight) : PickLine(WrongIds, LastWrong));
			SpeechQueue.Add(S.Question.ExplainId);
			UE_LOG(LogNexora, Log, TEXT("Corner Quiz: question %d answered %s by %s (%s)"), E.Index + 1, QuizLetter[FMath::Clamp(E.Choice, 0, 2)], *LastHeardHow,
				E.bCorrect ? TEXT("correct") : TEXT("wrong"));
			break;
		case EQuizEventType::TimedOut:
			PlayCue(SoundBack);
			Feedback(FString::Printf(TEXT("TIME - it was %s"), QuizLetter[S.Question.Answer]), FLinearColor(1.f, 0.55f, 0.1f));
			SpeechQueue.Reset();
			SpeechQueue.Add(PickLine(TimeoutIds, LastTimeout));
			SpeechQueue.Add(S.Question.ExplainId);
			break;
		case EQuizEventType::Finished:
		{
			PlayCue(SoundBellEnd, 0.8f);
			const float Ratio = S.Total > 0 ? static_cast<float>(S.Correct) / S.Total : 0.f;
			SpeechQueue.Reset();
			SpeechQueue.Add(Ratio >= 0.75f ? OutroHigh : Ratio >= 0.5f ? OutroMid : OutroLow);
			break;
		}
		default:
			break;
		}
	}
	// Tobi speaks the queued lines one after another; a new question cuts in.
	const bool bCut = Events.ContainsByPredicate([](const FQuizEvent& E) { return E.Type == EQuizEventType::Ask || E.Type == EQuizEventType::Answered || E.Type == EQuizEventType::TimedOut; });
	if (SpeechQueue.Num() && (bCut || NexoraTime::Now() >= SpeechEnd))
	{
		const FString Id = SpeechQueue[0];
		SpeechQueue.RemoveAt(0);
		Say(Id);
	}
	if (NexoraTime::Now() > SpeechEnd)
	{
		SpokenText.Reset();
	}
	if (Board)
	{
		Board->ShowState(S);
	}
}

void ANexoraCornerQuizGameMode::FillHud(FNexoraDrillHud& Out) const
{
	const FQuizSnapshot S = Model.MakeSnapshot();
	Out.Title = TEXT("CORNER QUIZ");
	Out.Status = FString::Printf(TEXT("Question %d/%d     correct %d     %d pts"), FMath::Min(S.Index + 1, FMath::Max(S.Total, 1)), S.Total, S.Correct, S.Score);
	Out.Instructions = TEXT("Tobi asks, you answer A, B or C: say it, type it (T), press 1 2 3, or punch left / guard / punch right.");
	if (S.Step == EQuizStep::Asking || S.Step == EQuizStep::Reveal)
	{
		Out.Panel.Add(S.Question.Question);
		Out.PanelColors.Add(FLinearColor::White);
		for (int32 i = 0; i < S.Question.Options.Num() && i < 3; ++i)
		{
			FLinearColor C = AQuizBoard::OptionColor(i);
			if (S.Step == EQuizStep::Reveal)
			{
				C = i == S.Question.Answer ? FLinearColor(0.3f, 1.f, 0.45f) : i == S.Choice ? FLinearColor(1.f, 0.3f, 0.25f) : FLinearColor(0.5f, 0.52f, 0.55f);
			}
			Out.Panel.Add(FString::Printf(TEXT("%s    %s"), QuizLetter[i], *S.Question.Options[i]));
			Out.PanelColors.Add(C);
		}
	}
	if (S.Step == EQuizStep::Asking)
	{
		const float Answer = Model.GetConfig().AnswerSeconds;
		const float Left = FMath::Min(S.StepRemaining, Answer);
		Out.Call = TEXT("A, B OR C?");
		Out.CallBar = Left / FMath::Max(Answer, 0.01f);
	}
	if (!SpokenText.IsEmpty())
	{
		Out.Speaker = TEXT("TOBI");
		Out.Subtitle = SpokenText;
	}
	Out.Footer = TEXT("Answer: say A, B or C   |   T to type   |   1 2 3   |   left punch A, guard B, right punch C");
	Out.Hints = TEXT("Esc pause");
	if (!LoadError.IsEmpty())
	{
		Out.Call = TEXT("QUIZ DATA MISSING");
		Out.Footer = LoadError;
	}
}

void ANexoraCornerQuizGameMode::GetResults(TArray<FText>& OutLines) const
{
	const FQuizSnapshot S = Model.MakeSnapshot();
	OutLines = {
		FText::Format(LOCTEXT("QScore", "Score   {0}"), S.Score),
		FText::Format(LOCTEXT("QRight", "Correct answers   {0} of {1}   best streak {2}"), S.Correct, S.Total, S.BestStreak),
		FText::Format(LOCTEXT("QTime", "Wrong {0}   out of time {1}   average answer {2} s after the question"), S.Wrong, S.TimedOut,
			FText::AsNumber(FMath::RoundToFloat(S.AverageAnswerSeconds * 10.f) / 10.f)),
	};
}

void ANexoraCornerQuizGameMode::SmokeStep(float DeltaSeconds)
{
	const FQuizSnapshot S = Model.MakeSnapshot();
	if (S.Step != EQuizStep::Asking || SmokeDoneIndex == S.Index || S.StepTime < S.Question.AskSeconds + 0.5f)
	{
		return;
	}
	SmokeDoneIndex = S.Index;
	const int32 Correct = S.Question.Answer;
	// A scripted player, a different way for each question: a typed sentence with the letter, a
	// move, a wrong number key on purpose, and the spoken words of the right option.
	switch (S.Index)
	{
	case 0: Text(FString::Printf(TEXT("I think it's %s"), QuizLetter[Correct]), true); break;
	case 1: Move(Correct == 0 ? ENexoraMove::PunchLeft : Correct == 1 ? ENexoraMove::Guard : ENexoraMove::PunchRight); GuardReleased(); break;
	case 2: Option((Correct + 1) % 3); break;
	default: Text(S.Question.Options[Correct], false); break;
	}
}

bool ANexoraCornerQuizGameMode::SmokeWantsShot() const
{
	const FQuizSnapshot S = Model.MakeSnapshot();
	return S.Step == EQuizStep::Asking && S.Index == 1 && S.StepTime > 1.5f && !SpokenText.IsEmpty();
}

FString ANexoraCornerQuizGameMode::SmokeVerdict() const
{
	const FQuizSnapshot S = Model.MakeSnapshot();
	if (!LoadError.IsEmpty()) return LoadError;
	if (Pool.Num() < 16) return FString::Printf(TEXT("only %d questions in the persona file"), Pool.Num());
	if (SoundsMissing > 0) return FString::Printf(TEXT("%d recorded quiz lines missing (run Scripts/import_audio.ps1)"), SoundsMissing);
	if (S.Correct != 3 || S.Wrong != 1 || S.TimedOut != 0) return FString::Printf(TEXT("%d correct, %d wrong, %d timed out: expected 3, 1, 0"), S.Correct, S.Wrong, S.TimedOut);
	if (LinesSpoken < 13) return FString::Printf(TEXT("Tobi spoke %d lines, expected the intro, 4 questions, 4 reactions and 4 explanations"), LinesSpoken);
	return FString();
}

FString ANexoraCornerQuizGameMode::SmokeSummary() const
{
	const FQuizSnapshot S = Model.MakeSnapshot();
	return FString::Printf(TEXT("questions=%d pool=%d correct=%d wrong=%d timed_out=%d lines_spoken=%d recorded=%d missing=%d score=%d"),
		S.Total, Pool.Num(), S.Correct, S.Wrong, S.TimedOut, LinesSpoken, Voice.Num(), SoundsMissing, S.Score);
}

#undef LOCTEXT_NAMESPACE
