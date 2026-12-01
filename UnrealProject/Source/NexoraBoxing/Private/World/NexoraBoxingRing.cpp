// Copyright Nexora project.
#include "World/NexoraBoxingRing.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Visual/NexoraShapeKit.h"

using namespace NexoraShapes;

ANexoraBoxingRing::ANexoraBoxingRing()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	SetRootComponent(Root);

	Platform = CreatePart(this, Root, TEXT("Platform"), EShape::Cube);
	Canvas = CreatePart(this, Root, TEXT("Canvas"), EShape::Cube);
	// The canvas and platform are walkable/traceable (pawn floor snap, future footwork).
	Platform->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Canvas->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	CenterLogo = CreatePart(this, Root, TEXT("CenterLogo"), EShape::Cylinder, false);
	for (int32 i = 0; i < 4; ++i)
	{
		Posts.Add(CreatePart(this, Root, *FString::Printf(TEXT("Post%d"), i), EShape::Cylinder));
		Pads.Add(CreatePart(this, Root, *FString::Printf(TEXT("Pad%d"), i), EShape::Cube));
		for (int32 Tier = 0; Tier < RopeTiers; ++Tier)
		{
			Ropes.Add(CreatePart(this, Root, *FString::Printf(TEXT("Rope%d_%d"), i, Tier), EShape::Cylinder, false));
		}
	}
	for (int32 i = 0; i < 2; ++i)
	{
		Steps.Add(CreatePart(this, Root, *FString::Printf(TEXT("Step%d"), i), EShape::Cube));
	}
}

void ANexoraBoxingRing::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	BuildLayout(true);
}

void ANexoraBoxingRing::BeginPlay()
{
	Super::BeginPlay();
	BuildLayout(false); // dynamic materials are transient: re-apply them, keep the saved transforms
}

void ANexoraBoxingRing::BuildLayout(bool bPlace)
{
	// bPlace=false only refreshes materials (parts may have Static mobility at runtime).
	const float Half = RingSize * 0.5f;
	const float Outer = Half + ApronWidth;
	const float Top = PlatformHeight + CanvasThickness;

	if (bPlace) PlaceBox(Platform, FVector(0, 0, PlatformHeight * 0.5f), FVector(Outer * 2.f, Outer * 2.f, PlatformHeight));
	ApplySurface(Platform, SkirtColor, 0.85f);

	if (bPlace) PlaceBox(Canvas, FVector(0, 0, PlatformHeight + CanvasThickness * 0.5f), FVector(Outer * 2.f - 2.f, Outer * 2.f - 2.f, CanvasThickness));
	ApplySurface(Canvas, CanvasColor, 0.9f);

	// Flat disc in the middle of the canvas, a placeholder for the Nexora logo decal.
	if (bPlace) PlaceBox(CenterLogo, FVector(0, 0, Top + 0.2f), FVector(160.f, 160.f, 0.4f));
	ApplySurface(CenterLogo, FLinearColor(0.02f, 0.25f, 0.45f), 0.7f, 0.f, FLinearColor(0.f, 0.02f, 0.05f));

	// Corners in order +X+Y, -X+Y, -X-Y, +X-Y. Corner 0 is red, corner 2 blue, others neutral.
	const FVector2D Corner[4] = { { Half, Half }, { -Half, Half }, { -Half, -Half }, { Half, -Half } };
	const FLinearColor PadColor[4] = { RedCornerColor, NeutralCornerColor, BlueCornerColor, NeutralCornerColor };
	const float RopeHeights[RopeTiers] = { 0.26f, 0.48f, 0.70f, 0.92f };

	for (int32 i = 0; i < 4; ++i)
	{
		const FVector Base(Corner[i].X, Corner[i].Y, Top);
		if (bPlace) PlaceBox(Posts[i], Base + FVector(0, 0, PostHeight * 0.5f), FVector(12.f, 12.f, PostHeight));
		ApplySurface(Posts[i], FLinearColor(0.55f, 0.56f, 0.58f), 0.3f, 1.f);

		// Turnbuckle cover facing the ring centre.
		const FVector Inward = FVector(-Corner[i].X, -Corner[i].Y, 0).GetSafeNormal();
		if (bPlace) PlaceBox(Pads[i], Base + Inward * 12.f + FVector(0, 0, PostHeight * 0.55f), FVector(22.f, 22.f, PostHeight * 0.85f),
			Inward.Rotation());
		ApplySurface(Pads[i], PadColor[i], 0.55f);

		const FVector2D Next = Corner[(i + 1) % 4];
		for (int32 Tier = 0; Tier < RopeTiers; ++Tier)
		{
			const float Z = Top + PostHeight * RopeHeights[Tier];
			UStaticMeshComponent* Rope = Ropes[i * RopeTiers + Tier];
			if (bPlace) PlaceRod(Rope, FVector(Corner[i].X, Corner[i].Y, Z), FVector(Next.X, Next.Y, Z), 4.f);
			ApplySurface(Rope, Tier == RopeTiers - 1 ? RedCornerColor : RopeColor, 0.45f);
		}
	}

	// Steps up to the apron at the neutral corner (-X, +Y side).
	for (int32 i = 0; i < Steps.Num(); ++i)
	{
		// Step i (0 = lowest) is a block from the platform edge outwards; lower blocks reach further.
		const float StepTop = PlatformHeight * (i + 1) / (Steps.Num() + 1);
		const float Depth = 30.f * (Steps.Num() - i);
		if (bPlace) PlaceBox(Steps[i], FVector(-Half * 0.6f, Outer + Depth * 0.5f, StepTop * 0.5f), FVector(80.f, Depth, StepTop));
		ApplySurface(Steps[i], FLinearColor(0.15f, 0.15f, 0.16f), 0.8f);
	}
}
