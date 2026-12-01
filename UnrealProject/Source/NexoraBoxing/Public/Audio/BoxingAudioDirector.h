// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Audio/BoxingAudioDirectorModel.h"
#include "BoxingAudioDirector.generated.h"

class UAudioComponent;
class USoundAttenuation;
class USoundBase;
class USoundClass;
class USoundMix;
class UBoxingCombatSubsystem;

struct NEXORABOXING_API FBoxingAudioStats
{
	int32 CuesPlayed = 0;
	int32 CuesMissing = 0;
	int32 DuckPushes = 0;
	int32 DuckPops = 0;
	int32 UiSounds = 0;
	bool bMusicLoaded = false;
	bool bAmbienceLoaded = false;
	bool bMixLoaded = false;
	int32 VariantsLoaded = 0;
};

/**
 * The fight's sound (Phase I): gym ambience, training and fight music crossfaded by the
 * session state, combat effects with variation (at the opponent, or close to the player),
 * the bell, UI sounds, the dialogue duck, and the player's volume settings applied through
 * the SCM_Settings mix on the SC_* sound classes. Decisions come from
 * FBoxingAudioDirectorModel (unit-tested); this class only plays them.
 */
UCLASS()
class NEXORABOXING_API UBoxingAudioDirector : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return true; }

	/** Menu sounds: "move", "select", "back". */
	void PlayUi(const TCHAR* Which);
	/** Applies the volume settings now (also called when settings change). */
	void ApplyVolumes();

	const FBoxingAudioStats& GetStats() const { return Stats; }
	const FBoxingAudioDirectorModel& GetModel() const { return Model; }

private:
	UFUNCTION()
	void HandleCombatEvent(const FBoxingCombatEvent& Event);
	void LoadAssets();
	void PlayRequests();
	UAudioComponent* StartLoop(USoundBase* Sound, float Volume);

	FBoxingAudioDirectorModel Model;
	FBoxingAudioStats Stats;
	TWeakObjectPtr<UBoxingCombatSubsystem> Combat;
	FDelegateHandle SettingsHandle;

	/** Variants per cue (plain pointers; LoadedSounds keeps them referenced for the GC). */
	TArray<USoundBase*> CueSounds[static_cast<int32>(EBoxingCue::Count)];
	UPROPERTY(Transient) TArray<TObjectPtr<USoundBase>> LoadedSounds;
	UPROPERTY(Transient) TObjectPtr<USoundBase> MusicCalm;
	UPROPERTY(Transient) TObjectPtr<USoundBase> MusicFight;
	UPROPERTY(Transient) TObjectPtr<USoundBase> Ambience;
	UPROPERTY(Transient) TObjectPtr<USoundMix> SettingsMix;
	UPROPERTY(Transient) TObjectPtr<USoundMix> DuckMix;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<USoundClass>> Classes;
	UPROPERTY(Transient) TObjectPtr<USoundAttenuation> RingAttenuation;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> CalmComponent;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> FightComponent;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> AmbienceComponent;
	bool bSettingsMixPushed = false;
	bool bDuckPushed = false;
	/** Last music levels written by -NexoraCueLog (calm x10, fight x10, ducking). */
	FIntVector LoggedMusicLevels = FIntVector(-1, -1, -1);
};
