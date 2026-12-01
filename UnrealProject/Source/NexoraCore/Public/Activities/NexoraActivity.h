// Copyright Nexora project. The games hub: every activity (boxing, drills, ...) registers here.
#pragma once

#include "CoreMinimal.h"

/** One playable activity, as listed in the hub. */
struct NEXORACORE_API FNexoraActivity
{
	FName Id;
	FText Title;
	/** One line under the title. */
	FText Tagline;
	FText Description;
	/** What the player needs, e.g. "Webcam or keyboard/gamepad. Microphone optional." */
	FText Inputs;
	FText Duration;
	FText Difficulty;
	/** Level to open and the game mode to run in it (class path). */
	FString MapPath;
	FString GameModePath;
	FLinearColor Accent = FLinearColor(0.f, 0.75f, 1.f);
	int32 SortOrder = 0;
};

/**
 * Activities register from their module's StartupModule; the hub lists them. Modules stay
 * independent: the hub only knows this descriptor, not the activity's rules.
 */
class NEXORACORE_API FNexoraActivityRegistry
{
public:
	static void Register(const FNexoraActivity& Activity);
	static void Unregister(FName Id);
	/** Sorted by SortOrder. */
	static TArray<FNexoraActivity> GetAll();
	static bool Find(FName Id, FNexoraActivity& Out);

	/** Opens the activity's level with its game mode. Returns false if it is unknown. */
	static bool Launch(UObject* WorldContext, FName Id, const FString& ExtraOptions = FString());
	/** Back to the hub (the first activity's level with ?hub). */
	static void ReturnToHub(UObject* WorldContext);

private:
	static TArray<FNexoraActivity>& Storage();
};
