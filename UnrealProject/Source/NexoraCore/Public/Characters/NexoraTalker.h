// Copyright Nexora project. A character that can speak a recorded line with mouth movement, so
// games outside the boxing module (the quiz) can make the opponent talk without depending on it.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "NexoraTalker.generated.h"

class USoundBase;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UNexoraTalker : public UInterface
{
	GENERATED_BODY()
};

class NEXORACORE_API INexoraTalker
{
	GENERATED_BODY()

public:
	/** Plays a line (Sound may be null: mouth only) with a 0..255 loudness envelope driving the mouth. */
	virtual void TalkerSpeak(USoundBase* Sound, const TArray<uint8>& Envelope, int32 EnvelopeFps, float Seconds) = 0;
	virtual bool TalkerIsSpeaking() const = 0;
};
