// Copyright Nexora project.
#include "Game/NexoraBoxingGameMode.h"

#include "AI/BoxingDialogueSubsystem.h"
#include "Activities/NexoraActivity.h"
#include "Combat/BoxingDifficulty.h"
#include "Kismet/GameplayStatics.h"
#include "Settings/NexoraUserSettings.h"
#include "TimerManager.h"
#include "UI/NexoraFrontEnd.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Audio/BoxingAudioDirector.h"
#include "Framework/Application/SlateApplication.h"
#include "Characters/NexoraOpponentBoxer.h"
#include "Combat/BoxingCombatSubsystem.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NexoraLog.h"
#include "Player/NexoraBoxerPawn.h"
#include "Player/NexoraBoxingPlayerController.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "UI/NexoraBoxingHUD.h"
#include "UnrealClient.h"
#include "Voice/NexoraVoiceSubsystem.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	/** Scripted inputs for the smoke test: time after the round starts, and what to press. */
	enum class ESmokeAction : uint8 { Left, Right, GuardOn, GuardOff, DodgeLeft, DodgeRight };
	struct FSmokeAction { float Time; ESmokeAction Action; };
	const FSmokeAction SmokeScript[] = {
		{ 0.2f, ESmokeAction::Left }, { 0.5f, ESmokeAction::Right }, { 0.8f, ESmokeAction::Left },
		{ 1.1f, ESmokeAction::Right }, { 1.5f, ESmokeAction::GuardOn }, { 2.6f, ESmokeAction::GuardOff },
		{ 2.9f, ESmokeAction::DodgeLeft }, { 3.3f, ESmokeAction::Left }, { 3.6f, ESmokeAction::Right },
		{ 4.0f, ESmokeAction::DodgeRight }, { 4.4f, ESmokeAction::Left }, { 4.6f, ESmokeAction::Right },
		{ 5.0f, ESmokeAction::Left }, { 5.3f, ESmokeAction::GuardOn },
		// Later punches give the state captures hit reactions to record.
		{ 8.0f, ESmokeAction::GuardOff }, { 8.2f, ESmokeAction::Left }, { 9.0f, ESmokeAction::Right },
		{ 10.4f, ESmokeAction::Left }, { 11.6f, ESmokeAction::Right }, { 13.0f, ESmokeAction::Left },
		{ 14.4f, ESmokeAction::Right }, { 16.0f, ESmokeAction::Left },
	};
	constexpr float SmokeCountdown = 1.0f;
	constexpr float SmokeScreenshotAt = 5.5f; // seconds of fighting
	constexpr float SmokeEndAt = 7.0f;        // seconds of fighting
	constexpr float SmokeCaptureUntil = 24.0f; // keep fighting until every state was captured, at most this long
	constexpr float SmokeTimeout = 90.0f;     // wall-clock seconds; covers first-run shader compiles
	constexpr double TrackingSmokeRunTimeout = 150.0; // seconds after "ready" for both tracker sessions
	constexpr double ShaderWaitLimit = 120.0;         // seconds a screenshot may wait for shader compilation
	constexpr double VoiceSmokeRunTimeout = 180.0;    // seconds after "ready" for the scripted conversation

	/** True when no shaders are compiling (uncooked runs compile new materials on first use,
	    showing the default material meanwhile: screenshots should not capture that). */
	bool ShadersReady()
	{
#if WITH_EDITOR
		return !GShaderCompilingManager || GShaderCompilingManager->GetNumRemainingJobs() == 0;
#else
		return true;
#endif
	}
}

ANexoraBoxingGameMode::ANexoraBoxingGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = ANexoraBoxerPawn::StaticClass();
	PlayerControllerClass = ANexoraBoxingPlayerController::StaticClass();
	HUDClass = ANexoraBoxingHUD::StaticClass();
}

void ANexoraBoxingGameMode::StartPlay()
{
	Super::StartPlay();
	AutoDetectQualityOnFirstRun();
	EnsureOpponent();

	UBoxingCombatSubsystem* Combat = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>();
	if (!Combat)
	{
		UE_LOG(LogNexora, Error, TEXT("UBoxingCombatSubsystem missing in this world."));
		return;
	}
	bTrackingSmoke = FParse::Param(FCommandLine::Get(), TEXT("NexoraTrackingSmoke"));
	bVoiceSmoke = FParse::Param(FCommandLine::Get(), TEXT("NexoraVoiceSmoke"));
	bUiSmoke = FParse::Param(FCommandLine::Get(), TEXT("NexoraUiSmoke"));
	bRecordAudio = FParse::Param(FCommandLine::Get(), TEXT("NexoraRecordAudio"));
	if (bUiSmoke)
	{
		// The real front-end flow, from a "first run": remember the player's settings to restore them.
		if (UNexoraUserSettings* S = UNexoraUserSettings::Get())
		{
			SavedSettings = NewObject<UNexoraUserSettings>(this);
			SavedSettings->CopyNexoraSettingsFrom(*S);
			S->bSafetyAcknowledged = false;
			S->MasterVolume = 1.f;
			S->RoundCount = 1;
			S->RoundSeconds = 30;
		}
		UE_LOG(LogNexora, Display, TEXT("NEXORA_UI_SMOKE started"));
	}
	bSmokeTest = bTrackingSmoke || bVoiceSmoke || FParse::Param(FCommandLine::Get(), TEXT("NexoraSmokeTest"));
	if (bSmokeTest)
	{
		FBoxingCombatConfig Config;
		Config.CountdownSeconds = SmokeCountdown;
		// The tracking run lasts as long as the tracker needs; one long round keeps it in the fight.
		Config.RoundDurationSeconds = (bTrackingSmoke || bVoiceSmoke) ? 600.f : 30.f;
		Config.RoundCount = (bTrackingSmoke || bVoiceSmoke) ? 1 : Config.RoundCount;
		Config.OpponentAttackChance = 0.6f;
		Combat->Configure(Config, 12345);
		UE_LOG(LogNexora, Display, TEXT("%s started"), bTrackingSmoke ? TEXT("NEXORA_TRACKING_SMOKE") : bVoiceSmoke ? TEXT("NEXORA_VOICE_SMOKE") : TEXT("NEXORA_SMOKE_TEST"));
		Combat->StartSession();
		return;
	}
	Combat->OnCombatEvent.AddDynamic(this, &ANexoraBoxingGameMode::HandleCombatEvent);
	// Launched from the hub (?activity=Boxing): fight straight away. Otherwise (first start,
	// ?hub): the gym is the backdrop of the hub, and the first run asks about safety first.
	if (UGameplayStatics::HasOption(OptionsString, TEXT("activity")) && !UGameplayStatics::HasOption(OptionsString, TEXT("hub")))
	{
		StartFight();
	}
	else
	{
		OpenFrontEnd();
	}
}

