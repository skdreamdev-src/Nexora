// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NexoraBoxingRing.generated.h"

class UStaticMeshComponent;

/**
 * Boxing ring built from basic shapes (blockout quality, Phase C).
 * Actor origin = centre of the ring at floor level; the canvas top is at GetCanvasHeight().
 */
UCLASS()
class NEXORABOXING_API ANexoraBoxingRing : public AActor
{
	GENERATED_BODY()

public:
	ANexoraBoxingRing();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** Height of the canvas surface above the actor origin, in cm. */
	UFUNCTION(BlueprintPure, Category = "Nexora|Ring")
	float GetCanvasHeight() const { return PlatformHeight + CanvasThickness; }

	/** Distance between opposite corner posts, in cm (about 18 ft by default). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring", meta = (ClampMin = "300", ClampMax = "800"))
	float RingSize = 550.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring", meta = (ClampMin = "20", ClampMax = "150"))
	float PlatformHeight = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring", meta = (ClampMin = "0", ClampMax = "120"))
	float ApronWidth = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring", meta = (ClampMin = "100", ClampMax = "200"))
	float PostHeight = 155.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring|Colours")
	FLinearColor CanvasColor = FLinearColor(0.10f, 0.13f, 0.20f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring|Colours")
	FLinearColor SkirtColor = FLinearColor(0.02f, 0.02f, 0.03f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring|Colours")
	FLinearColor RopeColor = FLinearColor(0.80f, 0.80f, 0.78f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring|Colours")
	FLinearColor RedCornerColor = FLinearColor(0.55f, 0.03f, 0.03f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring|Colours")
	FLinearColor BlueCornerColor = FLinearColor(0.02f, 0.10f, 0.50f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ring|Colours")
	FLinearColor NeutralCornerColor = FLinearColor(0.70f, 0.70f, 0.70f);

private:
	void BuildLayout(bool bPlace);

	static constexpr int32 RopeTiers = 4;
	static constexpr float CanvasThickness = 4.f;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TObjectPtr<UStaticMeshComponent> Platform;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TObjectPtr<UStaticMeshComponent> Canvas;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TObjectPtr<UStaticMeshComponent> CenterLogo;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TArray<TObjectPtr<UStaticMeshComponent>> Posts;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TArray<TObjectPtr<UStaticMeshComponent>> Pads;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TArray<TObjectPtr<UStaticMeshComponent>> Ropes;

	UPROPERTY(VisibleAnywhere, Category = "Ring")
	TArray<TObjectPtr<UStaticMeshComponent>> Steps;
};
