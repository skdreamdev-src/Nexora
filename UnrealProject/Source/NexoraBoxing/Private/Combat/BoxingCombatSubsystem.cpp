// Copyright Nexora project.
#include "Combat/BoxingCombatSubsystem.h"
#include "NexoraLog.h"

bool UBoxingCombatSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UBoxingCombatSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Model.Reset(FBoxingCombatConfig(), static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
}

void UBoxingCombatSubsystem::Configure(const FBoxingCombatConfig& InConfig, int32 Seed)
{
	Model.Reset(InConfig, Seed);
}

void UBoxingCombatSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	// A frame hitch (loading, breakpoint, window drag) must not fast-forward the fight:
	// an unseen opponent strike would resolve during the stall.
	Model.Tick(FMath::Min(DeltaTime, 0.25f));
	FlushEvents();
}

TStatId UBoxingCombatSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UBoxingCombatSubsystem, STATGROUP_Tickables);
}

void UBoxingCombatSubsystem::StartSession()
{
	Model.StartSession();
	UE_LOG(LogNexora, Log, TEXT("Boxing session started (%d rounds of %.0fs)."),
		Model.GetConfig().RoundCount, Model.GetConfig().RoundDurationSeconds);
	FlushEvents();
}

EBoxingRejectReason UBoxingCombatSubsystem::ThrowPunch(EBoxingHand Hand)
{
	const EBoxingRejectReason Result = Model.ThrowPunch(Hand);
	FlushEvents();
	return Result;
}

void UBoxingCombatSubsystem::SetGuard(bool bActive)
{
	Model.SetGuard(bActive);
	FlushEvents();
}

EBoxingRejectReason UBoxingCombatSubsystem::Dodge(EBoxingDodgeDirection Direction)
{
	const EBoxingRejectReason Result = Model.Dodge(Direction);
	FlushEvents();
	return Result;
}

void UBoxingCombatSubsystem::SetCombatPaused(bool bPaused)
{
	Model.SetPaused(bPaused);
	FlushEvents();
}

void UBoxingCombatSubsystem::TogglePause()
{
	SetCombatPaused(!Model.IsPaused());
}

void UBoxingCombatSubsystem::FinishSession()
{
	Model.FinishSession();
	UE_LOG(LogNexora, Log, TEXT("Boxing session ended early by the player."));
	FlushEvents();
}

FBoxingCombatSnapshot UBoxingCombatSubsystem::GetSnapshot() const
{
	return Model.MakeSnapshot();
}

void UBoxingCombatSubsystem::FlushEvents()
{
	// A listener may call back into the subsystem; the outer flush delivers those events.
	if (bFlushing)
	{
		return;
	}
	TGuardValue<bool> Guard(bFlushing, true);
	for (int32 Pass = 0; Pass < 8; ++Pass)
	{
		Scratch.Reset();
		Model.ConsumeEvents(Scratch);
		if (Scratch.IsEmpty())
		{
			break;
		}
		for (const FBoxingCombatEvent& Event : Scratch)
		{
			++EventsBroadcast;
			UE_LOG(LogNexora, Verbose, TEXT("Combat event %s (points %d, combo %d)"),
				*UEnum::GetValueAsString(Event.Type), Event.Points, Event.Combo);
			OnCombatEvent.Broadcast(Event);
		}
	}
}