void ANexoraBoxingGameMode::OpenFrontEnd()
{
	UNexoraFrontEndSubsystem* FrontEnd = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (!FrontEnd)
	{
		StartFight();
		return;
	}
	TWeakObjectPtr<ANexoraBoxingGameMode> Self = this;
	FrontEnd->TryStartInPlace = [Self](FName Id)
	{
		if (Id != TEXT("Boxing") || !Self.IsValid()) return false;
		Self->StartFight();
		return true;
	};
	// Test hook: -NexoraHubLaunch=<activity id> picks that entry in the hub, exactly as a player
	// would (Scripts/run_games_smoke_test.ps1 starts each game this way).
	FString HubLaunch;
	if (FParse::Value(FCommandLine::Get(), TEXT("NexoraHubLaunch="), HubLaunch))
	{
		FrontEnd->ShowHub();
		FNexoraActivity Activity;
		if (FNexoraActivityRegistry::Find(FName(*HubLaunch), Activity))
		{
			const FString Label = Activity.Title.ToString();
			TWeakObjectPtr<UNexoraFrontEndSubsystem> WeakFront = FrontEnd;
			FTimerHandle Pick;
			GetWorldTimerManager().SetTimer(Pick, FTimerDelegate::CreateWeakLambda(this, [WeakFront, Label]()
			{
				if (WeakFront.IsValid())
				{
					UE_LOG(LogNexora, Display, TEXT("Hub: choosing \"%s\" (test hook)"), *Label);
					WeakFront->Activate(Label);
				}
			}), 2.f, false);
		}
		return;
	}
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	if (S && !S->bSafetyAcknowledged)
	{
		FrontEnd->ShowSafety([FrontEnd]() { FrontEnd->ShowHub(); });
	}
	else
	{
		FrontEnd->ShowHub();
	}
}

void ANexoraBoxingGameMode::StartFight()
{
	UBoxingCombatSubsystem* Combat = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>();
	if (!Combat)
	{
		return;
	}
	if (UNexoraFrontEndSubsystem* FrontEnd = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>())
	{
		FrontEnd->CloseAll();
	}
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	const FBoxingCombatConfig Config = S ? MakeBoxingConfig(S->Difficulty, S->RoundCount, S->RoundSeconds) : FBoxingCombatConfig();
	Combat->Configure(Config, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	Combat->StartSession();
	UE_LOG(LogNexora, Log, TEXT("Fight: %d x %.0f s, difficulty %s"), Config.RoundCount, Config.RoundDurationSeconds,
		S ? UNexoraUserSettings::DifficultyName(S->Difficulty) : TEXT("Normal"));
}

void ANexoraBoxingGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(ResultsTimer);
	if (UNexoraFrontEndSubsystem* FrontEnd = GetGameInstance() ? GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>() : nullptr)
	{
		FrontEnd->CloseAll();
		FrontEnd->CloseChat();
	}
	Super::EndPlay(Reason);
}

void ANexoraBoxingGameMode::HandleCombatEvent(const FBoxingCombatEvent& Event)
{
	if (Event.Type == EBoxingEventType::SessionFinished && !bSmokeTest)
	{
		// Let the final bell and his last line land before the results screen.
		GetWorldTimerManager().SetTimer(ResultsTimer, this, &ANexoraBoxingGameMode::ShowResults, 2.5f, false);
	}
}

void ANexoraBoxingGameMode::ShowPauseMenu()
{
	UBoxingCombatSubsystem* Combat = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>();
	UNexoraFrontEndSubsystem* FrontEnd = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (!Combat || !FrontEnd || FrontEnd->IsOpen())
	{
		return;
	}
	const FBoxingCombatSnapshot S = Combat->GetSnapshot();
	if (S.Phase == EBoxingSessionPhase::NotStarted || S.Phase == EBoxingSessionPhase::Finished)
	{
		FrontEnd->ShowHub();
		return;
	}
	Combat->SetCombatPaused(true);
	TWeakObjectPtr<UBoxingCombatSubsystem> WeakCombat = Combat;
	TWeakObjectPtr<UNexoraFrontEndSubsystem> WeakFront = FrontEnd;
	auto Resume = [WeakCombat, WeakFront]()
	{
		if (WeakFront.IsValid()) WeakFront->CloseAll();
		if (WeakCombat.IsValid()) WeakCombat->SetCombatPaused(false);
	};
	FNexoraMenu M;
	M.Name = TEXT("pause");
	M.Title = NSLOCTEXT("NexoraBoxing", "Paused", "PAUSED");
	M.Subtitle = FText::Format(NSLOCTEXT("NexoraBoxing", "PausedSub", "Round {0} of {1}. Take your time; nothing happens while paused."), S.Round, S.RoundCount);
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Resume", "Resume"), NSLOCTEXT("NexoraBoxing", "ResumeH", "Back to the fight."), FText(), Resume });
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Restart", "Restart the session"), NSLOCTEXT("NexoraBoxing", "RestartH", "From round 1, with your current settings."), FText(), [this]() { StartFight(); } });
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Settings", "Settings"), FText(), FText(), [WeakFront]() { if (WeakFront.IsValid()) WeakFront->ShowSettings(); } });
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Calibration", "Calibration"), FText(), FText(), [WeakFront]() { if (WeakFront.IsValid()) WeakFront->ShowCalibration(); } });
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Controls", "Controls and safety"), FText(), FText(), [WeakFront]() { if (WeakFront.IsValid()) WeakFront->ShowControls(); } });
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Quit", "End the session and return to the hub"), FText(), FText(), [this, WeakCombat, WeakFront]()
	{
		if (WeakCombat.IsValid()) WeakCombat->FinishSession();
		GetWorldTimerManager().ClearTimer(ResultsTimer);
		if (WeakFront.IsValid()) WeakFront->ShowHub();
	} });
	M.OnBack = Resume;
	FrontEnd->ShowMenu(M);
}

