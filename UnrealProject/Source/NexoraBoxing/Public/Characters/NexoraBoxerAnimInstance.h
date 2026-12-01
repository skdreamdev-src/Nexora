// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Characters/BoxerAnimMixer.h"
#include "NexoraBoxerAnimInstance.generated.h"

class UAnimSequence;

/** Samples and blends the mixer's layers on the animation thread. */
struct FNexoraBoxerAnimInstanceProxy : public FAnimInstanceProxy
{
	FNexoraBoxerAnimInstanceProxy() = default;
	explicit FNexoraBoxerAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	struct FSample
	{
		const UAnimSequence* Sequence = nullptr;
		float Time = 0.f;
		float Alpha = 1.f;
		bool bLoop = false;
	};
	TArray<FSample> Samples;
};

/**
 * Native (no Animation Blueprint) anim instance for Nexora boxers. Gameplay code fills the
 * clip table once and hands over the mixer's layers every frame (SetLayers); the proxy
 * samples each clip at its time and blends the layers in order.
 */
UCLASS(Transient, NotBlueprintable)
class NEXORABOXING_API UNexoraBoxerAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	void SetClip(EBoxerClip Clip, UAnimSequence* Sequence);
	UAnimSequence* GetClip(EBoxerClip Clip) const;
	void SetLayers(const TArray<FBoxerAnimLayer>& InLayers) { Layers = InLayers; }

	/** Reads length, looping and the StrikeStart / StrikeEnd sync markers of a sequence. */
	static FBoxerClipInfo DescribeClip(EBoxerClip Clip, const UAnimSequence* Sequence);

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	friend struct FNexoraBoxerAnimInstanceProxy;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequence>> Clips;

	TArray<FBoxerAnimLayer> Layers;
};
