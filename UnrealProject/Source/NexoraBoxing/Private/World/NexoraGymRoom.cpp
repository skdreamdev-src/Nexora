// Copyright Nexora project.
#include "World/NexoraGymRoom.h"

#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Visual/NexoraShapeKit.h"

using namespace NexoraShapes;

ANexoraGymRoom::ANexoraGymRoom()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	SetRootComponent(Root);

	Floor = CreatePart(this, Root, TEXT("Floor"), EShape::Cube);
	Floor->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Ceiling = CreatePart(this, Root, TEXT("Ceiling"), EShape::Cube);
	for (int32 i = 0; i < 4; ++i)
	{
		Walls.Add(CreatePart(this, Root, *FString::Printf(TEXT("Wall%d"), i), EShape::Cube));
		Stripes.Add(CreatePart(this, Root, *FString::Printf(TEXT("Stripe%d"), i), EShape::Cube, false));
	}
	for (int32 i = 0; i < NumBags; ++i)
	{
		Bags.Add(CreatePart(this, Root, *FString::Printf(TEXT("Bag%d"), i), EShape::Cylinder));
		BagChains.Add(CreatePart(this, Root, *FString::Printf(TEXT("BagChain%d"), i), EShape::Cylinder, false));
	}
	for (int32 i = 0; i < 2; ++i)
	{
		Benches.Add(CreatePart(this, Root, *FString::Printf(TEXT("Bench%d"), i), EShape::Cube));
	}
	for (int32 i = 0; i < NumFills; ++i)
	{
		Fixtures.Add(CreatePart(this, Root, *FString::Printf(TEXT("Fixture%d"), i), EShape::Cube, false));
		UPointLightComponent* Fill = CreateDefaultSubobject<UPointLightComponent>(*FString::Printf(TEXT("FillLight%d"), i));
		Fill->SetupAttachment(Root);
		Fill->SetCastShadows(false); // only the ring light casts shadows (integrated-GPU budget)
		FillLights.Add(Fill);
	}

	RingLightHousing = CreatePart(this, Root, TEXT("RingLightHousing"), EShape::Cube, false);
	RingLight = CreateDefaultSubobject<URectLightComponent>(TEXT("RingLight"));
	RingLight->SetupAttachment(Root);
	RingLight->SetCastShadows(true);
}

void ANexoraGymRoom::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	BuildLayout(true);
}

void ANexoraGymRoom::BeginPlay()
{
	Super::BeginPlay();
	BuildLayout(false);
}