void ANexoraBoxingGameMode::ShowResults()
{
	UBoxingCombatSubsystem* Combat = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>();
	UNexoraFrontEndSubsystem* FrontEnd = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (!Combat || !FrontEnd)
	{
		return;
	}
	const FBoxingCombatSnapshot S = Combat->GetSnapshot();
	const float Accuracy = S.PunchesThrown > 0 ? 100.f * S.PunchesLanded / S.PunchesThrown : 0.f;
	const int32 Faced = S.StrikesBlocked + S.StrikesDodged + S.HitsTaken;
	const float Defence = Faced > 0 ? 100.f * (S.StrikesBlocked + S.StrikesDodged) / Faced : 0.f;
	FNexoraMenu M;
	M.Name = TEXT("results");
	M.Title = NSLOCTEXT("NexoraBoxing", "Results", "SESSION RESULTS");
	M.Subtitle = S.bEndedEarly ? NSLOCTEXT("NexoraBoxing", "Early", "Session ended early.") : NSLOCTEXT("NexoraBoxing", "Complete", "All rounds complete. Good work.");
	M.Body = {
		FText::Format(NSLOCTEXT("NexoraBoxing", "RScore", "Score   {0}"), S.Score),
		FText::Format(NSLOCTEXT("NexoraBoxing", "RPunch", "Punches   {0} thrown, {1} landed ({2}%), {3} counters"), S.PunchesThrown, S.PunchesLanded, FMath::RoundToInt(Accuracy), S.CounterHits),
		FText::Format(NSLOCTEXT("NexoraBoxing", "RDef", "Defence   {0} blocked, {1} slipped, {2} taken ({3}% avoided)"), S.StrikesBlocked, S.StrikesDodged, S.HitsTaken, FMath::RoundToInt(Defence)),
		FText::Format(NSLOCTEXT("NexoraBoxing", "RCombo", "Best combination   {0}"), S.BestCombo),
		NSLOCTEXT("NexoraBoxing", "RNote", "Stamina in the game is simulated from the fight; it is not a measurement of your body."),
	};
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Again", "Fight again"), NSLOCTEXT("NexoraBoxing", "AgainH", "A new session with your current settings."), FText(), [this]() { StartFight(); } });
	M.Items.Add({ NSLOCTEXT("NexoraBoxing", "Hub", "Back to the hub"), FText(), FText(), [FrontEnd]() { FrontEnd->ShowHub(); } });
	M.OnBack = [FrontEnd]() { FrontEnd->ShowHub(); };
	FrontEnd->ReplaceWith(M);
}

void ANexoraBoxingGameMode::AutoDetectQualityOnFirstRun()
{
	// Standalone game only (PIE uses the editor's settings). The benchmark runs once;
	// its result is saved in GameUserSettings.ini and the player can change it later.
	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings || GetWorld()->WorldType != EWorldType::Game || Settings->GetLastGPUBenchmarkResult() >= 0.f)
	{
		return;
	}
	Settings->RunHardwareBenchmark();
	Settings->ApplyHardwareBenchmarkResults();
	UE_LOG(LogNexora, Display, TEXT("First run: hardware benchmark CPU %.0f, GPU %.0f -> overall scalability level %d"),
		Settings->GetLastCPUBenchmarkResult(), Settings->GetLastGPUBenchmarkResult(), Settings->GetOverallScalabilityLevel());
}

void ANexoraBoxingGameMode::EnsureOpponent()
{
	for (TActorIterator<ANexoraOpponentBoxer> It(GetWorld()); It; ++It)
	{
		return; // the level provides one
	}
	// Any map works: put an opponent 1.1 m in front of the first player start.
	FTransform Where = FTransform::Identity;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		const FVector Forward = It->GetActorForwardVector();
		Where.SetLocation(It->GetActorLocation() + Forward * 110.f - FVector(0, 0, 90.f));
		Where.SetRotation((-Forward).ToOrientationQuat());
		break;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	GetWorld()->SpawnActor<ANexoraOpponentBoxer>(ANexoraOpponentBoxer::StaticClass(), Where, Params);
	UE_LOG(LogNexora, Log, TEXT("No opponent placed in the level; spawned one."));
}

void ANexoraBoxingGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bUiSmoke && !bSmokeFinished)
	{
		UiSmokeStep();
		return;
	}
	if (!bSmokeTest || bSmokeFinished)
	{
		return;
	}
	// Frame time from the wall clock: DeltaSeconds is capped by the world settings
	// (MaxUndilatedFrameTime, 0.4 s), which would hide long hitches.
	const double RealNow = FPlatformTime::Seconds();
	const float RealDelta = LastTickRealTime > 0.0 ? static_cast<float>(RealNow - LastTickRealTime) : DeltaSeconds;
	LastTickRealTime = RealNow;
	// Skip the first frames (shader/asset warm-up) when measuring frame time.
	if (SmokeElapsed > 1.0f)
	{
		++FrameCount;
		FrameTimeSum += RealDelta;
		WorstFrame = FMath::Max(WorstFrame, RealDelta);
	}
	SmokeElapsed += DeltaSeconds;
	if (bTrackingSmoke)
	{
		TrackingSmokeStep();
	}
	else if (bVoiceSmoke)
	{
		VoiceSmokeStep();
	}
	else
	{
		SmokeStep(SmokeElapsed);
	}
}

void ANexoraBoxingGameMode::SmokeStep(float Elapsed)
{
	UBoxingCombatSubsystem* Combat = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>();
	if (!Combat)
	{
		FinishSmokeTest();
		return;
	}
	// The script follows the fight's own clock: time spent in the Fighting phase. A long
	// first-frame hitch (shader compilation) therefore cannot make it press buttons early.
	const FBoxingCombatSnapshot Snap = Combat->GetSnapshot();
	if (Snap.Phase == EBoxingSessionPhase::Fighting && !Snap.bPaused)
	{
		if (FightStartTime < 0.0)
		{
			FightStartTime = Snap.TimeSeconds;
			if (bRecordAudio && !bRecording)
			{
				UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 60.f);
				bRecording = true;
				UE_LOG(LogNexora, Display, TEXT("NEXORA_SMOKE_TEST recording the audio output"));
			}
		}
		FightTime = static_cast<float>(Snap.TimeSeconds - FightStartTime);
	}
	if (Elapsed > SmokeTimeout + (ScreenshotWaitStart >= 0.0 ? ShaderWaitLimit : 0.0))
	{
		UE_LOG(LogNexora, Error, TEXT("NEXORA_SMOKE_TEST timed out waiting for the fight"));
		FinishSmokeTest();
		return;
	}
	while (SmokeNextAction < static_cast<int32>(UE_ARRAY_COUNT(SmokeScript)) && FightTime >= SmokeScript[SmokeNextAction].Time)
	{
		switch (SmokeScript[SmokeNextAction].Action)
		{
		case ESmokeAction::Left: Combat->ThrowPunch(EBoxingHand::Left); break;
		case ESmokeAction::Right: Combat->ThrowPunch(EBoxingHand::Right); break;
		case ESmokeAction::GuardOn: Combat->SetGuard(true); break;
		case ESmokeAction::GuardOff: Combat->SetGuard(false); break;
		case ESmokeAction::DodgeLeft: Combat->Dodge(EBoxingDodgeDirection::Left); break;
		case ESmokeAction::DodgeRight: Combat->Dodge(EBoxingDodgeDirection::Right); break;
		}
		++SmokeNextAction;
	}
	for (TActorIterator<ANexoraOpponentBoxer> It(GetWorld()); It; ++It)
	{
		MaxMouthOpen = FMath::Max(MaxMouthOpen, It->GetMouthOpen()); // his lines move the mouth
		break;
	}
	if (ScreenshotWaitStart < 0.0 && FightTime >= SmokeScreenshotAt)
	{
		ScreenshotWaitStart = FPlatformTime::Seconds();
	}
	if (!bScreenshotRequested && ScreenshotWaitStart >= 0.0
		&& (ShadersReady() || FPlatformTime::Seconds() - ScreenshotWaitStart > ShaderWaitLimit))
	{
		bScreenshotRequested = true;
		ScreenshotTime = FPlatformTime::Seconds();
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke") / TEXT("NexoraSmoke.png"));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_SMOKE_TEST screenshot requested: %s"), *Path);
	}
	if (bScreenshotRequested && FPlatformTime::Seconds() - ScreenshotTime > 1.0)
	{
		CaptureOpponentStates();
	}
	const bool bCapturesDone = CapturedStates.Num() >= 5 || FightTime >= SmokeCaptureUntil;
	if (FightTime >= SmokeEndAt && bScreenshotRequested && FPlatformTime::Seconds() - ScreenshotTime > 1.0 && bCapturesDone
		&& !FScreenshotRequest::IsScreenshotRequested())
	{
		FinishSmokeTest();
	}
}

