// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Characters/BoxerAnimMixer.h"
#include "Characters/OpponentAnimDirector.h"
#include "Combat/BoxingCombatTypes.h"
#include "Characters/NexoraTalker.h"
#include "NexoraOpponentBoxer.generated.h"

class UStaticMeshComponent;
class USkeletalMesh;
class USkeletalMeshComponent;
class UMaterialInstanceDynamic;
class UBoxingCombatSubsystem;
class UAudioComponent;
class USoundBase;

/**
 * The opponent boxer. Actor origin = between the feet; the boxer faces its +X axis.
 *
 * Character mode (Phase F): the rigged boxer built by BlenderAssets/ (SK_Opponent01) with
 * authored clips, mixed by FBoxerAnimMixer and chosen by FOpponentAnimDirector from the
 * combat state; strikes are time-synced to the combat model and the attacking glove glows
 * during the wind-up.
 * Fallback: if the character or any clip cannot be loaded, the Phase C mannequin made of
 * basic shapes is animated procedurally instead, so the game always runs.
 * Render check: -NexoraForceTelegraph keeps both gloves at full telegraph glow.
 */
UCLASS()
class NEXORABOXING_API ANexoraOpponentBoxer : public AActor, public INexoraTalker
{
	GENERATED_BODY()

public:
	ANexoraOpponentBoxer();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FLinearColor SkinColor = FLinearColor(0.40f, 0.24f, 0.16f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FLinearColor GloveColor = FLinearColor(0.02f, 0.09f, 0.55f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	FLinearColor ShortsColor = FLinearColor(0.03f, 0.05f, 0.25f);

	/** Turn to face the player every frame. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Behaviour")
	bool bFacePlayer = true;

	/** Wind-up telegraph: colour of the attacking glove's glow. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph")
	FLinearColor TelegraphColor = FLinearColor(1.0f, 0.32f, 0.04f);

	/** Glow luminance at full wind-up, in cd/m2: the scene uses physical light units and an
	    EV100 8-10 exposure, so the glow must be hundreds of nits to read next to lit surfaces. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph", meta = (ClampMin = "0"))
	float TelegraphNits = 600.f;

	/** Rigged character mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	TSoftObjectPtr<USkeletalMesh> CharacterMesh;

	/** Clip asset path prefix; the clip name is appended (e.g. ".../A_Opponent01_" + "Jab"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character")
	FString AnimationPathPrefix = TEXT("/Game/Nexora/Characters/Opponent01/Anims/A_Opponent01_");

	/** True when the rigged character is shown (false: shape mannequin fallback). */
	UFUNCTION(BlueprintPure, Category = "Nexora|Opponent")
	bool IsUsingCharacterMesh() const { return bCharacterMode; }

	/** Current animation layers (character mode), for tests and debugging. */
	const TArray<FBoxerAnimLayer>& GetAnimLayers() const { return Layers; }

	// ----- Voice (Phase G): the opponent's lines play from his head, the mouth follows the audio.
	/** Plays a line; Envelope (0..255 at EnvelopeFps) drives the mouth. Stops any line playing. */
	void PlaySpeech(USoundBase* Sound, const TArray<uint8>& Envelope, int32 EnvelopeFps, float Seconds);
	void StopSpeech();
	/** Appends to the line playing (its next sentence arrived): more mouth envelope and time. */
	void ExtendSpeech(const TArray<uint8>& MoreEnvelope, float MoreSeconds);
	bool IsSpeaking() const;
	// INexoraTalker: other games (the quiz) make him speak through this.
	virtual void TalkerSpeak(USoundBase* Sound, const TArray<uint8>& Envelope, int32 EnvelopeFps, float Seconds) override { PlaySpeech(Sound, Envelope, EnvelopeFps, Seconds); }
	virtual bool TalkerIsSpeaking() const override { return IsSpeaking(); }
	/** 0..1 mouth opening right now (also applied to the "MouthOpen" morph target when the mesh has it). */
	float GetMouthOpen() const { return MouthOpen; }
	/** True when the character mesh has the "MouthOpen" morph target (the mouth moves visibly). */
	bool HasMouthShape() const;
	UAudioComponent* GetVoiceComponent() const { return Voice; }

	/** 0..1 telegraph (wind-up glow) and the hand it is on, for HUD accessibility cues. */
	float GetTelegraph() const { return bCharacterMode ? Director.GetTelegraph() : 0.f; }
	EBoxingHand GetTelegraphHand() const { return Director.GetAttackHand(); }

private:
	UFUNCTION()
	void HandleCombatEvent(const FBoxingCombatEvent& Event);

	bool TryEnableCharacter();
	void UpdateCharacter(float DeltaSeconds, const FBoxingCombatSnapshot& Snapshot);
	void ApplyLook(float HitFlash, float WindUpGlow);
	void UpdatePose(float DeltaSeconds, const FBoxingCombatSnapshot& Snapshot);
	void PlaceArm(int32 Side, const FTransform& BodyToActor, const FVector& GloveTarget, float FistRoll);
	FVector PlayerHeadLocal() const;

	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "Voice") TObjectPtr<UAudioComponent> Voice;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> GloveMaterials;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> BodyPivot; // at the pelvis
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Shorts;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Waistband;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Torso;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Chest;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Neck;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<USceneComponent> HeadPivot;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Head;
	UPROPERTY(VisibleAnywhere, Category = "Body") TObjectPtr<UStaticMeshComponent> Hair;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Eyes;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Thighs;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Shins;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Shoes;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> UpperArms;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Forearms;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Gloves;
	UPROPERTY(VisibleAnywhere, Category = "Body") TArray<TObjectPtr<UStaticMeshComponent>> Cuffs;

	TWeakObjectPtr<UBoxingCombatSubsystem> Combat;

	// Animation state
	float Clock = 0.f;
	FVector GloveCurrent[2];
	FVector BodyOffset = FVector::ZeroVector;
	FRotator BodyLean = FRotator::ZeroRotator;
	float HitReact = 0.f;      // 1 on a landed punch, decays
	float HitSide = 1.f;       // which way the head snaps
	float BlockReact = 0.f;
	float StrikeHand = 1.f;    // +1 right hand, -1 left hand for the current attack
	float LastFlash = -1.f;
	float LastGlow = -1.f;

	// Character mode
	bool bCharacterMode = false;
	FBoxerAnimMixer Mixer;
	FOpponentAnimDirector Director;
	TArray<FBoxerAnimLayer> Layers;
	float LastTelegraph = -1.f;
	bool bLoggedTelegraph = false;

	// Speech
	void UpdateMouth(float DeltaSeconds);
	TArray<uint8> SpeechEnvelope;
	int32 SpeechFps = 30;
	double SpeechStart = -1.0;
	float SpeechSeconds = 0.f;
	float MouthOpen = 0.f;
	bool bHasMouthMorph = false;
};
