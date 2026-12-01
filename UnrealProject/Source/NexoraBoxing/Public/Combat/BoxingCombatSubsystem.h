// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Combat/BoxingCombatModel.h"
#include "BoxingCombatSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBoxingCombatEvent, const FBoxingCombatEvent&, Event);

/**
 * Owns the fight for a game world. Every input source (keyboard, gamepad,
 * webcam tracking, smoke tests) goes through this one entry point, so combat
 * rules and cooldowns are applied in exactly one place.
 */
UCLASS()
class NEXORABOXING_API UBoxingCombatSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Replaces the rules (e.g. shorter rounds for tests). Resets the fight. */
	void Configure(const FBoxingCombatConfig& InConfig, int32 Seed);

	UFUNCTION(BlueprintCallable, Category = "Nexora|Combat")
	void StartSession();

	UFUNCTION(BlueprintCallable, Category = "Nexora|Combat")
	EBoxingRejectReason ThrowPunch(EBoxingHand Hand);

	UFUNCTION(BlueprintCallable, Category = "Nexora|Combat")
	void SetGuard(bool bActive);

	UFUNCTION(BlueprintCallable, Category = "Nexora|Combat")
	EBoxingRejectReason Dodge(EBoxingDodgeDirection Direction);

	UFUNCTION(BlueprintCallable, Category = "Nexora|Combat")
	void SetCombatPaused(bool bPaused);

	UFUNCTION(BlueprintCallable, Category = "Nexora|Combat")
	void TogglePause();

	UFUNCTION(BlueprintPure, Category = "Nexora|Combat")
	FBoxingCombatSnapshot GetSnapshot() const;

	/** Ends the session early (player request); the results screen follows. */
	UFUNCTION(BlueprintCallable, Category = "Nexora|Combat")
	void FinishSession();

	/** Personality influence on the opponent (clamped to fair ranges by the model). */
	void SetOpponentTactics(const FOpponentTactics& Tactics) { Model.SetTactics(Tactics); }

	/** Broadcast for every combat event, in order, on the game thread. */
	UPROPERTY(BlueprintAssignable, Category = "Nexora|Combat")
	FOnBoxingCombatEvent OnCombatEvent;

	/** Total events broadcast since the world started (smoke tests, debugging). */
	int32 GetEventsBroadcast() const { return EventsBroadcast; }

private:
	void FlushEvents();

	FBoxingCombatModel Model;
	TArray<FBoxingCombatEvent> Scratch;
	int32 EventsBroadcast = 0;
	bool bFlushing = false;
};
