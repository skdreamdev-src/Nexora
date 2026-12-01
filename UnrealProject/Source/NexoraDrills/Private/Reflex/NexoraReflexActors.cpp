// Copyright Nexora project.
#include "Reflex/NexoraReflexActors.h"

#include "Components/StaticMeshComponent.h"
#include "Visual/NexoraShapeKit.h"

using namespace NexoraShapes;

namespace
{
	const FLinearColor PunchLamp(0.2f, 0.85f, 1.f);
	const FLinearColor SlipLamp(1.f, 0.6f, 0.1f);
	const FLinearColor GuardLamp(1.f, 0.15f, 0.12f);
	constexpr float LampNits = 900.f;

	FLinearColor LampColor(EReflexCue Cue)
	{
		return Cue == EReflexCue::Guard ? GuardLamp : (Cue == EReflexCue::SlipLeft || Cue == EReflexCue::SlipRight) ? SlipLamp : PunchLamp;
	}
}

// ---------------------------------------------------------------- board

ANexoraReflexBoard::ANexoraReflexBoard()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Base = CreatePart(this, Root, TEXT("Base"), EShape::Cylinder);
	Post = CreatePart(this, Root, TEXT("Post"), EShape::Cylinder);
	Frame = CreatePart(this, Root, TEXT("Frame"), EShape::Cube);
	Panel = CreatePart(this, Root, TEXT("Panel"), EShape::Cube);
	// Actor +X faces the player. The player's left is the board's +Y.
	PlaceBox(Base, FVector(0, 0, 2.f), FVector(70.f, 70.f, 4.f));
	PlaceRod(Post, FVector(-6.f, 0, 4.f), FVector(-6.f, 0, 112.f), 7.f);
	PlaceBox(Frame, FVector(0, 0, 150.f), FVector(8.f, 132.f, 88.f));
	PlaceBox(Panel, FVector(4.5f, 0, 150.f), FVector(2.f, 124.f, 80.f));
	struct FSpot { EReflexCue Cue; FVector Pos; float Size; };
	const FSpot Spots[] = {
		{ EReflexCue::PunchLeft, FVector(6.f, 28.f, 146.f), 30.f },
		{ EReflexCue::PunchRight, FVector(6.f, -28.f, 146.f), 30.f },
		{ EReflexCue::SlipLeft, FVector(6.f, 53.f, 146.f), 12.f },
		{ EReflexCue::SlipRight, FVector(6.f, -53.f, 146.f), 12.f },
		{ EReflexCue::Guard, FVector(6.f, 0.f, 177.f), 14.f },
	};
	for (const FSpot& S : Spots)
	{
		const FString Name = FString::Printf(TEXT("Lamp%d"), static_cast<int32>(S.Cue));
		UStaticMeshComponent* Bezel = CreatePart(this, Root, *(Name + TEXT("Bezel")), EShape::Cylinder);
		UStaticMeshComponent* L = CreatePart(this, Root, *Name, EShape::Cylinder, false);
		// Discs facing the player: the cylinder's axis along X.
		Bezel->SetRelativeTransform(FTransform(FRotator(90.f, 0, 0), S.Pos - FVector(0.8f, 0, 0), FVector((S.Size + 5.f) / 100.f, (S.Size + 5.f) / 100.f, 0.025f)));
		L->SetRelativeTransform(FTransform(FRotator(90.f, 0, 0), S.Pos, FVector(S.Size / 100.f, S.Size / 100.f, 0.03f)));
		Lamps.Add(L);
		Bezels.Add(Bezel);
	}
}

void ANexoraReflexBoard::BeginPlay()
{
	Super::BeginPlay();
	ApplySurface(Base, FLinearColor(0.03f, 0.03f, 0.035f), 0.4f, 0.8f);
	ApplySurface(Post, FLinearColor(0.55f, 0.56f, 0.58f), 0.3f, 1.f);
	ApplySurface(Frame, FLinearColor(0.08f, 0.085f, 0.09f), 0.35f, 0.9f);
	ApplySurface(Panel, FLinearColor(0.012f, 0.014f, 0.018f), 0.25f, 0.f);
	for (UStaticMeshComponent* B : Bezels)
	{
		ApplySurface(B, FLinearColor(0.6f, 0.62f, 0.64f), 0.25f, 1.f);
	}
	ShowCue(EReflexCue::None, 0.f);
}

UStaticMeshComponent* ANexoraReflexBoard::Lamp(EReflexCue C) const
{
	const int32 I = static_cast<int32>(C) - 1;
	return Lamps.IsValidIndex(I) ? Lamps[I].Get() : nullptr;
}

void ANexoraReflexBoard::ShowCue(EReflexCue InCue, float InProgress)
{
	Cue = InCue;
	Progress = InProgress;
}

void ANexoraReflexBoard::Flash(bool bGood)
{
	FlashLeft = 0.3f;
	bFlashGood = bGood;
}

float ANexoraReflexBoard::GetLampLevel(EReflexCue C) const
{
	return Levels[static_cast<int32>(C)];
}

void ANexoraReflexBoard::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	FlashLeft = FMath::Max(0.f, FlashLeft - DeltaSeconds);
	for (int32 C = 1; C < static_cast<int32>(EReflexCue::Count); ++C)
	{
		const EReflexCue Which = static_cast<EReflexCue>(C);
		UStaticMeshComponent* L = Lamp(Which);
		if (!L)
		{
			continue;
		}
		float Level = 0.f;
		FLinearColor Color = LampColor(Which);
		if (FlashLeft > 0.f)
		{
			// Answer feedback on every lamp: green for right, red for wrong or late.
			Level = FlashLeft / 0.3f;
			Color = bFlashGood ? FLinearColor(0.2f, 1.f, 0.35f) : FLinearColor(1.f, 0.1f, 0.08f);
		}
		else if (Which == Cue)
		{
			// Bright, then dimming as the answer window runs out.
			Level = 1.f - 0.65f * Progress;
		}
		Levels[C] = Level;
		ApplySurface(L, FLinearColor(0.04f, 0.045f, 0.05f), 0.15f, 0.f, Color * (LampNits * Level));
	}
}
