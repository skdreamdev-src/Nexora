// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NexoraGymRoom.generated.h"

class UStaticMeshComponent;
class URectLightComponent;
class UPointLightComponent;

/**
 * Training gym around the ring: floor, walls, ceiling, heavy bags, benches and
 * lighting. Blockout quality (Phase C); actor origin = room centre at floor level.
 */
UCLASS()
class NEXORABOXING_API ANexoraGymRoom : public AActor
{
	GENERATED_BODY()

public:
	ANexoraGymRoom();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Room", meta = (ClampMin = "1000"))
	float RoomLength = 2400.f; // along X

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Room", meta = (ClampMin = "1000"))
	float RoomWidth = 2000.f; // along Y

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Room", meta = (ClampMin = "350"))
	float RoomHeight = 650.f;

	/** Luminous intensity of the light over the ring, in candelas. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin = "0"))
	float RingLightCandelas = 8000.f;

	/** Luminous intensity of each ceiling fill light, in candelas. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin = "0"))
	float FillLightCandelas = 2500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Room|Colours")
	FLinearColor FloorColor = FLinearColor(0.045f, 0.040f, 0.036f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Room|Colours")
	FLinearColor WallColor = FLinearColor(0.20f, 0.20f, 0.21f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Room|Colours")
	FLinearColor AccentColor = FLinearColor(0.45f, 0.02f, 0.02f);

private:
	void BuildLayout(bool bPlace);

	static constexpr int32 NumBags = 3;
	static constexpr int32 NumFills = 4;

	UPROPERTY(VisibleAnywhere, Category = "Room") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Room") TObjectPtr<UStaticMeshComponent> Floor;
	UPROPERTY(VisibleAnywhere, Category = "Room") TObjectPtr<UStaticMeshComponent> Ceiling;
	UPROPERTY(VisibleAnywhere, Category = "Room") TArray<TObjectPtr<UStaticMeshComponent>> Walls;
	UPROPERTY(VisibleAnywhere, Category = "Room") TArray<TObjectPtr<UStaticMeshComponent>> Stripes;
	UPROPERTY(VisibleAnywhere, Category = "Room") TArray<TObjectPtr<UStaticMeshComponent>> Bags;
	UPROPERTY(VisibleAnywhere, Category = "Room") TArray<TObjectPtr<UStaticMeshComponent>> BagChains;
	UPROPERTY(VisibleAnywhere, Category = "Room") TArray<TObjectPtr<UStaticMeshComponent>> Benches;
	UPROPERTY(VisibleAnywhere, Category = "Room") TArray<TObjectPtr<UStaticMeshComponent>> Fixtures;
	UPROPERTY(VisibleAnywhere, Category = "Room") TObjectPtr<UStaticMeshComponent> RingLightHousing;
	UPROPERTY(VisibleAnywhere, Category = "Room") TObjectPtr<URectLightComponent> RingLight;
	UPROPERTY(VisibleAnywhere, Category = "Room") TArray<TObjectPtr<UPointLightComponent>> FillLights;
};
