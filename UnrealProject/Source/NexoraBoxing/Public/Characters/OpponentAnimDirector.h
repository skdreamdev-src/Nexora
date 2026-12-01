// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Characters/BoxerAnimMixer.h"
#include "Combat/BoxingCombatTypes.h"

/**
 * Chooses what the opponent's body does from the combat model (engine independent, unit tested).
 *
 *  - Base loop from the session phase and opponent state: Idle (fighting / countdown), Guard,
 *    Stunned, Rest (breaks and between sessions).
 *  - Strikes: each wind-up picks a clip (left hand: jab or hook; right hand: cross or
 *    uppercut) and drives it at the time that matches the combat model's progress:
 *    WindUp -> [0, StrikeStart], Striking -> [StrikeStart, StrikeEnd], Recovering -> [StrikeEnd, end].
 *    A wind-up interrupted by a counter (no Striking phase) fades out instead of punching.
 *  - Reactions from combat events: landed punches snap the head away from the punching hand
 *    (every fourth one is a body shot for variety), blocked punches shake the guard,
 *    guard breaks stagger.
 * Paused fights freeze the body. The attacking hand and a 0..1 telegraph glow are exposed
 * for the glove material.
 */
class NEXORABOXING_API FOpponentAnimDirector
{
public:
	explicit FOpponentAnimDirector(int32 Seed = 1);

	/** Queue a combat event; it is applied by the next Update. */
	void OnCombatEvent(const FBoxingCombatEvent& Event);

	void Update(const FBoxingCombatSnapshot& Snapshot, float DeltaSeconds, FBoxerAnimMixer& Mixer);

	EBoxerClip GetCurrentAttack() const { return Attack; }
	/** Hand of the current (or last) attack. */
	EBoxingHand GetAttackHand() const { return AttackHand; }
	/** 0..1 glow for the attacking glove: grows through the wind-up, flashes on the strike. */
	float GetTelegraph() const { return Telegraph; }

	static EBoxerClip ReactionForLandedPunch(EBoxingHand PlayerHand, int32 LandedCount);

private:
	void StartAttack();

	FRandomStream Random;
	TArray<FBoxingCombatEvent> Pending;
	EBoxerClip Attack = EBoxerClip::Count;
	EBoxingHand AttackHand = EBoxingHand::Left;
	bool bStruck = false;
	int32 Landed = 0;
	float Telegraph = 0.f;
};
