// Copyright Nexora project.
#include "Drills/NexoraDrillFramework.h"

#include "Activities/NexoraActivity.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NexoraLog.h"
#include "NexoraTime.h"
#include "Settings/NexoraUserSettings.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "UI/NexoraFrontEnd.h"
#include "UnrealClient.h"
#include "Voice/NexoraVoiceSubsystem.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

ANexoraDrillGameModeBase::ANexoraDrillGameModeBase()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	DefaultPawnClass = ANexoraDrillPawn::StaticClass();
	PlayerControllerClass = ANexoraDrillPlayerController::StaticClass();
	HUDClass = ANexoraDrillHUD::StaticClass();
}

USoundBase* ANexoraDrillGameModeBase::LoadGameSound(const TCHAR* Relative)
{
	const FString Name = FPaths::GetBaseFilename(Relative);
	return LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Nexora/Audio/%s.%s"), Relative, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

void ANexoraDrillGameModeBase::StartPlay()
{
	Super::StartPlay();
	bSmoke = FParse::Param(FCommandLine::Get(), TEXT("NexoraDrillSmoke"));
	SoundBellStart = LoadGameSound(TEXT("Sfx/SFX_BellStart"));
	SoundBellEnd = LoadGameSound(TEXT("Sfx/SFX_BellEnd"));
	SoundTick = LoadGameSound(TEXT("Ui/UI_Tick"));
	SoundBack = LoadGameSound(TEXT("Ui/UI_Back"));
	SoundSelect = LoadGameSound(TEXT("Ui/UI_Select"));

	// The stage: the floor under the player start, looking into the ring.
	FTransform Start = FTransform::Identity;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		Start = It->GetActorTransform();
		break;
	}
	Fwd = Start.GetRotation().GetForwardVector().GetSafeNormal2D();
	Right = Start.GetRotation().GetRightVector().GetSafeNormal2D();
	Floor = Start.GetLocation() - FVector(0, 0, 90.f);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start.GetLocation(), Start.GetLocation() - FVector(0, 0, 400.f), ECC_Visibility))
	{
		Floor = Hit.ImpactPoint;
	}
	SetupScene();
	if (AActor* Character = FindCharacter())
	{
		PlaceCharacter(Character);
	}
	if (bVoiceInput)
	{
		if (UNexoraVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UNexoraVoiceSubsystem>())
		{
			Voice = V;
			VoiceHandle = V->OnUtterance.AddUObject(this, &ANexoraDrillGameModeBase::HandleUtterance);
		}
	}
	if (UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>())
	{
		TWeakObjectPtr<ANexoraDrillGameModeBase> Self = this;
		const FName Id = ActivityId;
		F->TryStartInPlace = [Self, Id](FName Wanted)
		{
			if (Wanted != Id || !Self.IsValid()) return false;
			Self->Restart();
			return true;
		};
	}
	if (bSmoke)
	{
		// The scripted players act on game time: a fixed 30 fps game clock makes their timing (and
		// the verdicts) independent of how fast this PC renders.
		if (!FApp::UseFixedTimeStep())
		{
			FApp::SetUseFixedTimeStep(true);
			FApp::SetFixedDeltaTime(1.0 / 30.0);
		}
		UE_LOG(LogNexora, Display, TEXT("NEXORA_GAME_SMOKE activity=%s started"), *ActivityId.ToString());
	}
	UE_LOG(LogNexora, Log, TEXT("%s: session starts"), *Title.ToString());
	BeginSession();
	LastPhase = GetPhase();
}

void ANexoraDrillGameModeBase::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(ResultsTimer);
	if (UNexoraVoiceSubsystem* V = Voice.Get())
	{
		V->OnUtterance.Remove(VoiceHandle);
	}
	if (UNexoraFrontEndSubsystem* F = GetGameInstance() ? GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>() : nullptr)
	{
		F->CloseAll();
		F->CloseChat();
		F->TryStartInPlace = nullptr;
	}
	Super::EndPlay(Reason);
}

