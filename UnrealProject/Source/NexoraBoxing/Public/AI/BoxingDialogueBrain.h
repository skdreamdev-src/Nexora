// Copyright Nexora project. The opponent's mind outside the punches: what he says, how he
// feels, and how that shapes his tactics. Engine-independent and deterministic per seed, so
// it is unit-tested with a fake clock (Nexora.Dialogue.*, Nexora.Personality.*).
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Combat/BoxingCombatTypes.h"
#include "Dialogue/DialogueRules.h"
#include "Dialogue/NexoraPersona.h"
#include "Dialogue/OpponentPersonality.h"
#include "Voice/NexoraVoiceSubsystem.h"

enum class EDialogueSource : uint8
{
	Scripted,   // chosen from the persona's line library
	Generated,  // a model reply that passed validation
	Fallback    // scripted, because the model was unavailable, slow or rejected
};

struct NEXORABOXING_API FBoxingDialogueLine
{
	FString Text;
	/** Persona line id (has a recorded take) or empty for generated lines. */
	FString LineId;
	FString Trigger;
	FString Style;
	EDialogueSource Source = EDialogueSource::Scripted;
	/** 0 chatter, 1 fight event, 2 reply to the player, 3 command acknowledgement. */
	int32 Priority = 0;
	/** Estimated length, for pacing. */
	float Seconds = 1.f;
};

struct NEXORABOXING_API FBoxingDialogueOutput
{
	enum class EKind : uint8 { Speak, Generate, Cancel, Command };
	EKind Kind = EKind::Speak;
	FBoxingDialogueLine Line;
	FNexoraReplyRequest Request;
	/** The brain's id for a Generate/Cancel. */
	int32 Token = 0;
	EVoiceCommand Command = EVoiceCommand::None;
};

struct NEXORABOXING_API FBoxingDialogueStats
{
	int32 Utterances = 0;
	int32 Commands = 0;
	int32 ScriptedLines = 0;
	int32 GeneratedAccepted = 0;
	int32 GeneratedRejected = 0;
	int32 ModelFailures = 0;
	int32 ModelTimeouts = 0;
	int32 Fallbacks = 0;
	int32 Barks = 0;
	int32 BarksSuppressed = 0;
	FString LastIntent;
	FString LastRejectReason;
};

/** Bounded tactics from the personality and an optional dialogue action ("press", ...). */
NEXORABOXING_API FOpponentTactics MakeOpponentTactics(const FPersonalityState& State, EOpponentMood Mood, const FString& ActionBias);

class NEXORABOXING_API FBoxingDialogueBrain
{
public:
	struct FConfig
	{
		/** Minimum silence between chatter/event barks. */
		float MinBarkGapSeconds = 6.f;
		/** How long a model reply may take before the scripted fallback is spoken. */
		float ModelBudgetSeconds = 2.6f;
		/** A short filler ("Hm.") if the model has not answered by then. */
		float FillerAfterSeconds = 1.2f;
		float UnclearCooldownSeconds = 6.f;
		float ConfirmWindowSeconds = 8.f;
		float IdleBarkAfterSeconds = 9.f;
		float BreakAdviceAfterSeconds = 4.f;
		float ActionBiasSeconds = 6.f;
		int32 MaxWords = 16;
	};

	/** Allowlist of actions a model reply may request. */
	static const TArray<FString>& AllowedActions();

	void Reset(const FNexoraPersona* InPersona, int32 Seed);
	void SetModelAvailable(bool bAvailable) { bModelAvailable = bAvailable; }
	FConfig& GetConfig() { return Config; }

	void Tick(double Now, const FBoxingCombatSnapshot& Snapshot);
	void OnCombatEvent(const FBoxingCombatEvent& Event, const FBoxingCombatSnapshot& Snapshot);
	void OnUtterance(const FString& Text, float Confidence, bool bTyped, const FBoxingCombatSnapshot& Snapshot);
	/** Answer to a Generate output (bOk=false: model failed, timed out or is unavailable). */
	void OnReply(int32 Token, bool bOk, const FString& Text, const FString& Action);
	/** The speaker started a line of this length (paces barks around actual speech). */
	void NoteSpeaking(double Now, float Seconds);

	void ConsumeOutputs(TArray<FBoxingDialogueOutput>& Out) { Out.Append(Outputs); Outputs.Reset(); }

	const FOpponentPersonality& GetPersonality() const { return Personality; }
	FOpponentTactics GetTactics() const;
	const FBoxingDialogueStats& GetStats() const { return Stats; }
	bool IsAwaitingConfirmation() const { return ConfirmDeadline > Now; }
	bool IsAwaitingModel() const { return Pending.Token != 0; }

	/** Fight situation for the model prompt (Voice_Link_Protocol.md "context"). */
	TSharedRef<FJsonObject> BuildContext(const FBoxingCombatSnapshot& Snapshot) const;
	/** Conditions for scripted lines ("player_leading", ...). */
	TSet<FString> Conditions(const FBoxingCombatSnapshot& Snapshot) const;

private:
	bool SpeakScripted(const FString& Trigger, int32 Priority, EDialogueSource Source = EDialogueSource::Scripted, const FString& StyleOverride = FString());
	void Speak(FBoxingDialogueLine&& Line);
	bool Bark(const FString& Trigger, float Chance, float CooldownSeconds, int32 Priority = 0);
	void Fallback();
	void RememberEvent(const FString& Text);
	FString StyleForMood() const;
	bool CommandApplies(EVoiceCommand Command, const FBoxingCombatSnapshot& S) const;

	FConfig Config;
	const FNexoraPersona* Persona = nullptr;
	FDialogueLineSelector Selector;
	FOpponentPersonality Personality;
	FRandomStream Random;
	TArray<FBoxingDialogueOutput> Outputs;
	FBoxingDialogueStats Stats;
	FBoxingCombatSnapshot LastSnapshot;
	bool bModelAvailable = false;

	double Now = 0.0;
	bool bClockStarted = false;
	double SpeakingUntil = -1.0;
	double LastBarkTime = -100.0;
	double LastUnclearTime = -100.0;
	double LastPlayerActivity = 0.0;
	int32 IdleBarks = 0;
	double ConfirmDeadline = -1.0;
	double BreakStartTime = -1.0;
	bool bBreakAdviceGiven = false;
	int32 RoundHitsTaken = 0;
	TMap<FString, double> TriggerTimes;
	TArray<double> BlockedPunchTimes;
	TArray<FString> RecentEvents;
	TArray<FString> RecentTexts;

	struct FPendingReply
	{
		int32 Token = 0;
		FDialogueClassification Classification;
		double Started = 0.0;
		double Deadline = 0.0;
		bool bFillerSaid = false;
	} Pending;
	int32 NextToken = 0;

	FString ActionBias;
	double ActionBiasUntil = -1.0;
};
