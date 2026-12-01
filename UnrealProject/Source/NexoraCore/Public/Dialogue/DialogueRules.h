// Copyright Nexora project. Engine-independent dialogue rules: deterministic and unit-tested.
//
//  - ClassifyUtterance: what the player meant (command, taunt, question, ...). Commands
//    need explicit phrasing; most speech is not a command.
//  - ValidateGeneratedLine: the gate every model-generated line passes before it is
//    spoken (length, wording, persona taboo, repetition, action allowlist).
//  - FDialogueLineSelector: picks scripted lines by trigger, mood and condition, avoiding
//    repeats.
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Dialogue/NexoraPersona.h"

enum class EDialogueIntent : uint8
{
	Unclear,      // low recognition confidence or no words
	Command,
	Confirm,      // "yes" (only meaningful while a command awaits confirmation)
	Deny,         // "no"
	Greeting,
	Taunt,
	Boast,        // the player bragging about his own move
	Praise,       // the player complimenting the opponent
	Respect,      // thanks, apology, good fight
	Question,
	Abuse,        // profanity or insults aimed at the person
	Conversation
};

enum class EVoiceCommand : uint8
{
	None,
	Pause,
	Resume,
	Start,
	EndSession    // needs confirmation
};

enum class EQuestionTopic : uint8
{
	None,
	Name,
	Nickname,
	Advice
};

struct NEXORACORE_API FDialogueClassification
{
	EDialogueIntent Intent = EDialogueIntent::Unclear;
	EVoiceCommand Command = EVoiceCommand::None;
	EQuestionTopic Topic = EQuestionTopic::None;
	/** Lower-case words with punctuation removed. */
	FString Normalized;
};

namespace NexoraDialogue
{
	/** Minimum speech-recognition confidence for an utterance to be acted on. */
	constexpr float MinRecognitionConfidence = 0.45f;

	NEXORACORE_API FString Normalize(const FString& Text);

	/**
	 * Classifies an utterance. bAllowCommands=false skips command matching (used when a
	 * command phrase makes no sense in the current state, e.g. "let's go" mid-round).
	 */
	NEXORACORE_API FDialogueClassification ClassifyUtterance(const FString& Text, float Confidence, bool bAllowCommands = true);

	NEXORACORE_API const TCHAR* IntentName(EDialogueIntent Intent);
	NEXORACORE_API const TCHAR* CommandName(EVoiceCommand Command);

	/** Persona trigger used for a scripted reply to this classification ("reply.taunt", ...). */
	NEXORACORE_API FString ReplyTrigger(const FDialogueClassification& C);

	/** True when the text contains profanity (whole words or stems). */
	NEXORACORE_API bool ContainsProfanity(const FString& NormalizedText);

	/** Word-set similarity 0..1 (Jaccard), for repetition checks. */
	NEXORACORE_API float Similarity(const FString& A, const FString& B);
}

struct NEXORACORE_API FDialogueValidation
{
	bool bOk = false;
	FString Reason;
	FString Text;    // cleaned line
	FString Action;  // "" unless allowed
};

namespace NexoraDialogue
{
	/**
	 * The gate for generated lines. Rejects: empty or multi-line text, more than MaxWords+2
	 * words or 160 characters, more than two sentences, markup or stage directions, URLs,
	 * profanity, persona taboo words, talk about being an AI or model, and lines too similar
	 * to recent ones. An action outside AllowedActions is dropped (the line may still pass).
	 */
	NEXORACORE_API FDialogueValidation ValidateGeneratedLine(const FString& Text, const FString& Action,
		const TArray<FString>& AllowedActions, int32 MaxWords, const TArray<FString>& Taboo, const TArray<FString>& RecentLines);
}

/** Picks scripted lines: right trigger, mood and condition first, never a recent repeat. */
class NEXORACORE_API FDialogueLineSelector
{
public:
	void SetPersona(const FNexoraPersona* InPersona) { Persona = InPersona; History.Reset(); }

	/**
	 * Best line for Trigger. Falls back to the parent trigger ("reply.question.name" ->
	 * "reply.question") when nothing matches. Lines spoken among the last RecentWindow are
	 * skipped unless nothing else is left, in which case the least recently used is chosen.
	 */
	const FNexoraPersonaLine* Pick(const FString& Trigger, const FString& Mood, const TSet<FString>& Conditions, FRandomStream& Random) const;

	void NoteSpoken(const FString& LineId);
	void Reset() { History.Reset(); }

	static constexpr int32 RecentWindow = 10;

private:
	const FNexoraPersonaLine* PickExact(const FString& Trigger, const FString& Mood, const TSet<FString>& Conditions, FRandomStream& Random) const;

	const FNexoraPersona* Persona = nullptr;
	/** Most recent last. */
	TArray<FString> History;
};