FTransform ANexoraDrillGameModeBase::StageTransform() const
{
	return FTransform(Fwd.Rotation(), Floor);
}

bool ANexoraDrillGameModeBase::IsPlayedWithCamera() const
{
	const UPlayerTrackingSubsystem* T = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	const FNexoraPlayerPose* P = T ? T->GetFreshPose(3.0) : nullptr;
	return P && P->HasPerson();
}

float ANexoraDrillGameModeBase::DifficultyFactor() const
{
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	if (!S || FParse::Param(FCommandLine::Get(), TEXT("NexoraDrillSmoke")))
	{
		return 1.f; // smoke tests always play Normal
	}
	const float Camera = IsPlayedWithCamera() ? 0.72f : 1.f;
	return Camera * (S->Difficulty == ENexoraDifficulty::Easy ? 0.8f : S->Difficulty == ENexoraDifficulty::Hard ? 1.2f : 1.f);
}

AActor* ANexoraDrillGameModeBase::FindCharacter() const
{
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("NexoraCharacter")))
		{
			return *It;
		}
	}
	return nullptr;
}

void ANexoraDrillGameModeBase::PlaceCharacter(AActor* Character)
{
	PlaceCharacterAt(Character, 260.f, 150.f); // his corner, watching
}

void ANexoraDrillGameModeBase::PlaceCharacterAt(AActor* Character, float X, float Y) const
{
	if (!Character)
	{
		return;
	}
	const FVector Where = Floor + Fwd * X + Right * Y;
	// Keep whatever offset his rotation has from "facing the player start", turned to face the player.
	const float FacingStart = (-Fwd).Rotation().Yaw;
	const float FacingPlayer = (Floor - Where).GetSafeNormal2D().Rotation().Yaw;
	FRotator Rot = Character->GetActorRotation();
	Rot.Yaw += FacingPlayer - FacingStart;
	Character->SetActorLocationAndRotation(Where, Rot);
}

ANexoraDrillPawn* ANexoraDrillGameModeBase::GetDrillPawn() const
{
	return Cast<ANexoraDrillPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
}

void ANexoraDrillGameModeBase::PlayCue(USoundBase* Sound, float Volume, float Pitch)
{
	if (!Sound)
	{
		return;
	}
	UGameplayStatics::PlaySound2D(this, Sound, Volume, Pitch);
	if (NexoraTime::CueLogEnabled())
	{
		UE_LOG(LogNexora, Display, TEXT("NEXORA_CUE frame=%llu sound=%s pitch=%.3f db=%.2f space=1"), static_cast<unsigned long long>(GFrameCounter),
			*Sound->GetName(), Pitch, 20.f * FMath::LogX(10.f, FMath::Max(Volume, 0.001f)));
	}
}

// ---------------------------------------------------------------- input

void ANexoraDrillGameModeBase::Move(ENexoraMove M, float Delay)
{
	const UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (F && (F->IsOpen() || F->IsChatOpen()))
	{
		return; // menus and the chat box have the input
	}
	if (ANexoraDrillPawn* Pawn = GetDrillPawn())
	{
		switch (M)
		{
		case ENexoraMove::PunchLeft: Pawn->Punch(0); break;
		case ENexoraMove::PunchRight: Pawn->Punch(1); break;
		case ENexoraMove::SlipLeft: Pawn->Slip(-1.f); break;
		case ENexoraMove::SlipRight: Pawn->Slip(1.f); break;
		case ENexoraMove::Guard: Pawn->SetGuard(true); break;
		default: break;
		}
	}
	if (M == ENexoraMove::Guard)
	{
		OnGuard(true);
	}
	MoveDelay = Delay;
	OnMove(M);
	MoveDelay = 0.f;
}

void ANexoraDrillGameModeBase::GuardReleased()
{
	if (ANexoraDrillPawn* Pawn = GetDrillPawn())
	{
		Pawn->SetGuard(false);
	}
	OnGuard(false);
}

