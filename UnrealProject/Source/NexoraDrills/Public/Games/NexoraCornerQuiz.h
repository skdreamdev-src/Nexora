// Copyright Nexora project. "Corner Quiz": the answer board and the game mode (Tobi hosts).
#pragma once

#include "CoreMinimal.h"
#include "Dialogue/NexoraPersona.h"
#include "Drills/NexoraDrillFramework.h"
#include "GameFramework/Actor.h"
#include "Games/CornerQuizModel.h"
#include "NexoraCornerQuiz.generated.h"

class UStaticMeshComponent;
class USoundBase;

/** A stand with three answer lamps, A B C, coloured like the moves that answer them. */
UCLASS()
class NEXORADRILLS_API AQuizBoard : public AActor
{
	GENERATED_BODY()

public:
	AQuizBoard();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	void ShowState(const FQuizSnapshot& S) { Shown = S; }
	static FLinearColor OptionColor(int32 Option);

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Stand;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Lamps;
	FQuizSnapshot Shown;
	float Clock = 0.f;
};

/**
 * "Corner Quiz" (dialogue challenge). Tobi stands in front and reads each question; answers come
 * by voice (the voice service), typing (T), number keys or moves. Smoke test: four questions
 * answered by a typed letter, a move, a wrong number key and the words of the right option.
 */
UCLASS()
class NEXORADRILLS_API ANexoraCornerQuizGameMode : public ANexoraDrillGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraCornerQuizGameMode();
	virtual void FillHud(FNexoraDrillHud& Out) const override;

protected:
	virtual void SetupScene() override;
	virtual void BeginSession() override;
	virtual void OnMove(ENexoraMove Move) override;
	virtual void OnOption(int32 Index) override { AnswerWith(Index, TEXT("key")); }
	virtual void OnText(const FString& Line, bool bTyped) override;
	virtual void TickSession(float DeltaSeconds) override;
	virtual EDrillPhase GetPhase() const override;
	virtual float GetPhaseRemaining() const override { return Model.MakeSnapshot().StepRemaining; }
	virtual void SetSessionPaused(bool bPaused) override { Model.SetPaused(bPaused); }
	virtual void GetResults(TArray<FText>& OutLines) const override;
	virtual void PlaceCharacter(AActor* Character) override { PlaceCharacterAt(Character, 205.f, 32.f); }
	virtual void SmokeStep(float DeltaSeconds) override;
	virtual bool SmokeWantsShot() const override;
	virtual FString SmokeVerdict() const override;
	virtual FString SmokeSummary() const override;

private:
	void AnswerWith(int32 Choice, const TCHAR* How);
	void Say(const FString& LineId);
	FString PickLine(const TArray<FString>& Ids, int32& Last);
	float TakeSeconds(const FString& LineId, float Fallback) const;

	FCornerQuizModel Model;
	FNexoraPersona Persona;
	TArray<FQuizQuestion> Pool;
	FString LoadError;
	UPROPERTY(Transient) TObjectPtr<AQuizBoard> Board;
	UPROPERTY(Transient) TMap<FString, TObjectPtr<USoundBase>> Voice;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundRight;
	UPROPERTY(Transient) TObjectPtr<USoundBase> SoundWrong;
	TArray<FString> IntroIds, RightIds, WrongIds, TimeoutIds;
	FString OutroHigh, OutroMid, OutroLow;
	int32 LastRight = -1, LastWrong = -1, LastTimeout = -1;
	TArray<FString> SpeechQueue;
	double SpeechEnd = -1.0;
	FString SpokenText;
	int32 LinesSpoken = 0;
	int32 SoundsMissing = 0;
	FString LastHeardHow;
	int32 SmokeDoneIndex = -1;
};
