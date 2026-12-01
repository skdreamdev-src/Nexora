// Copyright Nexora project.
#include "Reflex/NexoraReflexGameMode.h"

#include "Activities/NexoraActivity.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NexoraLog.h"
#include "NexoraTime.h"
#include "Reflex/NexoraReflexActors.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UI/NexoraFrontEnd.h"
#include "UnrealClient.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

namespace
{
	USoundBase* LoadSound(const TCHAR* Relative)
	{
		const FString Name = FPaths::GetBaseFilename(Relative);
		return LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Nexora/Audio/%s.%s"), Relative, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
}

ANexoraReflexGameMode::ANexoraReflexGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	DefaultPawnClass = ANexoraDrillPawn::StaticClass();
	PlayerControllerClass = ANexoraReflexPlayerController::StaticClass();
	HUDClass = ANexoraReflexHUD::StaticClass();
}

void ANexoraReflexGameMode::StartPlay()
{
	Super::StartPlay();
	bSmoke = FParse::Param(FCommandLine::Get(), TEXT("NexoraDrillSmoke"));
	TickSound = LoadSound(TEXT("Ui/UI_Tick"));
	BackSound = LoadSound(TEXT("Ui/UI_Back"));
	BellStart = LoadSound(TEXT("Sfx/SFX_BellStart"));
	BellEnd = LoadSound(TEXT("Sfx/SFX_BellEnd"));
	for (int32 i = 1; i <= 5; ++i)
	{
		if (USoundBase* S = LoadSound(*FString::Printf(TEXT("Sfx/SFX_PunchBlocked_%02d"), i))) HitSounds.Add(S);
	}

	// The board stands where the opponent usually is; the opponent steps back to his corner and watches.
	FTransform Start = FTransform::Identity;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		Start = It->GetActorTransform();
		break;
	}
	const FVector Fwd = Start.GetRotation().GetForwardVector();
	const FVector Right = Start.GetRotation().GetRightVector();
	FVector Floor = Start.GetLocation() - FVector(0, 0, 90.f);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start.GetLocation(), Start.GetLocation() - FVector(0, 0, 400.f), ECC_Visibility))
	{
		Floor = Hit.ImpactPoint;
	}
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Board = GetWorld()->SpawnActor<ANexoraReflexBoard>(ANexoraReflexBoard::StaticClass(), Floor + Fwd * 175.f, (-Fwd).Rotation(), P);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("NexoraCharacter")))
		{
			It->SetActorLocation(Floor + Fwd * 260.f + Right * 150.f);
		}
	}

	if (bSmoke)
	{
		FReflexConfig C;
		C.CountdownSeconds = 1.f;
		C.SessionSeconds = 20.f;
		Model.Reset(C, 4242);
		UE_LOG(LogNexora, Display, TEXT("NEXORA_DRILL_SMOKE started"));
		Model.Start();
	}
	else
	{
		StartDrill();
	}
	if (UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>())
	{
		TWeakObjectPtr<ANexoraReflexGameMode> Self = this;
		F->TryStartInPlace = [Self](FName Id)
		{
			if (Id != TEXT("ReflexLights") || !Self.IsValid()) return false;
			Self->StartDrill();
			return true;
		};
	}
}

void ANexoraReflexGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(ResultsTimer);
	if (UNexoraFrontEndSubsystem* F = GetGameInstance() ? GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>() : nullptr)
	{
		F->CloseAll();
		F->TryStartInPlace = nullptr;
	}
	Super::EndPlay(Reason);
}

void ANexoraReflexGameMode::StartDrill()
{
	if (UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>())
	{
		F->CloseAll();
	}
	GetWorldTimerManager().ClearTimer(ResultsTimer);
	Model.Reset(FReflexConfig(), static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	Model.Start();
	UE_LOG(LogNexora, Log, TEXT("Reflex Lights: drill started (%.0f s)"), Model.GetConfig().SessionSeconds);
}

void ANexoraReflexGameMode::Act(EReflexCue Move)
{
	if (ANexoraDrillPawn* Pawn = Cast<ANexoraDrillPawn>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		switch (Move)
		{
		case EReflexCue::PunchLeft: Pawn->Punch(0); break;
		case EReflexCue::PunchRight: Pawn->Punch(1); break;
		case EReflexCue::SlipLeft: Pawn->Slip(-1.f); break;
		case EReflexCue::SlipRight: Pawn->Slip(1.f); break;
		case EReflexCue::Guard: Pawn->SetGuard(true); break;
		default: break;
		}
	}
	Model.Act(Move);
}

void ANexoraReflexGameMode::PlayCue(USoundBase* Sound, float Volume, float Pitch)
{
	if (Sound)
	{
		UGameplayStatics::PlaySound2D(this, Sound, Volume, Pitch);
		if (NexoraTime::CueLogEnabled())
		{
			UE_LOG(LogNexora, Display, TEXT("NEXORA_CUE frame=%llu sound=%s pitch=%.3f db=%.2f space=1"), static_cast<unsigned long long>(GFrameCounter),
				*Sound->GetName(), Pitch, 20.f * FMath::LogX(10.f, FMath::Max(Volume, 0.001f)));
		}
	}
}

void ANexoraReflexGameMode::HandleEvent(const FReflexEvent& E)
{
	ANexoraReflexHUD* HUD = nullptr;
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		HUD = PC->GetHUD<ANexoraReflexHUD>();
	}
	switch (E.Type)
	{
	case EReflexEventType::Go: PlayCue(BellStart); break;
	case EReflexEventType::CueShown: PlayCue(TickSound, 0.8f, E.Cue == EReflexCue::Guard ? 0.8f : 1.1f); break;
	case EReflexEventType::Hit:
		if (HitSounds.Num()) PlayCue(HitSounds[HitSoundIndex++ % HitSounds.Num()], 0.9f, 1.f + 0.02f * FMath::Min(E.Streak, 10));
		if (Board) Board->Flash(true);
		if (HUD) HUD->NoteResult(E);
		break;
	case EReflexEventType::Wrong:
	case EReflexEventType::Late:
		PlayCue(BackSound, 0.9f);
		if (Board) Board->Flash(false);
		if (HUD) HUD->NoteResult(E);
		break;
	case EReflexEventType::Finished:
		PlayCue(BellEnd);
		if (!bSmoke)
		{
			GetWorldTimerManager().SetTimer(ResultsTimer, this, &ANexoraReflexGameMode::ShowResults, 1.5f, false);
		}
		break;
	default:
		break;
	}
}

void ANexoraReflexGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Model.Tick(FMath::Min(DeltaSeconds, 0.25f));
	TArray<FReflexEvent> Events;
	Model.ConsumeEvents(Events);
	for (const FReflexEvent& E : Events)
	{
		HandleEvent(E);
	}
	const FReflexSnapshot S = Model.MakeSnapshot();
	if (Board)
	{
		Board->ShowCue(S.Cue, S.CueProgress);
	}
	if (bSmoke && !bSmokeDone)
	{
		SmokeStep(DeltaSeconds);
	}
}

void ANexoraReflexGameMode::ShowPauseMenu()
{
	UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	const FReflexSnapshot S = Model.MakeSnapshot();
	if (!F || F->IsOpen())
	{
		return;
	}
	if (S.Phase != EReflexPhase::Countdown && S.Phase != EReflexPhase::Running)
	{
		ShowResults();
		return;
	}
	Model.SetPaused(true);
	TWeakObjectPtr<ANexoraReflexGameMode> Self = this;
	auto Resume = [Self, F]() { F->CloseAll(); if (Self.IsValid()) Self->Model.SetPaused(false); };
	FNexoraMenu M;
	M.Name = TEXT("pause");
	M.Title = LOCTEXT("Paused", "PAUSED");
	M.Subtitle = LOCTEXT("PausedSub", "Reflex Lights. Nothing happens while paused.");
	M.Items.Add({ LOCTEXT("Resume", "Resume"), FText(), FText(), Resume });
	M.Items.Add({ LOCTEXT("Restart", "Restart the drill"), FText(), FText(), [Self]() { if (Self.IsValid()) Self->StartDrill(); } });
	M.Items.Add({ LOCTEXT("Settings", "Settings"), FText(), FText(), [F]() { F->ShowSettings(); } });
	M.Items.Add({ LOCTEXT("Hub", "Back to the hub"), FText(), FText(), [Self]() { if (Self.IsValid()) FNexoraActivityRegistry::ReturnToHub(Self.Get()); } });
	M.OnBack = Resume;
	F->ShowMenu(M);
}

void ANexoraReflexGameMode::ShowResults()
{
	UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (!F)
	{
		return;
	}
	const FReflexSnapshot S = Model.MakeSnapshot();
	const int32 Answered = S.Hits + S.Wrong + S.Late;
	auto CueLine = [&S](EReflexCue C)
	{
		const int32 I = static_cast<int32>(C);
		return FString::Printf(TEXT("%s %d/%d"), FReflexDrillModel::CueName(C), S.HitsByCue[I], S.CuesByCue[I]);
	};
	TWeakObjectPtr<ANexoraReflexGameMode> Self = this;
	FNexoraMenu M;
	M.Name = TEXT("results");
	M.Title = LOCTEXT("Results", "REFLEX LIGHTS - RESULTS");
	M.Subtitle = LOCTEXT("ResultsSub", "Reaction times are measured from the lamp to your move as the game received it (camera latency included).");
	M.Body = {
		FText::Format(LOCTEXT("RScore", "Score   {0}"), S.Score),
		FText::Format(LOCTEXT("RHits", "Hits   {0} of {1} ({2}%)   best streak {3}"), S.Hits, S.Cues, Answered > 0 ? FMath::RoundToInt(100.f * S.Hits / S.Cues) : 0, S.BestStreak),
		FText::Format(LOCTEXT("RTime", "Reaction   average {0} ms, best {1} ms"), FMath::RoundToInt(S.AverageReactionMs), FMath::RoundToInt(S.BestReactionMs)),
		FText::FromString(FString::Printf(TEXT("By lamp   %s   %s   %s   %s   %s"), *CueLine(EReflexCue::PunchLeft), *CueLine(EReflexCue::PunchRight),
			*CueLine(EReflexCue::SlipLeft), *CueLine(EReflexCue::SlipRight), *CueLine(EReflexCue::Guard))),
	};
	M.Items.Add({ LOCTEXT("Again", "Again"), FText(), FText(), [Self]() { if (Self.IsValid()) Self->StartDrill(); } });
	M.Items.Add({ LOCTEXT("ToHub", "Back to the hub"), FText(), FText(), [Self]() { if (Self.IsValid()) FNexoraActivityRegistry::ReturnToHub(Self.Get()); } });
	M.OnBack = [Self]() { if (Self.IsValid()) FNexoraActivityRegistry::ReturnToHub(Self.Get()); };
	F->ReplaceWith(M);
}

