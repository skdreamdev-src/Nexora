// Copyright Nexora project.
#include "Games/NexoraTargetRange.h"

#include "Components/StaticMeshComponent.h"
#include "HAL/PlatformTime.h"
#include "Sound/SoundBase.h"
#include "Visual/NexoraShapeKit.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

using namespace NexoraShapes;

namespace
{
	const FLinearColor RangeCyan(0.1f, 0.75f, 1.f);
	const FLinearColor RangeGood(0.25f, 1.f, 0.4f);
	const FLinearColor RangeBad(1.f, 0.12f, 0.08f);
}

// ---------------------------------------------------------------- rig

ATargetRangeRig::ATargetRangeRig()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	auto Part = [this](const TCHAR* Name, EShape Shape, TArray<TObjectPtr<UStaticMeshComponent>>& Into, bool bShadow = true)
	{
		UStaticMeshComponent* P = CreatePart(this, Root, Name, Shape, bShadow);
		Into.Add(P);
		return P;
	};
	// The rail on two posts with weighted feet.
	PlaceBox(Part(TEXT("Rail"), EShape::Cube, Structure), FVector(RailX + 3.f, 0.f, RailZ), FVector(5.f, 340.f, 5.f));
	for (int32 s = 0; s < 2; ++s)
	{
		const float Y = s == 0 ? -172.f : 172.f;
		PlaceRod(Part(*FString::Printf(TEXT("Post%d"), s), EShape::Cylinder, Structure), FVector(RailX + 3.f, Y, 0.f), FVector(RailX + 3.f, Y, RailZ + 4.f), 6.f);
		PlaceBox(Part(*FString::Printf(TEXT("Foot%d"), s), EShape::Cube, Structure), FVector(RailX + 3.f, Y, 1.5f), FVector(40.f, 34.f, 3.f));
	}
	// A frame in front of each fist: four thin bars.
	for (int32 h = 0; h < 2; ++h)
	{
		for (int32 b = 0; b < 4; ++b)
		{
			Part(*FString::Printf(TEXT("Frame%d_%d"), h, b), EShape::Cube, FrameBars, false);
		}
	}
	for (int32 i = 0; i < PoolSize; ++i)
	{
		UStaticMeshComponent* D = Part(*FString::Printf(TEXT("Disc%d"), i), EShape::Cylinder, Discs);
		UStaticMeshComponent* Dot = Part(*FString::Printf(TEXT("Dot%d"), i), EShape::Cylinder, Dots, false);
		D->SetRelativeRotation(FRotator(90.f, 0.f, 0.f)); // the disc's face toward the player
		Dot->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
		D->SetRelativeScale3D(FVector(0.21f, 0.21f, 0.035f));
		Dot->SetRelativeScale3D(FVector(0.075f, 0.075f, 0.01f));
		D->SetVisibility(false);
		Dot->SetVisibility(false);
		SlotId[i] = -1;
		SlotKind[i] = ETargetKind::Normal;
		SlotX[i] = 0.f;
		PopAge[i] = 10.f;
		bPopGood[i] = true;
	}
}

void ATargetRangeRig::BeginPlay()
{
	Super::BeginPlay();
	for (UStaticMeshComponent* S : Structure)
	{
		ApplySurface(S, FLinearColor(0.07f, 0.075f, 0.08f), 0.35f, 0.9f);
	}
	Sync(TArray<FRangeTarget>(), ZoneXCache, ZoneHalfCache);
}

void ATargetRangeRig::Paint(int32 Slot, ETargetKind Kind)
{
	SlotKind[Slot] = Kind;
	switch (Kind)
	{
	case ETargetKind::Gold:
		ApplySurface(Discs[Slot], FLinearColor(1.f, 0.7f, 0.15f), 0.25f, 1.f, FLinearColor(1.f, 0.6f, 0.1f) * 90.f);
		ApplySurface(Dots[Slot], FLinearColor(1.f, 1.f, 1.f), 0.3f, 0.f, FLinearColor::White * 400.f);
		break;
	case ETargetKind::Decoy:
		ApplySurface(Discs[Slot], FLinearColor(0.6f, 0.02f, 0.02f), 0.4f, 0.f, RangeBad * 300.f);
		ApplySurface(Dots[Slot], FLinearColor(0.02f, 0.02f, 0.02f), 0.6f);
		break;
	default:
		ApplySurface(Discs[Slot], FLinearColor(0.85f, 0.86f, 0.88f), 0.45f);
		ApplySurface(Dots[Slot], FLinearColor(0.f, 0.4f, 0.6f), 0.3f, 0.f, RangeCyan * 300.f);
		break;
	}
}

