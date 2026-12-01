// Copyright Nexora project.
#include "Characters/BoxerAnimMixer.h"

namespace NexoraBoxerClips
{
	const TCHAR* Name(EBoxerClip Clip)
	{
		switch (Clip)
		{
		case EBoxerClip::Idle: return TEXT("Idle");
		case EBoxerClip::Guard: return TEXT("Guard");
		case EBoxerClip::Stunned: return TEXT("Stunned");
		case EBoxerClip::Rest: return TEXT("Rest");
		case EBoxerClip::Jab: return TEXT("Jab");
		case EBoxerClip::Cross: return TEXT("Cross");
		case EBoxerClip::Hook: return TEXT("Hook");
		case EBoxerClip::Uppercut: return TEXT("Uppercut");
		case EBoxerClip::HitHeadLeft: return TEXT("HitHeadLeft");
		case EBoxerClip::HitHeadRight: return TEXT("HitHeadRight");
		case EBoxerClip::HitBody: return TEXT("HitBody");
		case EBoxerClip::BlockImpact: return TEXT("BlockImpact");
		case EBoxerClip::GuardBroken: return TEXT("GuardBroken");
		default: return TEXT("?");
		}
	}
}

FBoxerAnimMixer::FBoxerAnimMixer()
{
	for (int32 I = 0; I < NexoraBoxerClips::Num; ++I)
	{
		Infos[I].bLoop = NexoraBoxerClips::IsLoop(static_cast<EBoxerClip>(I));
	}
}

void FBoxerAnimMixer::SetClipInfo(EBoxerClip Clip, const FBoxerClipInfo& Info)
{
	if (Clip != EBoxerClip::Count)
	{
		Infos[static_cast<int32>(Clip)] = Info;
		Infos[static_cast<int32>(Clip)].Length = FMath::Max(Info.Length, 1.f / 30.f);
	}
}

const FBoxerClipInfo& FBoxerAnimMixer::GetClipInfo(EBoxerClip Clip) const
{
	static const FBoxerClipInfo None;
	return Clip == EBoxerClip::Count ? None : Infos[static_cast<int32>(Clip)];
}

void FBoxerAnimMixer::SetBase(EBoxerClip Clip, float BlendSeconds)
{
	if (Clip == EBoxerClip::Count)
	{
		return;
	}
	if (Bases.Num() > 0 && Bases.Last().Clip == Clip)
	{
		return;
	}
	FBaseEntry Entry;
	Entry.Clip = Clip;
	// The very first base appears at once; later ones crossfade from what is showing.
	Entry.Weight = Bases.Num() == 0 || BlendSeconds <= 0.f ? 1.f : 0.f;
	Entry.FadeRate = BlendSeconds > 0.f ? 1.f / BlendSeconds : 1000.f;
	if (Entry.Weight >= 1.f)
	{
		Bases.Reset();
	}
	Bases.Add(Entry);
}

EBoxerClip FBoxerAnimMixer::GetBaseTarget() const
{
	return Bases.Num() > 0 ? Bases.Last().Clip : EBoxerClip::Count;
}

void FBoxerAnimMixer::SetAction(EBoxerClip Clip, float Time, float TargetWeight, float BlendSeconds)
{
	if (Clip != ActionClip)
	{
		// A new strike starts from no weight (it begins in the stance pose anyway).
		ActionWeight = ActionClip == EBoxerClip::Count ? 0.f : ActionWeight;
		ActionClip = Clip;
	}
	ActionTime = FMath::Clamp(Time, 0.f, GetClipInfo(Clip).Length);
	ActionTarget = FMath::Clamp(TargetWeight, 0.f, 1.f);
	ActionRate = BlendSeconds > 0.f ? 1.f / BlendSeconds : 1000.f;
}

void FBoxerAnimMixer::FadeOutAction(float BlendSeconds)
{
	ActionTarget = 0.f;
	ActionRate = BlendSeconds > 0.f ? 1.f / BlendSeconds : 1000.f;
}

void FBoxerAnimMixer::PlayReaction(EBoxerClip Clip, float BlendIn, float BlendOut, float Rate)
{
	if (Clip == EBoxerClip::Count)
	{
		return;
	}
	// Start from the weight currently shown so replacing a reaction does not pop.
	ReactionStartWeight = IsReactionActive() ? ReactionWeight() : 0.f;
	ReactionClip = Clip;
	ReactionTime = 0.f;
	ReactionRate = FMath::Max(Rate, 0.05f);
	ReactionBlendIn = FMath::Max(BlendIn, 0.001f);
	ReactionBlendOut = FMath::Max(BlendOut, 0.001f);
}

float FBoxerAnimMixer::ReactionWeight() const
{
	if (!IsReactionActive())
	{
		return 0.f;
	}
	const float Length = GetClipInfo(ReactionClip).Length;
	const float In = FMath::Clamp(ReactionTime / ReactionBlendIn, 0.f, 1.f);
	const float WeightIn = FMath::Lerp(ReactionStartWeight, 1.f, In);
	const float WeightOut = FMath::Clamp((Length - ReactionTime) / ReactionBlendOut, 0.f, 1.f);
	return FMath::Min(WeightIn, WeightOut);
}

void FBoxerAnimMixer::Advance(float DeltaSeconds)
{
	const float Dt = FMath::Max(DeltaSeconds, 0.f);
	for (FBaseEntry& Base : Bases)
	{
		const FBoxerClipInfo& Info = GetClipInfo(Base.Clip);
		Base.Time += Dt;
		Base.Time = Info.bLoop ? FMath::Fmod(Base.Time, Info.Length) : FMath::Min(Base.Time, Info.Length);
	}
	if (Bases.Num() > 0)
	{
		FBaseEntry& Incoming = Bases.Last();
		Incoming.Weight = FMath::Min(1.f, Incoming.Weight + Dt * Incoming.FadeRate);
		if (Incoming.Weight >= 1.f && Bases.Num() > 1)
		{
			const FBaseEntry Keep = Incoming;
			Bases.Reset();
			Bases.Add(Keep);
		}
	}

	ActionWeight = FMath::FInterpConstantTo(ActionWeight, ActionTarget, Dt, ActionRate);
	if (ActionTarget <= 0.f && ActionWeight <= 0.f)
	{
		ActionClip = EBoxerClip::Count;
	}

	if (IsReactionActive())
	{
		ReactionTime += Dt * ReactionRate;
		if (ReactionTime >= GetClipInfo(ReactionClip).Length)
		{
			ReactionClip = EBoxerClip::Count;
			ReactionTime = 0.f;
		}
	}
}

void FBoxerAnimMixer::GetLayers(TArray<FBoxerAnimLayer>& Out) const
{
	Out.Reset();
	for (int32 I = 0; I < Bases.Num(); ++I)
	{
		Out.Add({ Bases[I].Clip, Bases[I].Time, I == 0 ? 1.f : Bases[I].Weight });
	}
	if (ActionClip != EBoxerClip::Count && ActionWeight > 0.f)
	{
		Out.Add({ ActionClip, ActionTime, ActionWeight });
	}
	const float Reaction = ReactionWeight();
	if (Reaction > 0.f)
	{
		Out.Add({ ReactionClip, ReactionTime, Reaction });
	}
}
