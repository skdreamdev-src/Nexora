// Copyright Nexora project. "Corner Quiz" (AI dialogue and knowledge challenge): Tobi asks eight
// questions about boxing, training safety and the game; the player answers A, B or C by voice,
// by typing, or with a move (left punch A, guard B, right punch C). Questions live in Tobi's
// persona file (lines with trigger "quiz.question" and a "quiz" object), so his recorded voice,
// the on-screen text and the answers come from one place. Engine-independent rules plus a loader
// (Nexora.Games.Quiz.*).
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillTypes.h"
#include "Math/RandomStream.h"

struct NEXORADRILLS_API FQuizQuestion
{
	/** The persona line that asks it (and its recorded take). */
	FString Id;
	FString Question;
	TArray<FString> Options;
	int32 Answer = 0;
	/** Spoken text of the question line. */
	FString AskText;
	/** The line Tobi says after the answer. */
	FString ExplainId;
	FString ExplainText;
	/** Durations of the recorded lines (the game fills them from the voice takes). */
	float AskSeconds = 6.f;
	float ExplainSeconds = 3.f;
};

enum class EQuizStep : uint8 { Ready, Countdown, Intro, Asking, Reveal, Done };
enum class EQuizEventType : uint8 { Go, Ask, Answered, TimedOut, Finished };

struct NEXORADRILLS_API FQuizEvent
{
	EQuizEventType Type = EQuizEventType::Ask;
	int32 Index = 0;
	int32 Choice = -1;
	bool bCorrect = false;
	int32 Points = 0;
	/** Seconds from the end of the question to the answer (0 if answered while it was read). */
	float AnswerSeconds = 0.f;
};

struct NEXORADRILLS_API FQuizConfig
{
	float CountdownSeconds = 2.f;
	int32 Questions = 8;
	/** Tobi's introduction (the game sets it to the intro line's length). */
	float IntroSeconds = 8.f;
	/** Answer time after the question has been read out. */
	float AnswerSeconds = 15.f;
	/** "Correct." / "Not quite." before the explanation. */
	float ReactSeconds = 1.4f;
	float RevealPadSeconds = 0.8f;
	int32 BasePoints = 100;
	int32 TimeBonus = 50;
	int32 StreakBonus = 20;
};

struct NEXORADRILLS_API FQuizSnapshot
{
	EQuizStep Step = EQuizStep::Ready;
	bool bPaused = false;
	float StepRemaining = 0.f;
	float StepTime = 0.f;
	int32 Index = 0;
	int32 Total = 0;
	FQuizQuestion Question;
	/** The answer given in this round (-1: none / timed out). */
	int32 Choice = -1;
	bool bCorrect = false;
	int32 Correct = 0;
	int32 Wrong = 0;
	int32 TimedOut = 0;
	int32 Score = 0;
	int32 Streak = 0;
	int32 BestStreak = 0;
	float AverageAnswerSeconds = 0.f;
};

class NEXORADRILLS_API FCornerQuizModel
{
public:
	FCornerQuizModel() = default;

	/** Picks Config.Questions questions from Pool (in a random order for this seed). */
	void Reset(const FQuizConfig& InConfig, const TArray<FQuizQuestion>& Pool, int32 Seed);
	void Start();
	void Tick(float DeltaSeconds);
	/** 0 = A, 1 = B, 2 = C. Accepted while a question is asked. */
	void Answer(int32 Choice);
	void SetPaused(bool bPaused) { bPausedFlag = bPaused && Step != EQuizStep::Done; }
	void Finish();

	FQuizSnapshot MakeSnapshot() const;
	void ConsumeEvents(TArray<FQuizEvent>& Out) { Out.Append(Events); Events.Reset(); }
	const FQuizConfig& GetConfig() const { return Config; }

	/**
	 * What a spoken or typed answer means: 0/1/2 for A/B/C, -1 if it is not clear. Short answers
	 * are read as letters or numbers ("B", "be", "option two"); longer ones by the words of an
	 * option ("the canvas"), when exactly one option matches best.
	 */
	static int32 ParseAnswer(const FString& Text, const TArray<FString>& Options);
	/** Reads the quiz questions from a persona file's lines. */
	static bool LoadQuestions(const FString& PersonaJsonPath, TArray<FQuizQuestion>& Out, FString& OutError);

private:
	void Ask(int32 Index);
	FQuizEvent& Emit(EQuizEventType Type);
	float RevealSeconds() const;

	FQuizConfig Config;
	FRandomStream Random;
	TArray<FQuizQuestion> Questions;
	TArray<FQuizEvent> Events;
	EQuizStep Step = EQuizStep::Ready;
	bool bPausedFlag = false;
	float StepTime = 0.f;
	float StepDuration = 0.f;
	int32 Index = 0;
	int32 Choice = -1;
	bool bCorrect = false;
	int32 Correct = 0, Wrong = 0, TimedOut = 0, Score = 0, Streak = 0, BestStreak = 0;
	double AnswerSecondsSum = 0.0;
	int32 Answered = 0;
};