void ATargetRangeRig::Sync(const TArray<FRangeTarget>& Targets, float ZoneX, float ZoneHalf)
{
	ZoneXCache = ZoneX;
	ZoneHalfCache = ZoneHalf;
	bool bSeen[PoolSize] = {};
	bInZone[0] = bInZone[1] = false;
	for (const FRangeTarget& T : Targets)
	{
		const int32 Slot = T.Id % PoolSize;
		bSeen[Slot] = true;
		if (SlotId[Slot] != T.Id || SlotKind[Slot] != T.Kind)
		{
			SlotId[Slot] = T.Id;
			PopAge[Slot] = 10.f;
			Paint(Slot, T.Kind);
		}
		SlotX[Slot] = T.X;
		for (int32 h = 0; h < 2; ++h)
		{
			bInZone[h] |= FMath::Abs(T.X - (h == 0 ? -ZoneX : ZoneX)) <= ZoneHalf;
		}
	}
	for (int32 i = 0; i < PoolSize; ++i)
	{
		const bool bPopping = PopAge[i] < 0.3f;
		const bool bShow = bSeen[i] || bPopping;
		Discs[i]->SetVisibility(bShow);
		Dots[i]->SetVisibility(bShow);
		if (!bShow)
		{
			SlotId[i] = -1;
			continue;
		}
		const float Fly = bPopping ? PopAge[i] / 0.3f : 0.f;
		const FVector P(RailX - 4.f + 60.f * Fly, SlotX[i], RailZ + 25.f * Fly);
		Discs[i]->SetRelativeLocation(P);
		Dots[i]->SetRelativeLocation(P - FVector(2.2f, 0.f, 0.f));
		const float Scale = 1.f + 0.4f * Fly;
		Discs[i]->SetRelativeScale3D(FVector(0.21f, 0.21f, 0.035f) * FVector(Scale, Scale, 1.f));
	}
	// The frames: four bars each around -ZoneX / +ZoneX.
	const float Half = ZoneHalf + 2.f;
	for (int32 h = 0; h < 2; ++h)
	{
		const float Cy = h == 0 ? -ZoneX : ZoneX;
		const float X = RailX - 10.f;
		PlaceBox(FrameBars[h * 4 + 0], FVector(X, Cy, RailZ + Half), FVector(2.f, Half * 2.f + 2.f, 2.f));
		PlaceBox(FrameBars[h * 4 + 1], FVector(X, Cy, RailZ - Half), FVector(2.f, Half * 2.f + 2.f, 2.f));
		PlaceBox(FrameBars[h * 4 + 2], FVector(X, Cy - Half, RailZ), FVector(2.f, 2.f, Half * 2.f));
		PlaceBox(FrameBars[h * 4 + 3], FVector(X, Cy + Half, RailZ), FVector(2.f, 2.f, Half * 2.f));
	}
}

void ATargetRangeRig::Pop(int32 TargetId, float X, bool bGood)
{
	const int32 Slot = TargetId % PoolSize;
	SlotId[Slot] = TargetId;
	SlotX[Slot] = X;
	PopAge[Slot] = 0.f;
	bPopGood[Slot] = bGood;
	ApplySurface(Discs[Slot], FLinearColor(0.9f, 0.9f, 0.9f), 0.4f, 0.f, (bGood ? RangeGood : RangeBad) * 700.f);
}

void ATargetRangeRig::FlashFrame(int32 Hand, bool bGood)
{
	FrameFlash[FMath::Clamp(Hand, 0, 1)] = 0.25f;
	bFrameGood[FMath::Clamp(Hand, 0, 1)] = bGood;
}

void ATargetRangeRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	for (int32 i = 0; i < PoolSize; ++i)
	{
		PopAge[i] += DeltaSeconds;
	}
	for (int32 h = 0; h < 2; ++h)
	{
		FrameFlash[h] = FMath::Max(0.f, FrameFlash[h] - DeltaSeconds);
		const FLinearColor C = FrameFlash[h] > 0.f ? (bFrameGood[h] ? RangeGood : RangeBad) : RangeCyan;
		const float Level = FrameFlash[h] > 0.f ? 600.f : (bInZone[h] ? 300.f : 60.f);
		for (int32 b = 0; b < 4; ++b)
		{
			ApplySurface(FrameBars[h * 4 + b], FLinearColor(0.02f, 0.03f, 0.04f), 0.3f, 0.f, C * Level);
		}
	}
}

