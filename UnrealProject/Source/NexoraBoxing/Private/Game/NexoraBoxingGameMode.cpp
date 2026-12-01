// Copyright Nexora project.
#include "Game/NexoraBoxingGameMode.h"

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
	bSmokeTest = bTrackingSmoke || FParse::Param(FCommandLine::Get(), TEXT("NexoraSmokeTest"));
	if (bSmokeTest)
	{
		FBoxingCombatConfig Config;
		Config.CountdownSeconds = SmokeCountdown;
		// The tracking run lasts as long as the tracker needs; one long round keeps it in the fight.
		Config.RoundDurationSeconds = bTrackingSmoke ? 600.f : 30.f;
		Config.RoundCount = bTrackingSmoke ? 1 : Config.RoundCount;
		Config.OpponentAttackChance = 0.6f;
		Combat->Configure(Config, 12345);
		UE_LOG(LogNexora, Display, TEXT("%s started"), bTrackingSmoke ? TEXT("NEXORA_TRACKING_SMOKE") : TEXT("NEXORA_SMOKE_TEST"));
	}
	Combat->StartSession();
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
	const bool bCapturesDone = CapturedStates.Num() >= 4 || FightTime >= SmokeCaptureUntil;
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
	for (const FBoxerAnimLayer& Layer : Opponent->GetAnimLayers())
	{
		const bool bStrikeClip = Layer.Clip == EBoxerClip::Jab || Layer.Clip == EBoxerClip::Cross
			|| Layer.Clip == EBoxerClip::Hook || Layer.Clip == EBoxerClip::Uppercut;
		const bool bReaction = Layer.Clip == EBoxerClip::HitHeadLeft || Layer.Clip == EBoxerClip::HitHeadRight
			|| Layer.Clip == EBoxerClip::HitBody || Layer.Clip == EBoxerClip::GuardBroken;
		// Request early: at low frame rates the screenshot is rendered a frame or two later.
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
	return FString::Printf(TEXT("avg_fps=%.1f worst_frame_ms=%.1f"), AvgFrame > 0.0 ? 1.0 / AvgFrame : 0.0, WorstFrame * 1000.f);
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
	const FString Result = FString::Printf(
		TEXT("NEXORA_SMOKE_TEST result=%s punches=%d landed=%d blocked=%d counters=%d hits_taken=%d strikes_blocked=%d dodged=%d score=%d events=%d captured=[%s] %s%s%s"),
		Failures.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), S.PunchesThrown, S.PunchesLanded, S.PunchesBlocked, S.CounterHits,
		S.HitsTaken, S.StrikesBlocked, S.StrikesDodged, S.Score, Combat ? Combat->GetEventsBroadcast() : 0,
		*FString::Join(CapturedStates, TEXT(",")), *FrameStats(),
		Failures.IsEmpty() ? TEXT("") : TEXT(" failures="), *FString::Join(Failures, TEXT("; ")));
	UE_LOG(LogNexora, Display, TEXT("%s"), *Result);
	GLog->Flush();
	FPlatformMisc::RequestExitWithStatus(false, Failures.IsEmpty() ? 0 : 1, TEXT("NexoraSmokeTest"));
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
