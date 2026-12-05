// Copyright Nexora project. The player's settings, saved in GameUserSettings.ini.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "NexoraUserSettings.generated.h"

UENUM(BlueprintType)
enum class ENexoraDifficulty : uint8
{
	Easy,
	Normal,
	Hard
};

DECLARE_MULTICAST_DELEGATE(FOnNexoraSettingsChanged);

/**
 * Settings shared by every Nexora game: audio levels, microphone and voice, accessibility,
 * gameplay and safety. Privacy-first defaults: the microphone stays off until the player
 * agrees. Systems read them through Get() and listen to OnChanged().
 */
UCLASS(Config = GameUserSettings, ConfigDoNotCheckDefaults)
class NEXORACORE_API UNexoraUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	static UNexoraUserSettings* Get();
	static FOnNexoraSettingsChanged& OnChanged();

	/** Clamps every value, saves to disk and notifies listeners. */
	void SaveAndApply();
	void ClampValues();
	/** Back to the defaults (keeps the safety and microphone answers). */
	void ResetNexoraDefaults();

	virtual void SetToDefaults() override;
	virtual void LoadSettings(bool bForceReload = false) override;

	/** Copies every Nexora setting (not the engine's video settings) from another object. */
	void CopyNexoraSettingsFrom(const UNexoraUserSettings& Other);

	/** Bumped when defaults change incompatibly; an older file is reset to the defaults.
	 *  4: "Arms and head follow you" switched off in an earlier version kept the arms still while the
	 *  camera figure moved; everybody starts again with it on. */
	static constexpr int32 CurrentNexoraVersion = 4;
	UPROPERTY(Config) int32 NexoraSettingsVersion = 0;

	// ----- Audio (0..1 linear)
	UPROPERTY(Config) float MasterVolume = 1.f;
	UPROPERTY(Config) float MusicVolume = 0.6f;
	UPROPERTY(Config) float AmbienceVolume = 0.8f;
	UPROPERTY(Config) float DialogueVolume = 1.f;
	UPROPERTY(Config) float EffectsVolume = 0.9f;
	UPROPERTY(Config) float UiVolume = 0.7f;

	// ----- Voice and microphone
	UPROPERTY(Config) bool bMicrophoneEnabled = false;
	/** The first-run question about the microphone was answered. */
	UPROPERTY(Config) bool bMicrophoneAsked = false;
	UPROPERTY(Config) bool bPushToTalk = false;
	UPROPERTY(Config) FString InputDevice;
	/** Synthesized/recorded opponent voice (off: subtitles only). */
	UPROPERTY(Config) bool bOpponentVoice = true;
	/** Model-generated replies (off: scripted lines only). */
	UPROPERTY(Config) bool bAiDialogue = true;

	// ----- Accessibility and comfort
	UPROPERTY(Config) bool bSubtitles = true;
	UPROPERTY(Config) float SubtitleScale = 1.f;
	/** No red full-screen flash when hit. */
	UPROPERTY(Config) bool bReduceFlashes = false;
	/** Brighter telegraph glow plus an on-screen arrow for the attacking hand. */
	UPROPERTY(Config) bool bHighContrastTelegraph = false;
	/** Guard key toggles instead of being held. */
	UPROPERTY(Config) bool bToggleGuard = false;
	/** 0..1: camera shake and head movement when hit or slipping. */
	UPROPERTY(Config) float CameraMotionScale = 1.f;

	// ----- Gameplay
	UPROPERTY(Config) ENexoraDifficulty Difficulty = ENexoraDifficulty::Normal;
	UPROPERTY(Config) int32 RoundCount = 3;
	UPROPERTY(Config) int32 RoundSeconds = 90;
	UPROPERTY(Config) bool bWebcamTracking = true;

	// ----- Camera
	/** The virtual arms and head follow the player (off: moves only). */
	UPROPERTY(Config) bool bFollowArms = true;
	/** The camera delivers a mirrored picture: swap left and right. */
	UPROPERTY(Config) bool bSwapCameraSides = false;
	/** The small stick figure of the player on the HUD. */
	UPROPERTY(Config) bool bShowCameraFigure = true;

	// ----- Graphics
	/** -1: automatic (UNexoraGraphicsSubsystem), else 0 low .. 3 ultra. */
	UPROPERTY(Config) int32 GraphicsQuality = -1;
	/** The level the automatic mode settled on (-1: not measured yet). */
	UPROPERTY(Config) int32 AutoGraphicsLevel = -1;

	// ----- Safety
	UPROPERTY(Config) bool bSafetyAcknowledged = false;

	static const TCHAR* DifficultyName(ENexoraDifficulty D);
};
