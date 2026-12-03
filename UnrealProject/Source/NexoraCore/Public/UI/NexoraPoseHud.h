// Copyright Nexora project. What the camera sees, drawn on every game's HUD.
#pragma once

#include "CoreMinimal.h"

class UCanvas;
class UPlayerTrackingSubsystem;

namespace NexoraPoseHud
{
	/**
	 * The player's own stick figure in a small mirror, a status line under it, and (while a game
	 * runs and the camera has a problem) one clear sentence in the lower middle of the screen.
	 */
	NEXORACORE_API void Draw(UCanvas* Canvas, const UPlayerTrackingSubsystem* Tracking, float UIScale, bool bPlaying);
	/** One line for menus and status bars, with its colour. */
	NEXORACORE_API FString StatusLine(const UPlayerTrackingSubsystem* Tracking, FLinearColor& OutColor);
}