// ---------------------------------------------------------------- game mode

ANexoraTargetRangeGameMode::ANexoraTargetRangeGameMode()
{
	ActivityId = TEXT("TargetRange");
	Title = LOCTEXT("RangeTitle", "Target Range");
}

void ANexoraTargetRangeGameMode::SetupScene()
{
	for (int32 i = 1; i <= 5; ++i)
	{
		if (USoundBase* S = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_PunchBlocked_%02d"), i))) HitSounds.Add(S);
		if (USoundBase* W = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_Whoosh_%02d"), i))) Whooshes.Add(W);
	}
	Rig = SpawnProp<ATargetRangeRig>();
}

void ANexoraTargetRangeGameMode::BeginSession()
{
	FRangeConfig C;
	if (bSmoke)
	{
		C.CountdownSeconds = 1.f;
		C.SessionSeconds = 30.f;
		Model.Reset(C, 777);
	}
	else
	{
		const float K = DifficultyFactor();
		C.StartSpeed *= K;
		C.EndSpeed *= K;
		C.StartGap /= K;
		C.EndGap /= K;
		Model.Reset(C, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	}
	Model.Start();
	SmokeTried.Reset();
	bSmokeDecoyTried = false;
}

void ANexoraTargetRangeGameMode::OnMove(ENexoraMove Move)
{
	if (Move == ENexoraMove::PunchLeft || Move == ENexoraMove::PunchRight)
	{
		Model.Punch(Move == ENexoraMove::PunchLeft ? 0 : 1);
	}
}

void ANexoraTargetRangeGameMode::TickSession(float DeltaSeconds)
{
	Model.Tick(DeltaSeconds);
	TArray<FRangeEvent> Events;
	Model.ConsumeEvents(Events);
	for (const FRangeEvent& E : Events)
	{
		switch (E.Type)
		{
		case ERangeEventType::Go: PlayCue(SoundBellStart); break;
		case ERangeEventType::Hit:
			if (HitSounds.Num()) PlayCue(HitSounds[SoundIndex++ % HitSounds.Num()], 0.95f, 0.95f + 0.1f * E.Accuracy);
			if (E.Kind == ETargetKind::Gold) PlayCue(SoundSelect, 0.9f, 1.2f);
			if (Rig) { Rig->Pop(E.TargetId, E.X, true); Rig->FlashFrame(E.Hand, true); }
			Feedback(E.Accuracy >= Model.GetConfig().PerfectAccuracy ? FString::Printf(TEXT("PERFECT  +%d"), E.Points) : FString::Printf(TEXT("+%d"), E.Points),
				E.Kind == ETargetKind::Gold ? FLinearColor(1.f, 0.8f, 0.2f) : FLinearColor(0.3f, 1.f, 0.45f));
			break;
		case ERangeEventType::DecoyHit:
			PlayCue(SoundBack, 1.f, 0.8f);
			if (Rig) { Rig->Pop(E.TargetId, E.X, false); Rig->FlashFrame(E.Hand, false); }
			Feedback(FString::Printf(TEXT("RED ONE!  %d"), E.Points), FLinearColor(1.f, 0.25f, 0.2f));
			break;
		case ERangeEventType::Whiff:
			if (Whooshes.Num()) PlayCue(Whooshes[SoundIndex++ % Whooshes.Num()], 0.6f);
			if (Rig) Rig->FlashFrame(E.Hand, false);
			Feedback(TEXT("NOTHING IN THE FRAME"), FLinearColor(1.f, 0.55f, 0.1f));
			break;
		case ERangeEventType::Finished: PlayCue(SoundBellEnd); break;
		default: break;
		}
	}
	if (Rig)
	{
		const FRangeSnapshot S = Model.MakeSnapshot();
		Rig->Sync(S.Targets, Model.GetConfig().ZoneX, Model.GetConfig().ZoneHalf);
	}
}

void ANexoraTargetRangeGameMode::FillHud(FNexoraDrillHud& Out) const
{
	const FRangeSnapshot S = Model.MakeSnapshot();
	const int32 Secs = FMath::CeilToInt(S.PhaseRemaining);
	Out.Title = TEXT("TARGET RANGE");
	Out.Status = FString::Printf(TEXT("%d:%02d     %d pts     streak %d"), Secs / 60, Secs % 60, S.Score, S.Streak);
	Out.Instructions = TEXT("Punch a disc with the fist on its side while it is inside the glowing frame. Gold scores double. Let the red ones pass!");
	Out.Footer = FString::Printf(TEXT("Hits %d (%d perfect)   accuracy %d%%   red hit %d   missed %d"), S.Hits, S.Perfect,
		FMath::RoundToInt(100.f * S.AverageAccuracy), S.DecoyHits, S.Escaped);
	Out.Hints = TEXT("Q left fist   E right fist   Esc pause   (or the webcam)");
}

void ANexoraTargetRangeGameMode::GetResults(TArray<FText>& OutLines) const
{
	const FRangeSnapshot S = Model.MakeSnapshot();
	OutLines = {
		FText::Format(LOCTEXT("TRScore", "Score   {0}"), S.Score),
		FText::Format(LOCTEXT("TRHits", "Discs hit   {0}   ({1} perfect, {2} gold)   best streak {3}"), S.Hits, S.Perfect, S.GoldHits, S.BestStreak),
		FText::Format(LOCTEXT("TRAcc", "Accuracy   {0}% from the frame centre on average"), FMath::RoundToInt(100.f * S.AverageAccuracy)),
		FText::Format(LOCTEXT("TRMiss", "Missed discs {0}   punches at an empty frame {1}   red discs hit {2}, let through {3}"), S.Escaped, S.Whiffs, S.DecoyHits, S.DecoysAvoided),
	};
}

void ANexoraTargetRangeGameMode::SmokeStep(float DeltaSeconds)
{
	const FRangeSnapshot S = Model.MakeSnapshot();
	if (S.Phase != EDrillPhase::Running)
	{
		return;
	}
	const FRangeConfig& C = Model.GetConfig();
	for (const FRangeTarget& T : S.Targets)
	{
		if (SmokeTried.Contains(T.Id))
		{
			continue;
		}
		for (int32 Hand = 0; Hand < 2; ++Hand)
		{
			if (FMath::Abs(T.X - Model.ZoneCentre(Hand)) > C.ZoneHalf * 0.3f)
			{
				continue;
			}
			// A scripted player: punches every disc near the frame centre, and one red disc on purpose.
			if (T.Kind != ETargetKind::Decoy || !bSmokeDecoyTried)
			{
				bSmokeDecoyTried |= T.Kind == ETargetKind::Decoy;
				SmokeTried.Add(T.Id);
				Move(Hand == 0 ? ENexoraMove::PunchLeft : ENexoraMove::PunchRight);
			}
			break;
		}
	}
}

bool ANexoraTargetRangeGameMode::SmokeWantsShot() const
{
	const FRangeSnapshot S = Model.MakeSnapshot();
	return S.Hits >= 3 && S.Targets.Num() >= 2;
}

FString ANexoraTargetRangeGameMode::SmokeVerdict() const
{
	const FRangeSnapshot S = Model.MakeSnapshot();
	if (S.Hits < 10) return FString::Printf(TEXT("only %d hits"), S.Hits);
	if (S.DecoyHits != 1) return FString::Printf(TEXT("%d red discs hit, expected the one on purpose"), S.DecoyHits);
	if (S.AverageAccuracy < 0.6f) return FString::Printf(TEXT("accuracy %.2f"), S.AverageAccuracy);
	if (S.Score <= 0) return TEXT("no score");
	return FString();
}

FString ANexoraTargetRangeGameMode::SmokeSummary() const
{
	const FRangeSnapshot S = Model.MakeSnapshot();
	return FString::Printf(TEXT("hits=%d perfect=%d gold=%d accuracy=%.2f decoy_hits=%d decoys_avoided=%d escaped=%d whiffs=%d score=%d"),
		S.Hits, S.Perfect, S.GoldHits, S.AverageAccuracy, S.DecoyHits, S.DecoysAvoided, S.Escaped, S.Whiffs, S.Score);
}

#undef LOCTEXT_NAMESPACE
