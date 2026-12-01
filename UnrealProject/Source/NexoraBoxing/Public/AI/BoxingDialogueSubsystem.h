// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/BoxingDialogueBrain.h"
#include "Dialogue/NexoraPersona.h"
#include "BoxingDialogueSubsystem.generated.h"

class ANexoraOpponentBoxer;
class UBoxingCombatSubsystem;
class UNexoraVoiceSubsystem;
class USoundBase;
class USoundWave;

/** A caption on screen. */
struct NEXORABOXING_API FNexoraSubtitle
{
	FString Speaker;
	FString Text;
	bool bPlayer = false;
	double Start = 0.0;
	double End = 0.0;
};

struct NEXORABOXING_API FBoxingDialogueAudioStats
{
	int32 RecordedTakesPlayed = 0;
	int32 SynthesizedPlayed = 0;
	int32 SubtitleOnly = 0;
	int32 GeneratedSpoken = 0;
	int32 CommandsApplied = 0;
	FString LastLine;
	FString LastSource;
};

/**
 * The opponent's voice and temperament in the boxing world (Phases G and H).
 *
 * Feeds FBoxingDialogueBrain with combat events and what the player says (microphone via
 * UNexoraVoiceSubsystem, or typed), then carries out its decisions: speaks lines (recorded
 * take, synthesized speech, or subtitles only), sends model requests, applies allowlisted
 * voice commands (pause, resume, start, end session) and pushes the personality's bounded
 * tactics into the combat model. Nothing here can stall the fight: every request has a
 * budget and a scripted fallback.
 */
UCLASS()
class NEXORABOXING_API UBoxingDialogueSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return true; }

	/** Captions currently on screen (opponent lines and what the player said). */
	TArray<FNexoraSubtitle> GetSubtitles() const;
	const FBoxingDialogueBrain& GetBrain() const { return Brain; }
	const FBoxingDialogueAudioStats& GetAudioStats() const { return AudioStats; }
	const FNexoraPersona& GetPersona() const { return Persona; }
	bool HasPersona() const { return bPersonaLoaded; }

	/** Typed chat and tests: as if the player said it. */
	void SubmitTypedLine(const FString& Text);

	/** Forces synthesized speech for every line, also those with a recorded take (smoke test of TTS). */
	bool bPreferSynthesis = false;

private:
	UFUNCTION()
	void HandleCombatEvent(const FBoxingCombatEvent& Event);
	void HandleUtterance(const struct FNexoraUtterance& Utterance);
	void HandleReply(int32 Id, bool bOk, const FString& TextOrReason, const FString& Action);
	void HandleSpeech(const struct FNexoraSpeechChunk& Chunk);

	void ProcessOutputs();
	void SpeakLine(const FBoxingDialogueLine& Line);
	void PlayOnOpponent(const FBoxingDialogueLine& Line, USoundBase* Sound, const TArray<uint8>& Envelope, int32 Fps, float Seconds);
	void AddSubtitle(const FString& Speaker, const FString& Text, bool bPlayer, float Seconds);
	void LoadVoiceTakes();
	ANexoraOpponentBoxer* FindOpponent() const;
	double Now() const;

	FNexoraPersona Persona;
	bool bPersonaLoaded = false;
	/** Only active in a boxing session; other games (the quiz, the drills) handle talk themselves. */
	bool bActive = true;
	FBoxingDialogueBrain Brain;
	FBoxingDialogueAudioStats AudioStats;

	TWeakObjectPtr<UBoxingCombatSubsystem> Combat;
	TWeakObjectPtr<UNexoraVoiceSubsystem> Voice;
	mutable TWeakObjectPtr<ANexoraOpponentBoxer> Opponent;
	FDelegateHandle UtteranceHandle, ReplyHandle, SpeechHandle, TypedHandle;

	UPROPERTY(Transient) TMap<FString, TObjectPtr<USoundWave>> Takes;
	/** Keeps synthesized waves alive while they play. */
	UPROPERTY(Transient) TObjectPtr<USoundWave> CurrentSynth;

	/** Voice request id -> brain token. */
	TMap<int32, int32> ReplyTokens;
	/** Voice speech request id -> the line waiting for its audio. */
	struct FWaitingLine { FBoxingDialogueLine Line; double Asked = 0.0; };
	TMap<int32, FWaitingLine> WaitingSpeech;
	/** The synthesized line now playing, which may still receive sentences. */
	int32 StreamingId = 0;
	double StreamingEnds = 0.0;

	TArray<FNexoraSubtitle> Subtitles;
	int32 CurrentPriority = -1;
	double CurrentEnds = -1.0;
};