// ---------------------------------------------------------------- smoke test

void ANexoraReflexGameMode::SmokeStep(float DeltaSeconds)
{
	const double Now = FPlatformTime::Seconds();
	if (SmokeStart < 0.0)
	{
		SmokeStart = Now;
	}
	if (Now - SmokeStart > 600.0) // a hang guard in wall-clock time; frame-by-frame captures run slower than real time
	{
		FinishSmoke(TEXT("timed out"));
		return;
	}
	const FReflexSnapshot S = Model.MakeSnapshot();
	if (S.Phase == EReflexPhase::Running)
	{
		if (S.Cue != EReflexCue::None)
		{
			bSmokeLitSeen |= Board && Board->GetLampLevel(S.Cue) > 0.5f;
			SmokeCueAge = SmokeCueAge < 0.f ? 0.f : SmokeCueAge + DeltaSeconds;
			if (!bSmokeShotBoard && SmokeCueAge > 0.05f && Board && Board->GetLampLevel(S.Cue) > 0.5f && !FScreenshotRequest::IsScreenshotRequested())
			{
				bSmokeShotBoard = true;
				FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke/NexoraDrill_Board.png")), true, false);
			}
			// A scripted player: answers after 350 ms; every tenth answer is deliberately wrong.
			if (SmokeCueAge >= 0.35f)
			{
				++SmokeAnswers;
				const EReflexCue Wrong = S.Cue == EReflexCue::PunchLeft ? EReflexCue::PunchRight : EReflexCue::PunchLeft;
				Act(SmokeAnswers % 10 == 0 ? Wrong : S.Cue);
				SmokeCueAge = -1.f;
				if (ANexoraDrillPawn* Pawn = Cast<ANexoraDrillPawn>(UGameplayStatics::GetPlayerPawn(this, 0)))
				{
					Pawn->SetGuard(false);
				}
			}
		}
		else
		{
			SmokeCueAge = -1.f;
		}
		return;
	}
	if (S.Phase == EReflexPhase::Finished)
	{
		UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
		if (SmokeStage == 0)
		{
			SmokeStage = 1;
			SmokeResultsTime = Now;
			ShowResults();
		}
		else if (SmokeStage == 1 && Now - SmokeResultsTime > 1.5 && !FScreenshotRequest::IsScreenshotRequested())
		{
			SmokeStage = 2;
			SmokeResultsTime = Now;
			FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke/NexoraDrill_Results.png")), true, false);
		}
		else if (SmokeStage == 2 && Now - SmokeResultsTime > 1.0 && !FScreenshotRequest::IsScreenshotRequested())
		{
			FString Failure;
			if (S.Cues < 8) Failure = FString::Printf(TEXT("only %d cues in 20 s"), S.Cues);
			else if (S.Hits < S.Cues * 0.7f) Failure = FString::Printf(TEXT("only %d hits of %d"), S.Hits, S.Cues);
			else if (S.Wrong < 1) Failure = TEXT("the deliberately wrong answers were not counted");
			else if (S.AverageReactionMs < 300.f || S.AverageReactionMs > 700.f) Failure = FString::Printf(TEXT("average reaction %.0f ms, expected about 350-450"), S.AverageReactionMs);
			else if (!bSmokeLitSeen) Failure = TEXT("the board never lit a lamp");
			else if (!F || F->GetScreenName() != TEXT("results")) Failure = TEXT("no results screen");
			FinishSmoke(Failure);
		}
	}
}

void ANexoraReflexGameMode::FinishSmoke(const FString& Failure)
{
	bSmokeDone = true;
	const FReflexSnapshot S = Model.MakeSnapshot();
	UE_LOG(LogNexora, Display, TEXT("NEXORA_DRILL_SMOKE result=%s cues=%d hits=%d wrong=%d late=%d false_starts=%d score=%d avg_ms=%.0f best_streak=%d%s%s"),
		Failure.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), S.Cues, S.Hits, S.Wrong, S.Late, S.FalseStarts, S.Score, S.AverageReactionMs, S.BestStreak,
		Failure.IsEmpty() ? TEXT("") : TEXT(" failure="), *Failure);
	GLog->Flush();
	FPlatformMisc::RequestExitWithStatus(false, Failure.IsEmpty() ? 0 : 1, TEXT("NexoraDrillSmoke"));
}

#undef LOCTEXT_NAMESPACE
