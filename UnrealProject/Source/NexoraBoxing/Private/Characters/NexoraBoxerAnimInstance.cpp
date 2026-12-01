// Copyright Nexora project.
#include "Characters/NexoraBoxerAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"

void UNexoraBoxerAnimInstance::SetClip(EBoxerClip Clip, UAnimSequence* Sequence)
{
	if (Clip == EBoxerClip::Count)
	{
		return;
	}
	Clips.SetNum(NexoraBoxerClips::Num);
	Clips[static_cast<int32>(Clip)] = Sequence;
}

UAnimSequence* UNexoraBoxerAnimInstance::GetClip(EBoxerClip Clip) const
{
	const int32 Index = static_cast<int32>(Clip);
	return Clips.IsValidIndex(Index) ? Clips[Index].Get() : nullptr;
}

FBoxerClipInfo UNexoraBoxerAnimInstance::DescribeClip(EBoxerClip Clip, const UAnimSequence* Sequence)
{
	FBoxerClipInfo Info;
	Info.bLoop = NexoraBoxerClips::IsLoop(Clip);
	if (!Sequence)
	{
		return Info;
	}
	Info.Length = Sequence->GetPlayLength();
	for (const FAnimSyncMarker& Marker : Sequence->AuthoredSyncMarkers)
	{
		if (Marker.MarkerName == TEXT("StrikeStart"))
		{
			Info.StrikeStart = Marker.Time;
		}
		else if (Marker.MarkerName == TEXT("StrikeEnd"))
		{
			Info.StrikeEnd = Marker.Time;
		}
	}
	return Info;
}

FAnimInstanceProxy* UNexoraBoxerAnimInstance::CreateAnimInstanceProxy()
{
	return new FNexoraBoxerAnimInstanceProxy(this);
}

void UNexoraBoxerAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete InProxy;
}

void FNexoraBoxerAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	// Game thread: copy what to sample (sequences stay referenced by the instance's Clips).
	const UNexoraBoxerAnimInstance* Instance = CastChecked<UNexoraBoxerAnimInstance>(InAnimInstance);
	Samples.Reset();
	for (const FBoxerAnimLayer& Layer : Instance->Layers)
	{
		if (const UAnimSequence* Sequence = Instance->GetClip(Layer.Clip))
		{
			Samples.Add({ Sequence, Layer.Time, Samples.Num() == 0 ? 1.f : Layer.Alpha, NexoraBoxerClips::IsLoop(Layer.Clip) });
		}
	}
}

bool FNexoraBoxerAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	if (Samples.Num() == 0)
	{
		Output.ResetToRefPose();
		return true;
	}
	{
		FAnimationPoseData OutData(Output);
		Samples[0].Sequence->GetAnimationPose(OutData, FAnimExtractContext(static_cast<double>(Samples[0].Time), false, {}, Samples[0].bLoop));
	}
	for (int32 I = 1; I < Samples.Num(); ++I)
	{
		const FSample& S = Samples[I];
		if (S.Alpha <= 0.f)
		{
			continue;
		}
		FPoseContext Layer(this);
		FAnimationPoseData LayerData(Layer);
		S.Sequence->GetAnimationPose(LayerData, FAnimExtractContext(static_cast<double>(S.Time), false, {}, S.bLoop));
		FAnimationPoseData OutData(Output);
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(OutData, LayerData, 1.f - FMath::Clamp(S.Alpha, 0.f, 1.f));
	}
	return true;
}
