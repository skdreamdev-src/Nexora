// Copyright Nexora project. Types shared by every game in the drills module: the player's moves,
// a session clock (countdown, running time, pause) and what the shared HUD shows.
// Engine-independent, so each game's rules model can be unit-tested on its own.
#pragma once

#include "CoreMinimal.h"

/** A move from any input: keys, gamepad, webcam tracking or a test's scripted player. */
enum class ENexoraMove : uint8
{
	None,
	PunchLeft,
	PunchRight,
	SlipLeft,
	SlipRight,
	Guard,
	Count
};

NEXORADRILLS_API const TCHAR* NexoraMoveName(ENexoraMove Move);

enum class EDrillPhase : uint8
{
	Ready,
	Countdown,
	Running,
	Finished
};

/** Countdown, running time and pause of one session. */
struct NEXORADRILLS_API FDrillSession
{
	float CountdownSeconds = 3.f;
	/** <= 0: no time limit (the game decides when it ends). */
	float SessionSeconds = 60.f;

	EDrillPhase Phase = EDrillPhase::Ready;
	bool bPaused = false;
	/** Countdown or session time left. */
	float PhaseRemaining = 0.f;
	/** Running time so far. */
	float Elapsed = 0.f;

	void Start();
	/**
	 * Advances the clock. Returns how many running seconds to simulate this step (0 during the
	 * countdown or a pause). bWentLive: the countdown just ended. bTimeUp: the session time ran out.
	 */
	float Advance(float DeltaSeconds, bool& bWentLive, bool& bTimeUp);
	void Finish();
	bool IsRunning() const { return Phase == EDrillPhase::Running && !bPaused; }
	/** 0 at the start of the session, 1 at its end (0 without a time limit). */
	float Progress() const { return SessionSeconds > 0.f ? FMath::Clamp(Elapsed / SessionSeconds, 0.f, 1.f) : 0.f; }
};

/** What the shared drill HUD shows; each game fills it every frame. */
struct NEXORADRILLS_API FNexoraDrillHud
{
	/** Top panel: the game's name and a status line (time, score, lives ...). */
	FString Title;
	FString Status;
	/** The big call in the upper middle ("SLIP RIGHT!"), and an optional shrinking bar under it. */
	FString Call;
	FLinearColor CallColor = FLinearColor(1.f, 0.85f, 0.3f);
	float CallBar = -1.f;
	/** Shown under the countdown number. */
	FString Instructions;
	/** Lines in a centre panel (quiz question and answers, combo sequence ...). */
	TArray<FString> Panel;
	TArray<FLinearColor> PanelColors;
	/** What a character is saying (bottom middle). */
	FString Speaker;
	FString Subtitle;
	/** Bottom left: running statistics. Bottom right: the keys. */
	FString Footer;
	FString Hints;
	/** 0..1: red edge flash (the player was hit). */
	float RedFlash = 0.f;
};