void ANexoraBoxingGameMode::CaptureOpponentStates()
{
	// One screenshot at a time, and never while shaders are still compiling.
	if (FScreenshotRequest::IsScreenshotRequested() || !ShadersReady())
	{
		return;
	}
	const ANexoraOpponentBoxer* Opponent = nullptr;
	for (TActorIterator<ANexoraOpponentBoxer> It(GetWorld()); It; ++It)
	{
		Opponent = *It;
		break;
	}
	if (!Opponent || !Opponent->IsUsingCharacterMesh())
	{
		return;
	}
	// Read the animation actually shown, not the combat state, so the captures prove the visuals.
	FString State;
	MaxMouthOpen = FMath::Max(MaxMouthOpen, Opponent->GetMouthOpen());
	if (Opponent->HasMouthShape() && Opponent->GetMouthOpen() > 0.6f && !CapturedStates.Contains(TEXT("Talking")))
	{
		State = TEXT("Talking");
	}
	for (const FBoxerAnimLayer& Layer : Opponent->GetAnimLayers())
	{
		const bool bStrikeClip = Layer.Clip == EBoxerClip::Jab || Layer.Clip == EBoxerClip::Cross
			|| Layer.Clip == EBoxerClip::Hook || Layer.Clip == EBoxerClip::Uppercut;
		const bool bReaction = Layer.Clip == EBoxerClip::HitHeadLeft || Layer.Clip == EBoxerClip::HitHeadRight
			|| Layer.Clip == EBoxerClip::HitBody || Layer.Clip == EBoxerClip::GuardBroken;
		// Request early: at low frame rates the screenshot is rendered a frame or two later.
		if (!State.IsEmpty()) break;
		if (bStrikeClip && Layer.Alpha > 0.9f && Layer.Time >= 0.12f && Layer.Time < 0.26f) State = TEXT("WindUp");
		else if (bStrikeClip && Layer.Alpha > 0.9f && Layer.Time >= 0.45f && Layer.Time <= 0.66f) State = TEXT("Strike");
		else if (bReaction && Layer.Alpha > 0.8f) State = TEXT("HitReaction");
		else if (Layer.Clip == EBoxerClip::Guard && Layer.Alpha > 0.99f) State = TEXT("Guard");
	}
	if (State.IsEmpty() || CapturedStates.Contains(State))
	{
		return;
	}
	CapturedStates.Add(State);
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke") / FString::Printf(TEXT("NexoraSmoke_%s.png"), *State));
	FScreenshotRequest::RequestScreenshot(Path, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
	UE_LOG(LogNexora, Display, TEXT("NEXORA_SMOKE_TEST captured opponent state %s at fight time %.2f s"), *State, FightTime);
}

void ANexoraBoxingGameMode::CheckSmokeScene(TArray<FString>& Failures) const
{
	UWorld* World = GetWorld();
	const APlayerController* PC = World->GetFirstPlayerController();
	int32 Opponents = 0;
	for (TActorIterator<ANexoraOpponentBoxer> It(World); It; ++It)
	{
		++Opponents;
		if (!It->IsUsingCharacterMesh()) Failures.Add(TEXT("opponent fell back to the shape mannequin (character assets missing?)"));
	}
	if (!World->GetSubsystem<UBoxingCombatSubsystem>()) Failures.Add(TEXT("no combat subsystem"));
	if (!PC || !Cast<ANexoraBoxerPawn>(PC->GetPawn())) Failures.Add(TEXT("player pawn not possessed"));
	if (!PC || !Cast<ANexoraBoxingHUD>(PC->GetHUD())) Failures.Add(TEXT("HUD missing"));
	if (Opponents != 1) Failures.Add(FString::Printf(TEXT("expected 1 opponent, found %d"), Opponents));
}

FString ANexoraBoxingGameMode::FrameStats() const
{
	const double AvgFrame = FrameCount > 0 ? FrameTimeSum / FrameCount : 0.0;
	const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
	return FString::Printf(TEXT("avg_fps=%.1f worst_frame_ms=%.1f memory_mb=%.0f"), AvgFrame > 0.0 ? 1.0 / AvgFrame : 0.0, WorstFrame * 1000.f,
		Mem.UsedPhysical / (1024.0 * 1024.0));
}

void ANexoraBoxingGameMode::FinishSmokeTest()
{
	bSmokeFinished = true;
	UWorld* World = GetWorld();
	UBoxingCombatSubsystem* Combat = World->GetSubsystem<UBoxingCombatSubsystem>();

	TArray<FString> Failures;
	CheckSmokeScene(Failures);

	FBoxingCombatSnapshot S;
	if (Combat)
	{
		S = Combat->GetSnapshot();
		if (S.Phase != EBoxingSessionPhase::Fighting) Failures.Add(TEXT("round not running"));
		if (S.PunchesThrown < 8) Failures.Add(FString::Printf(TEXT("only %d punches registered"), S.PunchesThrown));
		if (Combat->GetEventsBroadcast() < 10) Failures.Add(TEXT("too few combat events"));
	}
	for (TActorIterator<ANexoraOpponentBoxer> It(World); It; ++It)
	{
		// His lines move the mouth: recorded takes carry an envelope, the mesh a MouthOpen shape.
		if (It->HasMouthShape() && MaxMouthOpen < 0.4f)
		{
			Failures.Add(FString::Printf(TEXT("the mouth did not move while he spoke (max %.2f)"), MaxMouthOpen));
		}
	}
	FString AudioInfo;
	if (const UBoxingAudioDirector* Audio = World->GetSubsystem<UBoxingAudioDirector>())
	{
		const FBoxingAudioStats& A = Audio->GetStats();
		AudioInfo = FString::Printf(TEXT(" mouth_max=%.2f audio_variants=%d cues=%d cues_missing=%d duck=%d/%d music=%d ambience=%d mix=%d"), MaxMouthOpen, A.VariantsLoaded,
			A.CuesPlayed, A.CuesMissing, A.DuckPushes, A.DuckPops, A.bMusicLoaded ? 1 : 0, A.bAmbienceLoaded ? 1 : 0, A.bMixLoaded ? 1 : 0);
		if (!A.bMusicLoaded || !A.bAmbienceLoaded || !A.bMixLoaded || A.CuesPlayed < 10 || A.CuesMissing > 0)
		{
			Failures.Add(TEXT("audio assets missing or too few combat sounds played"));
		}
	}
	const FString Result = FString::Printf(
		TEXT("NEXORA_SMOKE_TEST result=%s punches=%d landed=%d blocked=%d counters=%d hits_taken=%d strikes_blocked=%d dodged=%d score=%d events=%d captured=[%s] %s%s%s"),
		Failures.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), S.PunchesThrown, S.PunchesLanded, S.PunchesBlocked, S.CounterHits,
		S.HitsTaken, S.StrikesBlocked, S.StrikesDodged, S.Score, Combat ? Combat->GetEventsBroadcast() : 0,
		*FString::Join(CapturedStates, TEXT(",")), *(FrameStats() + AudioInfo),
		Failures.IsEmpty() ? TEXT("") : TEXT(" failures="), *FString::Join(Failures, TEXT("; ")));
	UE_LOG(LogNexora, Display, TEXT("%s"), *Result);
	GLog->Flush();
	if (bRecording)
	{
		// The WAV is written asynchronously: give it a moment before exiting.
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke"));
		UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, TEXT("NexoraAudioSmoke"), Dir);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_SMOKE_TEST audio written to %s/NexoraAudioSmoke.wav"), *Dir);
		const bool bPass = Failures.IsEmpty();
		FTimerHandle Exit;
		GetWorldTimerManager().SetTimer(Exit, FTimerDelegate::CreateWeakLambda(this, [this, bPass]() { ExitSmoke(bPass, TEXT("NexoraSmokeTest")); }), 3.f, false);
		return;
	}
	ExitSmoke(Failures.IsEmpty(), TEXT("NexoraSmokeTest"));
}

