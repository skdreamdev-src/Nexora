// Copyright Nexora project. What the fight sounds like: which sound plays for which event,
// varied so nothing repeats conspicuously, plus the music state and dialogue ducking.
// Engine-independent and deterministic per seed (Nexora.Audio.* tests).
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Combat/BoxingCombatTypes.h"

enum class EBoxingCue : uint8
{
	PunchLand,      // the player's punch lands on the opponent
	PunchCounter,   // heavier landed punch (counter)
	PunchBlocked,   // the player's punch hits his gloves
	PlayerHit,      // the opponent's punch lands on the player (close, heavy)
	PlayerBlock,    // the player blocks (glove on glove, close)
	Whoosh,         // a missed or slipped punch, a slip
	StepIn,         // the opponent steps in to throw
	BellStart,
	BellEnd,
	CountdownTick,
	GuardBreak,
	Stagger,
	UiMove,
	UiSelect,
	UiBack,
	Count
};

/** Where a cue is heard. */
enum class ECueSpace : uint8
{
	Opponent,  // at the opponent (spatialized)
	Player,    // at the listener (close, not spatialized)
	Screen     // interface, not spatialized
};

struct NEXORABOXING_API FBoxingCueRequest
{
	EBoxingCue Cue = EBoxingCue::PunchLand;
	ECueSpace Space = ECueSpace::Opponent;
	int32 Variant = 0;
	/** Variation applied on top of the asset's level. */
	float VolumeDb = 0.f;
	float Pitch = 1.f;
};

enum class EMusicMood : uint8
{
	Calm,     // menus, countdown, breaks: the training track
	Fight,    // a round in progress: the driving track
	Results   // the session is over: the training track, quieter
};

class NEXORABOXING_API FBoxingAudioDirectorModel
{
public:
	explicit FBoxingAudioDirectorModel(int32 Seed = 1) { Random.Initialize(Seed); }

	/** How many variants each cue has (0 = no asset: requests for it are dropped). */
	void SetVariantCount(EBoxingCue Cue, int32 Count) { Variants[static_cast<int32>(Cue)] = FMath::Max(0, Count); }
	int32 GetVariantCount(EBoxingCue Cue) const { return Variants[static_cast<int32>(Cue)]; }

	void OnCombatEvent(const FBoxingCombatEvent& Event);
	/** A UI sound (menus). */
	void PlayUi(EBoxingCue Cue);

	/**
	 * Music and duck state. bDialogue: the opponent is speaking (music and ambience step
	 * back so his voice stays intelligible). Returns nothing; read the getters.
	 */
	void Tick(float DeltaSeconds, const FBoxingCombatSnapshot& Snapshot, bool bDialogue);

	void ConsumeRequests(TArray<FBoxingCueRequest>& Out) { Out.Append(Requests); Requests.Reset(); }

	EMusicMood GetMusicMood() const { return Mood; }
	/** 0..1 volume of each music layer, crossfaded over CrossfadeSeconds. */
	float GetCalmLayer() const { return CalmLayer; }
	float GetFightLayer() const { return FightLayer; }
	/** Music volume while paused (muffled) or at results. */
	float GetMusicMasterScale() const { return MusicScale; }
	bool IsDucking() const { return bDucking; }
	/** True for the frame the duck should start / end (the director pushes/pops the duck mix). */
	bool DuckStarted() const { return bDuckStarted; }
	bool DuckEnded() const { return bDuckEnded; }

	float CrossfadeSeconds = 2.5f;
	/** The duck holds this long after speech ends, so it does not pump between sentences. */
	float DuckReleaseSeconds = 0.6f;

private:
	void Request(EBoxingCue Cue, ECueSpace Space, float VolumeDb = 0.f, float PitchSpread = 0.04f);

	FRandomStream Random;
	int32 Variants[static_cast<int32>(EBoxingCue::Count)] = {};
	/** Last two variants used per cue (no immediate repeats). */
	int32 Last[static_cast<int32>(EBoxingCue::Count)][2];
	bool bLastInit = false;
	TArray<FBoxingCueRequest> Requests;

	EMusicMood Mood = EMusicMood::Calm;
	float CalmLayer = 1.f;
	float FightLayer = 0.f;
	float MusicScale = 1.f;
	bool bDucking = false;
	bool bDuckStarted = false;
	bool bDuckEnded = false;
	float SinceSpeech = 100.f;
	int32 LastCountdownSecond = -1;
};
