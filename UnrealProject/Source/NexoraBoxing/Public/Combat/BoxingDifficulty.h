// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Combat/BoxingCombatTypes.h"
#include "Settings/NexoraUserSettings.h"

/**
 * The fight's rules for the player's settings: rounds, round length and difficulty.
 * Easy gives longer warnings, softer hits and a calmer opponent; Hard a faster, busier one.
 */
NEXORABOXING_API FBoxingCombatConfig MakeBoxingConfig(ENexoraDifficulty Difficulty, int32 RoundCount, int32 RoundSeconds);