void ANexoraBoxingGameMode::ExitSmoke(bool bPass, const TCHAR* Tag)
{
	GLog->Flush();
	FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1, Tag);
}

void ANexoraBoxingGameMode::TrackingSmokeStep()
{
	UWorld* World = GetWorld();
	UBoxingCombatSubsystem* Combat = World->GetSubsystem<UBoxingCombatSubsystem>();
	UGameInstance* GameInstance = GetGameInstance();
	UPlayerTrackingSubsystem* Tracking = GameInstance ? GameInstance->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	if (!Combat || !Tracking)
	{
		FinishTrackingSmokeTest();
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (TrackingReadyTime < 0.0)
	{
		// Wait for the round (first-run shader compiles can take a while), then tell the script.
		if (Combat->GetSnapshot().Phase == EBoxingSessionPhase::Fighting)
		{
			TrackingReadyTime = Now;
			const FTrackingStatus T = Tracking->GetStatus();
			UE_LOG(LogNexora, Display, TEXT("NEXORA_TRACKING_SMOKE ready endpoint=%s listening=%d"), *T.Endpoint, T.bListening ? 1 : 0);
			GLog->Flush();
		}
		else if (SmokeElapsed > SmokeTimeout)
		{
			UE_LOG(LogNexora, Error, TEXT("NEXORA_TRACKING_SMOKE timed out waiting for the fight"));
			FinishTrackingSmokeTest();
		}
		return;
	}

	const FTrackingStatus T = Tracking->GetStatus();
	const ANexoraBoxingPlayerController* PC = Cast<ANexoraBoxingPlayerController>(World->GetFirstPlayerController());
	const int32 Punches = PC ? PC->GetTrackerInputStats().Punches : 0;
	if (T.Stats.Sessions >= 2 && PunchesAtReconnect < 0)
	{
		PunchesAtReconnect = Punches;
	}
	// Done once the second tracker session (after a disconnect) has thrown punches in the fight.
	const bool bReconnectedAndFighting = T.bConnected && T.Disconnects >= 1 && PunchesAtReconnect >= 0 && Punches - PunchesAtReconnect >= 2;
	if (TrackingShotTime < 0.0 && bReconnectedAndFighting && ShadersReady())
	{
		TrackingShotTime = Now;
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke") / TEXT("NexoraTrackingSmoke.png"));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_TRACKING_SMOKE screenshot requested: %s"), *Path);
	}
	if ((TrackingShotTime >= 0.0 && Now - TrackingShotTime > 1.5) || Now - TrackingReadyTime > TrackingSmokeRunTimeout)
	{
		FinishTrackingSmokeTest();
	}
}

