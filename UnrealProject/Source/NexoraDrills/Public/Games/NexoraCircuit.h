// Copyright Nexora project. "Training Circuit": the rig (heavy bag, station board) and the game mode.
#pragma once

#include "CoreMinimal.h"
#include "Drills/NexoraDrillFramework.h"
#include "GameFramework/Actor.h"
#include "Games/CircuitModel.h"
#include "NexoraCircuit.generated.h"

class UStaticMeshComponent;
class USoundBase;

/** A heavy bag hanging in front (it swings when punched) and a station board with four medal lamps and a counter light. */
UCLASS()
class NEXORADRILLS_API ACircuitRig : public AActor
{
	GENERATED_BODY()

public:
	ACircuitRig();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void Hit(int32 Hand, float Strength);
	void ShowState(const FCircuitSnapshot& S);

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mount;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Chain;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Bag;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BagTop;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BagBand;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Board;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> StationLamps;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> CueLamp;

	float Clock = 0.f;
	/** Bag swing (degrees) and its speed: pitch away from the player, roll sideways. */
	FVector2D Swing = FVector2D::ZeroVector;
	FVector2D SwingSpeed = FVector2D::ZeroVector;
	FCircuitSnapshot Shown;
};

/** "Training Circuit" (timed challenge). Smoke test: four 8 s stations, a scripted player working each one, with deliberate mistakes. */
UCLASS()
class NEXORADRILLS_API ANexoraCircuitGameMode : public ANexoraDrillGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraCircuitGameMode();
	virtual void FillHud(FNexoraDrillHud& Out) const override;

protected:
	virtual void SetupScene() override;
	virtual void BeginSession() override;
	virtual void OnMove(ENexoraMove Move) override;
	virtual void OnGuard(bool bUp) override { Model.SetGuard(bUp); }
	virtual void TickSession(float DeltaSeconds) override;
	virtual EDrillPhase GetPhase() const override;
	virtual float GetPhaseRemaining() const override { return Model.MakeSnapshot().StepRemaining; }
	virtual void SetSessionPaused(bool bPaused) override { Model.SetPaused(bPaused); }
	virtual void GetResults(TArray<FText>& OutLines) const override;
	virtual void PlaceCharacter(AActor* Character) override { PlaceCharacterAt(Character, 240.f, -150.f); }
	virtual void SmokeStep(float DeltaSeconds) override;
	virtual bool SmokeWantsShot() const override;
	virtual FString SmokeVerdict() const override;
	virtual FString SmokeSummary() const override;

private:
	FCircuitModel Model;
	UPROPERTY(Transient) TObjectPtr<ACircuitRig> Rig;
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> BagSounds;
	int32 SoundIndex = 0;
	int32 StationsEnded = 0;
	float SmokeClock = 0.f;
	int32 SmokeHand = 0;
	int32 SmokeSlip = 1;
	ECircuitStation SmokeStation = ECircuitStation::Count;
	bool bSmokeMistakeDone = false;
};
