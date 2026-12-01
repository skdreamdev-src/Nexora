// Copyright Nexora project. Persona files: who an AI character is and what he can say.
#pragma once

#include "CoreMinimal.h"

/** One scripted line (Data/Personas/<id>.json "lines"). */
struct NEXORACORE_API FNexoraPersonaLine
{
	FString Id;
	/** e.g. "reply.taunt", "bark.hit_player", "filler". */
	FString Trigger;
	FString Text;
	/** Empty = any mood. */
	TArray<FString> Moods;
	/** Optional condition name (e.g. "player_leading"); empty = always. */
	FString When;
};

/** A recorded take of a line (Data/Personas/<id>.voice.json, from `nexora_voice render-lines`). */
struct NEXORACORE_API FNexoraVoiceTake
{
	int32 DurationMs = 0;
	/** Mouth-movement envelope, 0..255 per 1/EnvelopeFps s. */
	TArray<uint8> Envelope;
	FString Style;
};

/** Bounded personality defaults of a persona (see FOpponentPersonality). */
struct NEXORACORE_API FNexoraPersonaTemperament
{
	float Anger = 15.f;
	float Confidence = 60.f;
	float Focus = 70.f;
	float Respect = 45.f;
	float DecayPerSecond = 1.2f;
	/** Scales how much provocation and setbacks anger him (0.5..1.5). */
	float Temper = 1.f;
	/** Scales how much setbacks dent his confidence (0.5..1.5). */
	float Pride = 1.f;
};

struct NEXORACORE_API FNexoraPersona
{
	FString Id;
	FString Name;
	FString Nickname;
	TArray<FString> Taboo;
	FNexoraPersonaTemperament Temperament;
	TArray<FNexoraPersonaLine> Lines;
	TMap<FString, FNexoraVoiceTake> Takes;
	int32 EnvelopeFps = 30;

	const FNexoraPersonaLine* FindLine(const FString& LineId) const;
	const FNexoraVoiceTake* FindTake(const FString& LineId) const { return Takes.Find(LineId); }

	/** Parses a persona JSON document. Returns false and sets Error on malformed input. */
	static bool Parse(const FString& Json, FNexoraPersona& Out, FString& Error);
	/** Adds the recorded takes from a voice manifest JSON document. */
	bool ParseVoiceManifest(const FString& Json, FString& Error);

	/** Loads Data/Personas/<Id>.json (and <Id>.voice.json when present) from the project. */
	static bool Load(const FString& PersonaId, FNexoraPersona& Out, FString& Error);
	static FString PersonaDirectory();
};