void ANexoraDrillGameModeBase::Option(int32 Index)
{
	const UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (!(F && F->IsOpen()))
	{
		OnOption(Index);
	}
}

void ANexoraDrillGameModeBase::Text(const FString& Line, bool bTyped)
{
	UE_LOG(LogNexora, Log, TEXT("%s: %s \"%s\""), *Title.ToString(), bTyped ? TEXT("typed") : TEXT("heard"), *Line);
	OnText(Line, bTyped);
}

void ANexoraDrillGameModeBase::HandleUtterance(const FNexoraUtterance& U)
{
	if (!U.bTyped)
	{
		Text(U.Text, false);
	}
}

void ANexoraDrillGameModeBase::Feedback(const FString& Message, const FLinearColor& Color)
{
	FeedbackText = Message;
	FeedbackColor = Color;
	FeedbackTime = NexoraTime::Now();
}

bool ANexoraDrillGameModeBase::GetFeedback(FString& OutText, FLinearColor& OutColor, float& OutAge) const
{
	OutText = FeedbackText;
	OutColor = FeedbackColor;
	OutAge = static_cast<float>(NexoraTime::Now() - FeedbackTime);
	return !FeedbackText.IsEmpty();
}

int32 ANexoraDrillGameModeBase::GetCountdownNumber() const
{
	return GetPhase() == EDrillPhase::Countdown ? FMath::Max(1, FMath::CeilToInt(GetPhaseRemaining())) : 0;
}

// ---------------------------------------------------------------- flow

void ANexoraDrillGameModeBase::Restart()
{
	if (UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>())
	{
		F->CloseAll();
	}
	GetWorldTimerManager().ClearTimer(ResultsTimer);
	FeedbackText.Reset();
	BeginSession();
	LastPhase = GetPhase();
}

void ANexoraDrillGameModeBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Step = FMath::Min(DeltaSeconds, 0.25f);
	TickSession(Step);
	const EDrillPhase Phase = GetPhase();
	if (Phase == EDrillPhase::Finished && LastPhase != EDrillPhase::Finished && !bSmoke)
	{
		GetWorldTimerManager().SetTimer(ResultsTimer, this, &ANexoraDrillGameModeBase::ShowResults, 1.5f, false);
	}
	LastPhase = Phase;
	if (bSmoke && !bSmokeDone)
	{
		SmokeDriver(Step);
	}
}

void ANexoraDrillGameModeBase::ShowPauseMenu()
{
	UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (!F || F->IsOpen())
	{
		return;
	}
	const EDrillPhase Phase = GetPhase();
	if (Phase != EDrillPhase::Countdown && Phase != EDrillPhase::Running)
	{
		ShowResults();
		return;
	}
	SetSessionPaused(true);
	TWeakObjectPtr<ANexoraDrillGameModeBase> Self = this;
	auto Resume = [Self, F]() { F->CloseAll(); if (Self.IsValid()) Self->SetSessionPaused(false); };
	FNexoraMenu M;
	M.Name = TEXT("pause");
	M.Title = LOCTEXT("Paused", "PAUSED");
	M.Subtitle = FText::Format(LOCTEXT("PausedSub", "{0}. Nothing happens while paused."), Title);
	M.Items.Add({ LOCTEXT("Resume", "Resume"), FText(), FText(), Resume });
	M.Items.Add({ LOCTEXT("Restart", "Restart"), LOCTEXT("RestartHint", "Start this game again from the beginning."), FText(), [Self]() { if (Self.IsValid()) Self->Restart(); } });
	M.Items.Add({ LOCTEXT("Settings", "Settings"), FText(), FText(), [F]() { F->ShowSettings(); } });
	M.Items.Add({ LOCTEXT("Controls", "Controls and safety"), FText(), FText(), [F]() { F->ShowControls(); } });
	M.Items.Add({ LOCTEXT("Hub", "Back to the hub"), FText(), FText(), [Self]() { if (Self.IsValid()) FNexoraActivityRegistry::ReturnToHub(Self.Get()); } });
	M.OnBack = Resume;
	F->ShowMenu(M);
}

