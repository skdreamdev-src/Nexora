// Copyright Nexora project.
#include "Combat/BoxingDifficulty.h"

FBoxingCombatConfig MakeBoxingConfig(ENexoraDifficulty Difficulty, int32 RoundCount, int32 RoundSeconds)
{
	FBoxingCombatConfig C;
	C.RoundCount = FMath::Clamp(RoundCount, 1, 12);
	C.RoundDurationSeconds = static_cast<float>(FMath::Clamp(RoundSeconds, 30, 300));
	switch (Difficulty)
	{
	case ENexoraDifficulty::Easy:
		C.OpponentWindUpSeconds *= 1.3f;
		C.CounterWindowFraction = 0.6f;
		C.OpponentAttackChance *= 0.8f;
		C.MaxAttackGapSeconds *= 1.25f;
		C.IncomingHitStaminaLoss *= 0.6f;
		C.GuardBreakHits = 3;
		break;
	case ENexoraDifficulty::Hard:
		C.OpponentWindUpSeconds *= 0.85f;
		C.OpponentAttackChance = FMath::Min(0.9f, C.OpponentAttackChance * 1.2f);
		C.MaxAttackGapSeconds *= 0.8f;
		C.IncomingHitStaminaLoss *= 1.25f;
		C.GuardBreakHits = 5;
		C.OpponentReactGuardChance *= 1.3f;
		break;
	default:
		break;
	}
	return C;
}