void ANexoraBoxingGameMode::FinishTrackingSmokeTest()
{
	bSmokeFinished = true;
	UWorld* World = GetWorld();
	UBoxingCombatSubsystem* Combat = World->GetSubsystem<UBoxingCombatSubsystem>();
	UGameInstance* GameInstance = GetGameInstance();
	UPlayerTrackingSubsystem* Tracking = GameInstance ? GameInstance->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	const ANexoraBoxingPlayerController* PC = Cast<ANexoraBoxingPlayerController>(World->GetFirstPlayerController());

	TArray<FString> Failures;
	CheckSmokeScene(Failures);
	if (TrackingReadyTime < 0.0) Failures.Add(TEXT("the round never started"));
	if (!Tracking) Failures.Add(TEXT("no tracking subsystem"));
	if (!PC) Failures.Add(TEXT("no boxing player controller"));

	const FTrackingStatus T = Tracking ? Tracking->GetStatus() : FTrackingStatus();
	const FTrackingReceiverStats& St = T.Stats;
	const ANexoraBoxingPlayerController::FTrackerInputStats In = PC ? PC->GetTrackerInputStats() : ANexoraBoxingPlayerController::FTrackerInputStats();
	const FBoxingCombatSnapshot S = Combat ? Combat->GetSnapshot() : FBoxingCombatSnapshot();
	auto Count = [&St](ETrackingEventType E) { return St.CountOf(E); };
	const int32 TrackedPunches = Count(ETrackingEventType::LeftPunch) + Count(ETrackingEventType::RightPunch);
	const int32 TrackedDodges = Count(ETrackingEventType::DodgeLeft) + Count(ETrackingEventType::DodgeRight);
	auto Require = [&Failures](bool bOk, const FString& What) { if (!bOk) Failures.Add(What); };

	// Link: both sessions arrived, the gap was seen as a disconnect, nothing was dropped.
	Require(T.bListening, FString::Printf(TEXT("receiver not listening (%s)"), *T.ListenError));
	Require(St.Sessions >= 2, FString::Printf(TEXT("expected 2 tracker sessions, saw %d"), St.Sessions));
	Require(T.Disconnects >= 1, TEXT("no disconnect seen between the sessions"));
	Require(T.bConnected, TEXT("tracker not connected at the end"));
	Require(St.Rejected + St.StaleSeq + St.RateLimited + St.Flooded + St.RetiredSession == 0,
		FString::Printf(TEXT("datagrams dropped: rejected %d stale %d rate-limited %d flooded %d retired %d (last: %s)"),
			St.Rejected, St.StaleSeq, St.RateLimited, St.Flooded, St.RetiredSession, *T.LastProblem));
	// Every kind of event the demo scenario produces arrived.
	Require(TrackedPunches >= 6, FString::Printf(TEXT("only %d punch events received"), TrackedPunches));
	Require(TrackedDodges >= 2, FString::Printf(TEXT("only %d dodge events received"), TrackedDodges));
	Require(Count(ETrackingEventType::GuardOn) >= 1, TEXT("no GUARD_ON received"));
	Require(Count(ETrackingEventType::Calibrated) >= 2, TEXT("CALIBRATED not received in both sessions"));
	Require(Count(ETrackingEventType::TrackingLost) >= 1 && Count(ETrackingEventType::TrackingRestored) >= 1, TEXT("tracking lost/restored not received"));
	Require(Count(ETrackingEventType::Heartbeat) >= 20, FString::Printf(TEXT("only %d heartbeats"), Count(ETrackingEventType::Heartbeat)));
	// The events reached the fight through the controller.
	Require(In.Punches >= 6 && In.PunchesAccepted >= 4, FString::Printf(TEXT("punches into the fight %d/%d"), In.PunchesAccepted, In.Punches));
	Require(In.Dodges >= 2, FString::Printf(TEXT("only %d slips into the fight"), In.Dodges));
	Require(In.GuardRaises >= 1 && In.GuardApplied >= 1, FString::Printf(TEXT("tracker guard applied %d/%d"), In.GuardApplied, In.GuardRaises));
	Require(S.PunchesThrown == In.PunchesAccepted,
		FString::Printf(TEXT("fight counted %d punches but the tracker delivered %d"), S.PunchesThrown, In.PunchesAccepted));

	const FString Result = FString::Printf(
		TEXT("NEXORA_TRACKING_SMOKE result=%s sessions=%d disconnects=%d received=%d accepted=%d rejected=%d heartbeats=%d heartbeat_fixes=%d ")
		TEXT("punch_events=%d dodge_events=%d fight_punches=%d/%d fight_slips=%d/%d fight_guard=%d/%d landed=%d score=%d expired=%d last_dispatch_ms=%.1f %s%s%s"),
		Failures.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), St.Sessions, T.Disconnects, St.Received, St.Accepted, St.Rejected,
		Count(ETrackingEventType::Heartbeat), St.StateCorrections, TrackedPunches, TrackedDodges, In.PunchesAccepted, In.Punches,
		In.DodgesAccepted, In.Dodges, In.GuardApplied, In.GuardRaises, S.PunchesLanded, S.Score, T.Expired, T.LastDispatchLatencyMs,
		*FrameStats(), Failures.IsEmpty() ? TEXT("") : TEXT(" failures="), *FString::Join(Failures, TEXT("; ")));
	UE_LOG(LogNexora, Display, TEXT("%s"), *Result);
	GLog->Flush();
	FPlatformMisc::RequestExitWithStatus(false, Failures.IsEmpty() ? 0 : 1, TEXT("NexoraTrackingSmoke"));
}


void ANexoraBoxingGameMode::VoiceSmokeStep()
{
	UWorld* World = GetWorld();
	UBoxingCombatSubsystem* Combat = World->GetSubsystem<UBoxingCombatSubsystem>();
	UBoxingDialogueSubsystem* Dialogue = World->GetSubsystem<UBoxingDialogueSubsystem>();
	UGameInstance* GameInstance = GetGameInstance();
	UNexoraVoiceSubsystem* Voice = GameInstance ? GameInstance->GetSubsystem<UNexoraVoiceSubsystem>() : nullptr;
	if (!Combat || !Dialogue || !Voice)
	{
		FinishVoiceSmokeTest();
		return;
	}
	const double Now = FPlatformTime::Seconds();
	const FBoxingCombatSnapshot S = Combat->GetSnapshot();
	bSawPause |= S.bPaused;
	bSawResume |= bSawPause && !S.bPaused;
	MaxSubtitles = FMath::Max(MaxSubtitles, Dialogue->GetSubtitles().Num());
	if (VoiceReadyTime < 0.0)
	{
		if (S.Phase == EBoxingSessionPhase::Fighting && Voice->IsConnected())
		{
			VoiceReadyTime = Now;
			// The player turns the microphone on (privacy default is off); the service's
			// simulated microphone starts speaking when it is enabled.
			Voice->SetMicrophoneEnabled(true);
			UE_LOG(LogNexora, Display, TEXT("NEXORA_VOICE_SMOKE ready endpoint=%s"), *Voice->GetStatus().Endpoint);
			GLog->Flush();
		}
		else if (SmokeElapsed > SmokeTimeout)
		{
			UE_LOG(LogNexora, Error, TEXT("NEXORA_VOICE_SMOKE timed out waiting for the fight and the voice service"));
			FinishVoiceSmokeTest();
		}
		return;
	}
	const FBoxingDialogueStats& St = Dialogue->GetBrain().GetStats();
	const FBoxingDialogueAudioStats& A = Dialogue->GetAudioStats();
	// A screenshot while a model reply is spoken: subtitles for both sides, voice debug panel.
	if (VoiceShotTime < 0.0 && A.LastSource == TEXT("generated") && Dialogue->GetSubtitles().Num() >= 2 && ShadersReady())
	{
		VoiceShotTime = Now;
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke") / TEXT("NexoraVoiceSmoke.png"));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_VOICE_SMOKE screenshot requested: %s"), *Path);
	}
	const bool bDone = St.Utterances >= 7 && bSawResume && A.GeneratedSpoken >= 2 && A.SynthesizedPlayed >= 2 && A.RecordedTakesPlayed >= 2
		&& VoiceShotTime >= 0.0;
	if (bDone && VoiceDoneTime < 0.0)
	{
		VoiceDoneTime = Now;
	}
	if ((VoiceDoneTime >= 0.0 && Now - VoiceDoneTime > 2.0 && !FScreenshotRequest::IsScreenshotRequested()) || Now - VoiceReadyTime > VoiceSmokeRunTimeout)
	{
		FinishVoiceSmokeTest();
	}
}