void ANexoraDrillGameModeBase::ShowResults()
{
	UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (!F)
	{
		return;
	}
	F->CloseChat();
	TWeakObjectPtr<ANexoraDrillGameModeBase> Self = this;
	FNexoraMenu M;
	M.Name = TEXT("results");
	M.Title = FText::Format(LOCTEXT("Results", "{0} - RESULTS"), FText::FromString(Title.ToString().ToUpper()));
	M.Subtitle = LOCTEXT("ResultsSub", "Well played. Results are for this session only and are not stored.");
	GetResults(M.Body);
	M.Items.Add({ LOCTEXT("Again", "Again"), LOCTEXT("AgainHint", "Play this game again."), FText(), [Self]() { if (Self.IsValid()) Self->Restart(); } });
	M.Items.Add({ LOCTEXT("ToHub", "Back to the hub"), LOCTEXT("ToHubHint", "Choose another game."), FText(), [Self]() { if (Self.IsValid()) FNexoraActivityRegistry::ReturnToHub(Self.Get()); } });
	M.OnBack = [Self]() { if (Self.IsValid()) FNexoraActivityRegistry::ReturnToHub(Self.Get()); };
	F->ReplaceWith(M);
}

// ---------------------------------------------------------------- smoke test

void ANexoraDrillGameModeBase::TakeSmokeShot(const TCHAR* Suffix)
{
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Smoke/Nexora%s_%s.png"), *ActivityId.ToString(), Suffix));
	FScreenshotRequest::RequestScreenshot(Path, true, false);
	UE_LOG(LogNexora, Display, TEXT("NEXORA_GAME_SMOKE activity=%s screenshot %s"), *ActivityId.ToString(), Suffix);
}

void ANexoraDrillGameModeBase::SmokeDriver(float DeltaSeconds)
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
	const EDrillPhase Phase = GetPhase();
	if (Phase == EDrillPhase::Countdown || Phase == EDrillPhase::Running)
	{
		SmokeStep(DeltaSeconds);
		if (!bSmokePlayShot && SmokeWantsShot() && !FScreenshotRequest::IsScreenshotRequested())
		{
			bSmokePlayShot = true;
			TakeSmokeShot(TEXT("Play"));
		}
		return;
	}
	if (Phase != EDrillPhase::Finished)
	{
		return;
	}
	UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (SmokeStage == 0)
	{
		SmokeStage = 1;
		SmokeStageTime = Now;
		ShowResults();
	}
	else if (SmokeStage == 1 && Now - SmokeStageTime > 1.5 && !FScreenshotRequest::IsScreenshotRequested())
	{
		SmokeStage = 2;
		SmokeStageTime = Now;
		TakeSmokeShot(TEXT("Results"));
	}
	else if (SmokeStage == 2 && Now - SmokeStageTime > 1.0 && !FScreenshotRequest::IsScreenshotRequested())
	{
		FString Failure = SmokeVerdict();
		if (Failure.IsEmpty() && !bSmokePlayShot) Failure = TEXT("no in-play screenshot");
		if (Failure.IsEmpty() && (!F || F->GetScreenName() != TEXT("results"))) Failure = TEXT("no results screen");
		FinishSmoke(Failure);
	}
}

void ANexoraDrillGameModeBase::FinishSmoke(const FString& Failure)
{
	bSmokeDone = true;
	NexoraReportSmoke(FString::Printf(TEXT("NEXORA_GAME_SMOKE activity=%s result=%s %s%s%s"), *ActivityId.ToString(),
		Failure.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), *SmokeSummary(), Failure.IsEmpty() ? TEXT("") : TEXT(" failure="), *Failure));
	FPlatformMisc::RequestExitWithStatus(false, Failure.IsEmpty() ? 0 : 1, TEXT("NexoraGameSmoke"));
}

#undef LOCTEXT_NAMESPACE
