// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "BoxerAnimMixer.generated.h"

/** The authored clips every boxer provides (BlenderAssets/Characters/lib/boxing_clips.py). */
UENUM(BlueprintType)
enum class EBoxerClip : uint8
{
	Idle,
	Guard,
	Stunned,
	Rest,
	Jab,
	Cross,
	Hook,
	Uppercut,
	HitHeadLeft,
	HitHeadRight,
	HitBody,
	BlockImpact,
	GuardBroken,
	Count UMETA(Hidden),
};

namespace NexoraBoxerClips
{
	constexpr int32 Num = static_cast<int32>(EBoxerClip::Count);
	NEXORABOXING_API const TCHAR* Name(EBoxerClip Clip);
	inline bool IsLoop(EBoxerClip Clip)
	{
		return Clip == EBoxerClip::Idle || Clip == EBoxerClip::Guard || Clip == EBoxerClip::Stunned || Clip == EBoxerClip::Rest;
	}
}

/** Timing of one clip; strike clips also carry their StrikeStart / StrikeEnd sync markers. */
struct FBoxerClipInfo
{
	float Length = 1.f;
	bool bLoop = false;
	float StrikeStart = -1.f;
	float StrikeEnd = -1.f;
	bool HasStrikeMarkers() const { return StrikeStart >= 0.f && StrikeEnd > StrikeStart && StrikeEnd <= Length; }
};

/** One pose to sample: blended over the poses before it with Alpha (the first layer is the base). */
struct FBoxerAnimLayer
{
	EBoxerClip Clip = EBoxerClip::Count;
	float Time = 0.f;
	float Alpha = 1.f;
};

/**
 * Engine-independent animation mixer for a boxer (unit tested). Three layers, bottom to top:
 *  - base loop: crossfades whenever the target loop changes;
 *  - action: a strike clip shown at an explicit time (the director syncs it to the combat
 *    model's wind-up / strike / recover phases); its weight eases towards a target;
 *  - reaction: a one-shot hit/block reaction with blend-in and blend-out envelopes.
 * The output is a list of (clip, time, alpha) that the anim instance samples and blends.
 */
class NEXORABOXING_API FBoxerAnimMixer
{
public:
	FBoxerAnimMixer();

	void SetClipInfo(EBoxerClip Clip, const FBoxerClipInfo& Info);
	const FBoxerClipInfo& GetClipInfo(EBoxerClip Clip) const;

	/** Crossfade the base loop to Clip over BlendSeconds (no-op if it is already the target). */
	void SetBase(EBoxerClip Clip, float BlendSeconds);
	EBoxerClip GetBaseTarget() const;

	/** Show Clip at Time; the action weight moves towards TargetWeight (0..1) at 1/BlendSeconds per second. */
	void SetAction(EBoxerClip Clip, float Time, float TargetWeight, float BlendSeconds);
	void FadeOutAction(float BlendSeconds);
	EBoxerClip GetActionClip() const { return ActionClip; }
	float GetActionWeight() const { return ActionWeight; }

	/** Play a one-shot over everything; replaces any reaction in progress without a pop. */
	void PlayReaction(EBoxerClip Clip, float BlendIn, float BlendOut, float Rate = 1.f);
	bool IsReactionActive() const { return ReactionClip != EBoxerClip::Count; }
	EBoxerClip GetReactionClip() const { return ReactionClip; }

	/** Advance clocks and blends. Zero while the fight is paused freezes the boxer. */
	void Advance(float DeltaSeconds);

	void GetLayers(TArray<FBoxerAnimLayer>& Out) const;

private:
	struct FBaseEntry
	{
		EBoxerClip Clip = EBoxerClip::Idle;
		float Time = 0.f;
		float Weight = 1.f;
		float FadeRate = 4.f;
	};

	float ReactionWeight() const;

	FBoxerClipInfo Infos[NexoraBoxerClips::Num];
	TArray<FBaseEntry> Bases; // last entry is the one fading in

	EBoxerClip ActionClip = EBoxerClip::Count;
	float ActionTime = 0.f;
	float ActionWeight = 0.f;
	float ActionTarget = 0.f;
	float ActionRate = 10.f;

	EBoxerClip ReactionClip = EBoxerClip::Count;
	float ReactionTime = 0.f;
	float ReactionRate = 1.f;
	float ReactionBlendIn = 0.05f;
	float ReactionBlendOut = 0.15f;
	float ReactionStartWeight = 0.f;
};