void ANexoraBoxingGameMode::FinishVoiceSmokeTest()
{
	bSmokeFinished = true;
	UWorld* World = GetWorld();
	UBoxingCombatSubsystem* Combat = World->GetSubsystem<UBoxingCombatSubsystem>();
	UBoxingDialogueSubsystem* Dialogue = World->GetSubsystem<UBoxingDialogueSubsystem>();
	UGameInstance* GameInstance = GetGameInstance();
	UNexoraVoiceSubsystem* Voice = GameInstance ? GameInstance->GetSubsystem<UNexoraVoiceSubsystem>() : nullptr;
	TArray<FString> Failures;
	CheckSmokeScene(Failures);
	auto Require = [&Failures](bool bOk, const FString& What) { if (!bOk) Failures.Add(What); };
	Require(Dialogue != nullptr && Dialogue->HasPersona(), TEXT("dialogue subsystem or persona missing"));
	Require(Voice != nullptr, TEXT("voice subsystem missing"));
	Require(VoiceReadyTime >= 0.0, TEXT("the fight never started with the voice service connected"));
	const FNexoraVoiceStatus V = Voice ? Voice->GetStatus() : FNexoraVoiceStatus();
	const FBoxingDialogueStats St = Dialogue ? Dialogue->GetBrain().GetStats() : FBoxingDialogueStats();
	const FBoxingDialogueAudioStats A = Dialogue ? Dialogue->GetAudioStats() : FBoxingDialogueAudioStats();
	const FBoxingCombatSnapshot S = Combat ? Combat->GetSnapshot() : FBoxingCombatSnapshot();
	Require(V.bConnected, FString::Printf(TEXT("voice service not connected (%s)"), *V.LastError));
	Require(V.Stt.bReady && V.Tts.bReady, TEXT("speech recognition or synthesis not ready in the service"));
	Require(V.Invalid == 0, FString::Printf(TEXT("%d invalid link messages"), V.Invalid));
	Require(St.Utterances >= 7, FString::Printf(TEXT("only %d of 7 phrases understood"), St.Utterances));
	Require(bSawPause && bSawResume, TEXT("voice commands did not pause and resume the fight"));
	Require(St.Commands >= 2 && A.CommandsApplied >= 2, FString::Printf(TEXT("commands %d recognised, %d applied"), St.Commands, A.CommandsApplied));
	Require(A.GeneratedSpoken >= 2, FString::Printf(TEXT("only %d model replies spoken"), A.GeneratedSpoken));
	Require(A.SynthesizedPlayed >= 2, FString::Printf(TEXT("only %d synthesized lines played"), A.SynthesizedPlayed));
	Require(A.RecordedTakesPlayed >= 2, FString::Printf(TEXT("only %d recorded takes played"), A.RecordedTakesPlayed));
	Require(MaxSubtitles >= 2, TEXT("subtitles for the player and the opponent were never shown together"));
	Require(VoiceShotTime >= 0.0, TEXT("no screenshot of a spoken model reply"));
	Require(S.Phase == EBoxingSessionPhase::Fighting && !S.bPaused, TEXT("the fight is not running at the end"));

	const FString Result = FString::Printf(
		TEXT("NEXORA_VOICE_SMOKE result=%s heard=%d last_heard=\"%s\" commands=%d applied=%d paused_resumed=%d generated=%d rejected=%d fallbacks=%d ")
		TEXT("model_failures=%d timeouts=%d recorded=%d synthesized=%d subtitle_only=%d barks=%d mood=%s stt_ms=%d tts_ms=%d llm_ms=%d %s%s%s"),
		Failures.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), St.Utterances, *V.LastHeard, St.Commands, A.CommandsApplied, (bSawPause && bSawResume) ? 1 : 0,
		A.GeneratedSpoken, St.GeneratedRejected, St.Fallbacks, St.ModelFailures, St.ModelTimeouts, A.RecordedTakesPlayed, A.SynthesizedPlayed,
		A.SubtitleOnly, St.Barks, Dialogue ? FOpponentPersonality::MoodName(Dialogue->GetBrain().GetPersonality().GetMood()) : TEXT("-"),
		V.LastSttMs, V.LastTtsMs, V.LastLlmMs, *FrameStats(), Failures.IsEmpty() ? TEXT("") : TEXT(" failures="), *FString::Join(Failures, TEXT("; ")));
	UE_LOG(LogNexora, Display, TEXT("%s"), *Result);
	GLog->Flush();
	FPlatformMisc::RequestExitWithStatus(false, Failures.IsEmpty() ? 0 : 1, TEXT("NexoraVoiceSmoke"));
}


// ---------------------------------------------------------------- UI smoke test

bool ANexoraBoxingGameMode::UiShot(const FString& Name)
{
	// One screenshot at a time, after shaders and a short settle; returns true once taken.
	const double Now = FPlatformTime::Seconds();
	if (UiShots.Contains(Name))
	{
		return Now - UiShotTime > 0.8 && !FScreenshotRequest::IsScreenshotRequested();
	}
	if (Now - UiStepTime < 1.2 || !ShadersReady() || FScreenshotRequest::IsScreenshotRequested())
	{
		return false;
	}
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke") / FString::Printf(TEXT("NexoraUi_%s.png"), *Name));
	FScreenshotRequest::RequestScreenshot(Path, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
	UiShots.Add(Name);
	UiShotTime = Now;
	return false;
}

namespace
{
	void PressKey(const FKey& Key)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}
		const FKeyEvent Down(Key, FModifierKeysState(), 0, false, 0, 0);
		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetUserFocusedWidget(0);
		const bool bHandled = FSlateApplication::Get().ProcessKeyDownEvent(Down);
		FSlateApplication::Get().ProcessKeyUpEvent(Down);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_UI_SMOKE key %s -> %s (focus: %s)"), *Key.ToString(), bHandled ? TEXT("handled") : TEXT("NOT handled"),
			Focused.IsValid() ? *Focused->GetTypeAsString() : TEXT("none"));
	}
}

