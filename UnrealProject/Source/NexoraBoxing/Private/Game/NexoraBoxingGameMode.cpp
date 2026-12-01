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
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NexoraLog.h"
#include "Player/NexoraBoxerPawn.h"
#include "Player/NexoraBoxingPlayerController.h"
#include "UI/NexoraBoxingHUD.h"
#include "UnrealClient.h"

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
	};
	constexpr float SmokeCountdown = 1.0f;
	constexpr float SmokeScreenshotAt = 5.5f; // seconds of fighting
	constexpr float SmokeEndAt = 7.0f;        // seconds of fighting
	constexpr float SmokeTimeout = 90.0f;     // wall-clock seconds; covers first-run shader compiles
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
	bSmokeTest = FParse::Param(FCommandLine::Get(), TEXT("NexoraSmokeTest"));
	if (bSmokeTest)
	{
		FBoxingCombatConfig Config;
		Config.CountdownSeconds = SmokeCountdown;
		Config.RoundDurationSeconds = 30.f;
		Config.OpponentAttackChance = 0.6f;
		Combat->Configure(Config, 12345);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_SMOKE_TEST started"));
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
	// Skip the first frames (shader/asset warm-up) when measuring frame time.
	if (SmokeElapsed > 1.0f)
	{
		++FrameCount;
		FrameTimeSum += DeltaSeconds;
		WorstFrame = FMath::Max(WorstFrame, DeltaSeconds);
	}
	SmokeElapsed += DeltaSeconds;
	SmokeStep(SmokeElapsed);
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
	if (Elapsed > SmokeTimeout)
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
	if (!bScreenshotRequested && FightTime >= SmokeScreenshotAt)
	{
		bScreenshotRequested = true;
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke") / TEXT("NexoraSmoke.png"));
		FScreenshotRequest::RequestScreenshot(Path, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_SMOKE_TEST screenshot requested: %s"), *Path);
	}
	if (FightTime >= SmokeEndAt)
	{
		FinishSmokeTest();
	}
}

void ANexoraBoxingGameMode::FinishSmokeTest()
{
	bSmokeFinished = true;
	UWorld* World = GetWorld();
	UBoxingCombatSubsystem* Combat = World->GetSubsystem<UBoxingCombatSubsystem>();
	const APlayerController* PC = World->GetFirstPlayerController();

	TArray<FString> Failures;
	int32 Opponents = 0;
	for (TActorIterator<ANexoraOpponentBoxer> It(World); It; ++It)
	{
		++Opponents;
	}
	if (!Combat) Failures.Add(TEXT("no combat subsystem"));
	if (!PC || !Cast<ANexoraBoxerPawn>(PC->GetPawn())) Failures.Add(TEXT("player pawn not possessed"));
	if (!PC || !Cast<ANexoraBoxingHUD>(PC->GetHUD())) Failures.Add(TEXT("HUD missing"));
	if (Opponents != 1) Failures.Add(FString::Printf(TEXT("expected 1 opponent, found %d"), Opponents));

	FBoxingCombatSnapshot S;
	if (Combat)
	{
		S = Combat->GetSnapshot();
		if (S.Phase != EBoxingSessionPhase::Fighting) Failures.Add(TEXT("round not running"));
		if (S.PunchesThrown < 8) Failures.Add(FString::Printf(TEXT("only %d punches registered"), S.PunchesThrown));
		if (Combat->GetEventsBroadcast() < 10) Failures.Add(TEXT("too few combat events"));
	}
	const double AvgFrame = FrameCount > 0 ? FrameTimeSum / FrameCount : 0.0;
	const FString Result = FString::Printf(
		TEXT("NEXORA_SMOKE_TEST result=%s punches=%d landed=%d blocked=%d counters=%d hits_taken=%d strikes_blocked=%d dodged=%d score=%d events=%d avg_fps=%.1f worst_frame_ms=%.1f%s%s"),
		Failures.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), S.PunchesThrown, S.PunchesLanded, S.PunchesBlocked, S.CounterHits,
		S.HitsTaken, S.StrikesBlocked, S.StrikesDodged, S.Score, Combat ? Combat->GetEventsBroadcast() : 0,
		AvgFrame > 0.0 ? 1.0 / AvgFrame : 0.0, WorstFrame * 1000.f,
		Failures.IsEmpty() ? TEXT("") : TEXT(" failures="), *FString::Join(Failures, TEXT("; ")));
	UE_LOG(LogNexora, Display, TEXT("%s"), *Result);
	GLog->Flush();
	FPlatformMisc::RequestExitWithStatus(false, Failures.IsEmpty() ? 0 : 1, TEXT("NexoraSmokeTest"));
}
