// Copyright Nexora project. The Reflex Lights board (the pawn, input and HUD are the shared
// drill framework's: Drills/NexoraDrillFramework.h).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Reflex/ReflexDrillModel.h"
#include "NexoraReflexActors.generated.h"

class UStaticMeshComponent;

/**
 * A free-standing reaction-light board, out of reach in front of the player (nothing is ever
 * touched). Five lamps: left and right punch pads, slip arrows at the edges, a guard lamp on
 * top. The lit lamp fades as its answer window runs out; green or red flash on the answer.
 */
UCLASS()
class NEXORADRILLS_API ANexoraReflexBoard : public AActor
{
	GENERATED_BODY()

public:
	ANexoraReflexBoard();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void ShowCue(EReflexCue Cue, float Progress);
	void Flash(bool bGood);
	/** Lamp brightness 0..1 per cue (tests and screenshots). */
	float GetLampLevel(EReflexCue Cue) const;

private:
	UStaticMeshComponent* Lamp(EReflexCue Cue) const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Base;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Post;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Panel;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Frame;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Lamps;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Bezels;

	EReflexCue Cue = EReflexCue::None;
	float Progress = 0.f;
	float FlashLeft = 0.f;
	bool bFlashGood = true;
	float Levels[static_cast<int32>(EReflexCue::Count)] = {};
};
