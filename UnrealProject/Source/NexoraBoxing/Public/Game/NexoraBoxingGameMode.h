// Copyright Nexora project.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Settings/NexoraUserSettings.h"
#include "NexoraBoxingGameMode.generated.h"

/**
 * Boxing training session. Starts the fight when play begins.
 *
 * Launch smoke test: run the game with -NexoraSmokeTest. The mode then plays a short
 * scripted fight through the same combat entry points the input uses, takes a
 * screenshot, logs "NEXORA_SMOKE_TEST result=PASS|FAIL ..." and exits with code 0/1.
 *
 * Tracking smoke test: -NexoraTrackingSmoke (driven by Scripts/run_tracking_smoke_test.ps1).
 * No scripted input: the fight is played by the real Python tracker over UDP. The mode
 * logs "NEXORA_TRACKING_SMOKE ready" once the round runs; the script then streams one
 * synthetic session, pauses longer than the 2 s connection timeout and starts a second
 * session. The mode passes when both sessions reached the fight through
 * UPlayerTrackingSubsystem and the controller, with nothing rejected.
 *
 * UI smoke test: -NexoraUiSmoke. Drives the real menus with simulated key presses: first-run
 * safety screen, hub, a settings change (saved and applied), calibration, controls, starting
 * the fight from the hub, pause and resume, early end, results, back to the hub. Screenshots of
 * each screen go to Saved/Smoke/NexoraUi_<screen>.png. The player's settings are restored.
 *
 * Audio check: -NexoraRecordAudio with -NexoraSmokeTest records the game's mixed output to
 * Saved/Smoke/NexoraAudioSmoke.wav (Scripts/run_audio_smoke_test.ps1 analyses it).
 *
 * Voice smoke test: -NexoraVoiceSmoke (driven by Scripts/run_voice_smoke_test.ps1). The real
 * voice service speaks scripted phrases into its own speech recognition (no microphone
 * needed); the mode passes when they were understood, commands paused and resumed the
 * fight, model replies were validated and spoken with synthesized voice, recorded lines
 * played, and subtitles were shown.
 */
UCLASS()
class NEXORABOXING_API ANexoraBoxingGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ANexoraBoxingGameMode();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Pauses the fight and shows the pause menu (Esc / P / Start). */
	void ShowPauseMenu();
	/** Starts (or restarts) a session with the player's settings. */
	void StartFight();
	void ShowResults();

private:
	void AutoDetectQualityOnFirstRun();
	void OpenFrontEnd();
	UFUNCTION()
	void HandleCombatEvent(const FBoxingCombatEvent& Event);
	FTimerHandle ResultsTimer;
	void EnsureOpponent();
	void SmokeStep(float Elapsed);
	void FinishSmokeTest();
	void TrackingSmokeStep();
	void FinishTrackingSmokeTest();
	void VoiceSmokeStep();
	void FinishVoiceSmokeTest();
	void UiSmokeStep();
	void FinishUiSmokeTest(const FString& Failure);
	bool UiShot(const FString& Name);
	void ExitSmoke(bool bPass, const TCHAR* Tag);
	void CheckSmokeScene(TArray<FString>& Failures) const;
	void CaptureOpponentStates();
	FString FrameStats() const;

	bool bSmokeTest = false;
	bool bTrackingSmoke = false;
	bool bVoiceSmoke = false;
	bool bUiSmoke = false;
	int32 UiStep = 0;
	double UiStepTime = -1.0;
	double UiShotTime = -1.0;
	TArray<FString> UiShots;
	TArray<FString> UiLog;
	UPROPERTY(Transient) TObjectPtr<UNexoraUserSettings> SavedSettings;
	bool bUiKeySent = false;
	bool bRecordAudio = false;
	float MaxMouthOpen = 0.f;
	bool bRecording = false;
	double VoiceReadyTime = -1.0;
	double VoiceShotTime = -1.0;
	double VoiceDoneTime = -1.0;
	bool bSawPause = false;
	bool bSawResume = false;
	int32 MaxSubtitles = 0;
	double TrackingReadyTime = -1.0;
	double TrackingShotTime = -1.0;
	int32 PunchesAtReconnect = -1;
	float SmokeElapsed = 0.f;
	double FightStartTime = -1.0;
	float FightTime = 0.f;
	int32 SmokeNextAction = 0;
	bool bScreenshotRequested = false;
	double ScreenshotWaitStart = -1.0;
	double ScreenshotTime = -1.0;
	TArray<FString> CapturedStates;
	bool bSmokeFinished = false;
	int32 FrameCount = 0;
	double FrameTimeSum = 0.0;
	float WorstFrame = 0.f;
	double LastTickRealTime = -1.0;
};