void ANexoraBoxingGameMode::UiSmokeStep()
{
	UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	UBoxingCombatSubsystem* Combat = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>();
	UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	if (!F || !Combat || !Settings)
	{
		FinishUiSmokeTest(TEXT("front end, combat or settings missing"));
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (UiStepTime < 0.0)
	{
		UiStepTime = Now;
	}
	if (Now - UiStepTime > 120.0)
	{
		FinishUiSmokeTest(FString::Printf(TEXT("step %d timed out on screen '%s'"), UiStep, *F->GetScreenName()));
		return;
	}
	const FString Screen = F->GetScreenName();
	const FBoxingCombatSnapshot S = Combat->GetSnapshot();
	auto Next = [this, Now](const FString& What) { UiLog.Add(What); ++UiStep; UiStepTime = Now; };
	auto Expect = [this, &Screen](const TCHAR* Want) -> bool
	{
		if (Screen != Want)
		{
			FinishUiSmokeTest(FString::Printf(TEXT("expected screen '%s', got '%s' at step %d"), Want, *Screen, UiStep));
			return false;
		}
		return true;
	};
	switch (UiStep)
	{
	case 0: // first run: the safety and microphone screen comes first
		if (!Expect(TEXT("safety"))) return;
		if (UiShot(TEXT("Safety")))
		{
			F->Activate(TEXT("I understand - no microphone"));
			Next(TEXT("safety acknowledged"));
		}
		break;
	case 1:
		if (!Expect(TEXT("hub"))) return;
		if (!Settings->bSafetyAcknowledged || Settings->bMicrophoneEnabled || !Settings->bMicrophoneAsked)
		{
			FinishUiSmokeTest(TEXT("the safety answers were not saved"));
			return;
		}
		if (!F->GetItemLabels().ContainsByPredicate([](const FString& L) { return L.StartsWith(TEXT("Sparring")); }))
		{
			FinishUiSmokeTest(TEXT("the boxing activity is not listed in the hub"));
			return;
		}
		{
			// All eight games are in the hub.
			const TArray<FNexoraActivity> Games = FNexoraActivityRegistry::GetAll();
			const TArray<FString> Labels = F->GetItemLabels();
			const int32 Listed = Games.FilterByPredicate([&Labels](const FNexoraActivity& A) { return Labels.Contains(A.Title.ToString()); }).Num();
			if (Games.Num() < 8 || Listed != Games.Num())
			{
				FinishUiSmokeTest(FString::Printf(TEXT("%d games registered, %d listed in the hub; expected 8"), Games.Num(), Listed));
				return;
			}
		}
		if (UiShot(TEXT("Hub")))
		{
			F->Activate(TEXT("Settings"));
			Next(TEXT("hub -> settings"));
		}
		break;
	case 2: // settings: the first row (master volume) has focus; Left lowers it by 10 %
		if (!Expect(TEXT("settings"))) return;
		if (Now - UiStepTime > 1.0 && !bUiKeySent)
		{
			F->FocusFirst(); // the mouse cursor may be over another row
			PressKey(EKeys::Left);
			bUiKeySent = true;
		}
		if (bUiKeySent && Now - UiStepTime > 6.0 && !FMath::IsNearlyEqual(Settings->MasterVolume, 0.9f, 0.01f))
		{
			FinishUiSmokeTest(FString::Printf(TEXT("the Left key did not lower the master volume (now %.2f)"), Settings->MasterVolume));
			return;
		}
		if (FMath::IsNearlyEqual(Settings->MasterVolume, 0.9f, 0.01f) && UiShot(TEXT("Settings")))
		{
			PressKey(EKeys::Escape);
			Next(TEXT("settings: master volume 100 -> 90 % with the Left key, saved; Esc back"));
		}
		break;
	case 3:
		if (!Expect(TEXT("hub"))) return;
		if (Now - UiStepTime > 0.5)
		{
			F->Activate(TEXT("Calibration"));
			Next(TEXT("hub -> calibration"));
		}
		break;
	case 4:
		if (!Expect(TEXT("calibration"))) return;
		if (UiShot(TEXT("Calibration")))
		{
			PressKey(EKeys::Escape);
			Next(TEXT("calibration: Esc back"));
		}
		break;
	case 5:
		if (!Expect(TEXT("hub"))) return;
		if (Now - UiStepTime > 0.5)
		{
			F->Activate(TEXT("Controls and safety"));
			Next(TEXT("hub -> controls"));
		}
		break;
	case 6:
		if (!Expect(TEXT("controls"))) return;
		if (UiShot(TEXT("Controls")))
		{
			PressKey(EKeys::Escape);
			Next(TEXT("controls: Esc back"));
		}
		break;
	case 7:
		if (!Expect(TEXT("hub"))) return;
		if (Now - UiStepTime > 0.5)
		{
			const TArray<FString> Labels = F->GetItemLabels();
			const FString* Boxing = Labels.FindByPredicate([](const FString& L) { return L.StartsWith(TEXT("Sparring")); });
			if (Boxing) F->Activate(*Boxing);
			Next(TEXT("hub -> sparring (starts in place)"));
		}
		break;
	case 8: // the fight runs with the menus closed and the settings applied
		if (F->IsOpen())
		{
			FinishUiSmokeTest(TEXT("menu still open after starting the fight"));
			return;
		}
		if (S.Phase == EBoxingSessionPhase::Fighting)
		{
			if (S.RoundCount != 1)
			{
				FinishUiSmokeTest(TEXT("the round-count setting was not applied"));
				return;
			}
			if (Now - UiStepTime > 3.0)
			{
				ShowPauseMenu();
				Next(TEXT("fight running (1 round from settings); pause menu"));
			}
		}
		break;
	case 9:
		if (!Expect(TEXT("pause"))) return;
		if (!S.bPaused)
		{
			FinishUiSmokeTest(TEXT("the pause menu did not pause the fight"));
			return;
		}
		if (UiShot(TEXT("Pause")))
		{
			PressKey(EKeys::Escape); // Esc resumes
			Next(TEXT("pause: Esc resumes"));
		}
		break;
	case 10:
		if (F->IsOpen() || S.bPaused)
		{
			FinishUiSmokeTest(TEXT("Esc did not resume the fight"));
			return;
		}
		if (Now - UiStepTime > 2.0)
		{
			Combat->FinishSession();
			Next(TEXT("session ended early"));
		}
		break;
	case 11: // results follow 2.5 s after the end
		if (Screen.IsEmpty())
		{
			break;
		}
		if (!Expect(TEXT("results"))) return;
		if (UiShot(TEXT("Results")))
		{
			F->Activate(TEXT("Back to the hub"));
			Next(TEXT("results -> hub"));
		}
		break;
	case 12:
		if (!Expect(TEXT("hub"))) return;
		FinishUiSmokeTest(FString());
		break;
	default:
		break;
	}
}

void ANexoraBoxingGameMode::FinishUiSmokeTest(const FString& Failure)
{
	bSmokeFinished = true;
	if (UNexoraUserSettings* S = UNexoraUserSettings::Get(); S && SavedSettings)
	{
		S->CopyNexoraSettingsFrom(*SavedSettings);
		S->SaveAndApply();
	}
	const FString Result = FString::Printf(TEXT("NEXORA_UI_SMOKE result=%s steps=%d screenshots=[%s] %s%s%s"),
		Failure.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), UiStep, *FString::Join(UiShots, TEXT(",")), *FrameStats(),
		Failure.IsEmpty() ? TEXT("") : TEXT(" failure="), *Failure);
	for (const FString& L : UiLog)
	{
		UE_LOG(LogNexora, Display, TEXT("NEXORA_UI_SMOKE step: %s"), *L);
	}
	UE_LOG(LogNexora, Display, TEXT("%s"), *Result);
	ExitSmoke(Failure.IsEmpty(), TEXT("NexoraUiSmoke"));
}
