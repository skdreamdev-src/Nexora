// Nexora - shared log categories.

#pragma once

#include "CoreMinimal.h"

NEXORACORE_API DECLARE_LOG_CATEGORY_EXTERN(LogNexora, Log, All);

/** Webcam tracking receiver (UPlayerTrackingSubsystem). Per-heartbeat detail is Verbose. */
NEXORACORE_API DECLARE_LOG_CATEGORY_EXTERN(LogNexoraTracking, Log, All);

/**
 * Reports a line from an automated test (a "ready" signal or a result): logs it and appends it
 * to Saved/Smoke/SmokeResults.txt. Shipping builds have no log, so the file is how the tests of a
 * release build (Scripts/build_portable.ps1) read the same lines as the Development tests.
 */
NEXORACORE_API void NexoraReportSmoke(const FString& Line);