void ANexoraGymRoom::BuildLayout(bool bPlace)
{
	const float HX = RoomLength * 0.5f;
	const float HY = RoomWidth * 0.5f;
	const float H = RoomHeight;
	constexpr float Wall = 20.f;

	if (bPlace)
	{
		PlaceBox(Floor, FVector(0, 0, -5.f), FVector(RoomLength, RoomWidth, 10.f));
		PlaceBox(Ceiling, FVector(0, 0, H + 10.f), FVector(RoomLength, RoomWidth, 20.f));
		PlaceBox(Walls[0], FVector(HX + Wall * 0.5f, 0, H * 0.5f), FVector(Wall, RoomWidth + Wall * 2.f, H));
		PlaceBox(Walls[1], FVector(-HX - Wall * 0.5f, 0, H * 0.5f), FVector(Wall, RoomWidth + Wall * 2.f, H));
		PlaceBox(Walls[2], FVector(0, HY + Wall * 0.5f, H * 0.5f), FVector(RoomLength, Wall, H));
		PlaceBox(Walls[3], FVector(0, -HY - Wall * 0.5f, H * 0.5f), FVector(RoomLength, Wall, H));
		// Accent band at hand height, slightly proud of each wall.
		PlaceBox(Stripes[0], FVector(HX - 1.f, 0, 120.f), FVector(2.f, RoomWidth, 40.f));
		PlaceBox(Stripes[1], FVector(-HX + 1.f, 0, 120.f), FVector(2.f, RoomWidth, 40.f));
		PlaceBox(Stripes[2], FVector(0, HY - 1.f, 120.f), FVector(RoomLength, 2.f, 40.f));
		PlaceBox(Stripes[3], FVector(0, -HY + 1.f, 120.f), FVector(RoomLength, 2.f, 40.f));
	}
	ApplySurface(Floor, FloorColor, 0.55f);
	ApplySurface(Ceiling, FLinearColor(0.02f, 0.02f, 0.022f), 0.95f);
	for (UStaticMeshComponent* W : Walls)
	{
		ApplySurface(W, WallColor, 0.92f);
	}
	for (UStaticMeshComponent* S : Stripes)
	{
		ApplySurface(S, AccentColor, 0.6f);
	}

	// Heavy bags hang along the +Y wall, benches along the -Y wall.
	for (int32 i = 0; i < NumBags; ++i)
	{
		const float X = (i - (NumBags - 1) * 0.5f) * 320.f;
		const FVector Top(X, HY - 220.f, H);
		if (bPlace)
		{
			PlaceBox(Bags[i], FVector(Top.X, Top.Y, 110.f), FVector(38.f, 38.f, 110.f));
			PlaceRod(BagChains[i], FVector(Top.X, Top.Y, 165.f), Top, 2.5f);
		}
		ApplySurface(Bags[i], FLinearColor(0.12f, 0.02f, 0.02f), 0.45f);
		ApplySurface(BagChains[i], FLinearColor(0.5f, 0.5f, 0.5f), 0.35f, 1.f);
	}
	for (int32 i = 0; i < Benches.Num(); ++i)
	{
		if (bPlace)
		{
			PlaceBox(Benches[i], FVector((i ? 1.f : -1.f) * 450.f, -HY + 90.f, 22.f), FVector(180.f, 45.f, 44.f));
		}
		ApplySurface(Benches[i], FLinearColor(0.05f, 0.05f, 0.055f), 0.5f);
	}

	// Lights: one shadowed rect light over the ring plus four unshadowed fills.
	if (bPlace)
	{
		PlaceBox(RingLightHousing, FVector(0, 0, H - 30.f), FVector(420.f, 420.f, 12.f));
		RingLight->SetRelativeLocation(FVector(0, 0, H - 40.f));
		RingLight->SetRelativeRotation(FRotator(-90.f, 0, 0));
		RingLight->SetIntensityUnits(ELightUnits::Candelas);
		RingLight->SetIntensity(RingLightCandelas);
		RingLight->SetSourceWidth(400.f);
		RingLight->SetSourceHeight(400.f);
		RingLight->SetAttenuationRadius(2000.f);
		RingLight->SetBarnDoorAngle(35.f);
		RingLight->SetBarnDoorLength(40.f);
		RingLight->SetLightColor(FLinearColor(1.f, 0.96f, 0.9f));
	}
	ApplySurface(RingLightHousing, FLinearColor(0.02f, 0.02f, 0.02f), 0.4f, 0.8f);

	for (int32 i = 0; i < NumFills; ++i)
	{
		const FVector P((i % 2 ? 1.f : -1.f) * HX * 0.55f, (i / 2 ? 1.f : -1.f) * HY * 0.55f, H - 15.f);
		if (bPlace)
		{
			PlaceBox(Fixtures[i], P + FVector(0, 0, 5.f), FVector(240.f, 30.f, 6.f));
			FillLights[i]->SetRelativeLocation(P - FVector(0, 0, 30.f));
			FillLights[i]->SetIntensityUnits(ELightUnits::Candelas);
			FillLights[i]->SetIntensity(FillLightCandelas);
			FillLights[i]->SetAttenuationRadius(1800.f);
			FillLights[i]->SetSourceLength(200.f);
			FillLights[i]->SetLightColor(FLinearColor(0.85f, 0.9f, 1.f));
		}
		ApplySurface(Fixtures[i], FLinearColor(0.8f, 0.8f, 0.8f), 0.5f, 0.f, FLinearColor(6.f, 6.2f, 6.5f));
	}
}
