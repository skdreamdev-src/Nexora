// Copyright Nexora project.
#include "Settings/NexoraUserSettings.h"

#include "Engine/Engine.h"
#include "NexoraLog.h"

UNexoraUserSettings* UNexoraUserSettings::Get()
{
	return GEngine ? Cast<UNexoraUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

FOnNexoraSettingsChanged& UNexoraUserSettings::OnChanged()
{
	static FOnNexoraSettingsChanged Delegate;
	return Delegate;
}

void UNexoraUserSettings::ClampValues()
{
	auto Unit = [](float& V) { V = FMath::IsFinite(V) ? FMath::Clamp(V, 0.f, 1.f) : 1.f; };
	Unit(MasterVolume);
	Unit(MusicVolume);
	Unit(AmbienceVolume);
	Unit(DialogueVolume);
	Unit(EffectsVolume);
	Unit(UiVolume);
	Unit(CameraMotionScale);
	SubtitleScale = FMath::IsFinite(SubtitleScale) ? FMath::Clamp(SubtitleScale, 0.75f, 2.f) : 1.f;
	RoundCount = FMath::Clamp(RoundCount, 1, 12);
	RoundSeconds = FMath::Clamp(RoundSeconds, 30, 300);
	InputDevice = InputDevice.Left(128);
	GraphicsQuality = FMath::Clamp(GraphicsQuality, -1, 3);
	AutoGraphicsLevel = FMath::Clamp(AutoGraphicsLevel, -1, 3);
	if (static_cast<uint8>(Difficulty) > static_cast<uint8>(ENexoraDifficulty::Hard))
	{
		Difficulty = ENexoraDifficulty::Normal;
	}
}

void UNexoraUserSettings::SaveAndApply()
{
	ClampValues();
	SaveSettings();
	OnChanged().Broadcast();
}

void UNexoraUserSettings::ResetNexoraDefaults()
{
	// Literal defaults (not the class default object, which also loads the saved file).
	MasterVolume = 1.f; MusicVolume = 0.6f; AmbienceVolume = 0.8f; DialogueVolume = 1.f; EffectsVolume = 0.9f; UiVolume = 0.7f;
	bPushToTalk = false; InputDevice.Reset(); bOpponentVoice = true; bAiDialogue = true;
	bSubtitles = true; SubtitleScale = 1.f; bReduceFlashes = false; bHighContrastTelegraph = false; bToggleGuard = false; CameraMotionScale = 1.f;
	Difficulty = ENexoraDifficulty::Normal; RoundCount = 3; RoundSeconds = 90; bWebcamTracking = true;
	bFollowArms = true; bSwapCameraSides = false; bShowCameraFigure = true; GraphicsQuality = -1; AutoGraphicsLevel = -1;
	// The safety and microphone answers are kept.
}

void UNexoraUserSettings::CopyNexoraSettingsFrom(const UNexoraUserSettings& O)
{
	MasterVolume = O.MasterVolume; MusicVolume = O.MusicVolume; AmbienceVolume = O.AmbienceVolume; DialogueVolume = O.DialogueVolume;
	EffectsVolume = O.EffectsVolume; UiVolume = O.UiVolume; bMicrophoneEnabled = O.bMicrophoneEnabled; bMicrophoneAsked = O.bMicrophoneAsked;
	bPushToTalk = O.bPushToTalk; InputDevice = O.InputDevice; bOpponentVoice = O.bOpponentVoice; bAiDialogue = O.bAiDialogue;
	bSubtitles = O.bSubtitles; SubtitleScale = O.SubtitleScale; bReduceFlashes = O.bReduceFlashes; bHighContrastTelegraph = O.bHighContrastTelegraph;
	bToggleGuard = O.bToggleGuard; CameraMotionScale = O.CameraMotionScale; Difficulty = O.Difficulty; RoundCount = O.RoundCount;
	RoundSeconds = O.RoundSeconds; bWebcamTracking = O.bWebcamTracking; bFollowArms = O.bFollowArms; bSwapCameraSides = O.bSwapCameraSides;
	bShowCameraFigure = O.bShowCameraFigure; GraphicsQuality = O.GraphicsQuality; AutoGraphicsLevel = O.AutoGraphicsLevel; bSafetyAcknowledged = O.bSafetyAcknowledged;
}

void UNexoraUserSettings::LoadSettings(bool bForceReload)
{
	// LoadConfig only sets keys present in the file: clear the version first, so a file without
	// it is recognised as old even when an earlier load in this run already migrated.
	NexoraSettingsVersion = 0;
	Super::LoadSettings(bForceReload);
	const int32 Loaded = NexoraSettingsVersion;
	if (NexoraSettingsVersion != CurrentNexoraVersion)
	{
		ResetNexoraDefaults();
		NexoraSettingsVersion = CurrentNexoraVersion;
	}
	ClampValues();
	UE_LOG(LogNexora, Log, TEXT("Settings: loaded (file version %d%s); microphone %s, voice %s, AI replies %s, interface volume %.0f%%"),
		Loaded, Loaded != CurrentNexoraVersion ? TEXT(", reset to defaults") : TEXT(""), bMicrophoneEnabled ? TEXT("on") : TEXT("off"),
		bOpponentVoice ? TEXT("on") : TEXT("off"), bAiDialogue ? TEXT("on") : TEXT("off"), UiVolume * 100.f);
}

void UNexoraUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	ResetNexoraDefaults();
}

const TCHAR* UNexoraUserSettings::DifficultyName(ENexoraDifficulty D)
{
	switch (D)
	{
	case ENexoraDifficulty::Easy: return TEXT("Easy");
	case ENexoraDifficulty::Normal: return TEXT("Normal");
	case ENexoraDifficulty::Hard: return TEXT("Hard");
	}
	return TEXT("?");
}
