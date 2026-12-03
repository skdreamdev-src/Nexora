// Copyright Nexora project.
#include "Tracking/NexoraFollowTest.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NexoraLog.h"
#include "Settings/NexoraGraphicsSubsystem.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "UI/NexoraFrontEnd.h"
#include "UnrealClient.h"

bool UNexoraFollowTest::ShouldCreateSubsystem(UObject* Outer) const
{
	float Dummy = 0.f;
	return FParse::Value(FCommandLine::Get(), TEXT("NexoraFollowSmoke="), Dummy);
}

void UNexoraFollowTest::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FParse::Value(FCommandLine::Get(), TEXT("NexoraFollowSmoke="), Seconds);
	Started = LastTime = FPlatformTime::Seconds();
	if (UPlayerTrackingSubsystem* T = Collection.InitializeDependency<UPlayerTrackingSubsystem>())
	{
		EventHandle = T->OnTrackingEvent.AddUObject(this, &UNexoraFollowTest::HandleEvent);
	}
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UNexoraFollowTest::Tick), 0.f);
}

void UNexoraFollowTest::Deinitialize()
{
	FTSTicker::RemoveTicker(TickHandle);
	Super::Deinitialize();
}

void UNexoraFollowTest::HandleEvent(const FTrackingMessage& M)
{
	const int32 I = static_cast<int32>(M.Event);
	if (Ready >= 0.0 && I < UE_ARRAY_COUNT(Counts))
	{
		++Counts[I];
	}
}

bool UNexoraFollowTest::Tick(float)
{
	const double Now = FPlatformTime::Seconds();
	const double Ms = (Now - LastTime) * 1000.0;
	LastTime = Now;
	if (bDone)
	{
		return true;
	}
	const UPlayerTrackingSubsystem* T = GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>();
	const UNexoraFrontEndSubsystem* Front = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	const FNexoraPlayerPose* P = T ? T->GetFreshPose() : nullptr;
	if (Ready < 0.0)
	{
		const bool bPlaying = PC && PC->GetPawn() && Front && !Front->IsOpen();
		if (bPlaying && P && P->State == ENexoraPoseState::Ok && Now - Started > 6.0)
		{
			Ready = Now;
			PosesAtReady = T->GetPosesReceived();
			NexoraReportSmoke(FString::Printf(TEXT("NEXORA_FOLLOW_SMOKE ready after=%.0fs camera_fps=%.0f"), Now - Started, P->Fps));
		}
		else if (Now - Started > 180.0)
		{
			Finish(!bPlaying ? TEXT("no game is running") : !P ? TEXT("no pose stream") : TEXT("the player was not found"));
		}
		return true;
	}
	++Frames;
	SumMs += Ms;
	WorstMs = FMath::Max(WorstMs, Ms);
	LiveFrames += P && P->Arms[0].bValid && P->Arms[1].bValid ? 1 : 0;
	SumAgeMs += P ? (Now - P->ReceivedAt) * 1000.0 + P->CaptureLatencyMs : 0.0;
	constexpr int32 MaxShots = 10;
	if (Shots < MaxShots && Now - Ready > (Shots + 0.5) * Seconds / MaxShots)
	{
		FString Id;
		FParse::Value(FCommandLine::Get(), TEXT("NexoraHubLaunch="), Id);
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Smoke") / FString::Printf(TEXT("NexoraFollow_%s_%d.png"), *Id, Shots));
		FScreenshotRequest::RequestScreenshot(Path, true, false);
		if (P)
		{
			NexoraReportSmoke(FString::Printf(TEXT("NEXORA_FOLLOW_SHOT activity=%s n=%d film_ms=%.0f"), *Id, Shots, P->SenderMs - P->CaptureLatencyMs));
		}
		++Shots;
	}
	if (Now - Ready > Seconds)
	{
		const double Live = Frames > 0 ? static_cast<double>(LiveFrames) / Frames : 0.0;
		Finish(T->GetPosesRejected() > 0 ? TEXT("pose datagrams were rejected") : Live < 0.8 ? TEXT("arms were live less than 80 % of the time") : TEXT(""));
	}
	return true;
}

void UNexoraFollowTest::Finish(const FString& Failure)
{
	bDone = true;
	const UPlayerTrackingSubsystem* T = GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>();
	const UNexoraGraphicsSubsystem* G = GetGameInstance()->GetSubsystem<UNexoraGraphicsSubsystem>();
	FString Id;
	FParse::Value(FCommandLine::Get(), TEXT("NexoraHubLaunch="), Id);
	auto C = [this](ETrackingEventType E) { return Counts[static_cast<int32>(E)]; };
	const double N = FMath::Max(1, Frames);
	NexoraReportSmoke(FString::Printf(
		TEXT("NEXORA_FOLLOW_SMOKE activity=%s result=%s poses=%d rejected=%d pose_hz=%.1f arms_live=%.2f age_ms=%.0f left_punches=%d right_punches=%d guards=%d slips_left=%d slips_right=%d avg_fps=%.1f worst_ms=%.0f graphics=%s%s%s"),
		*Id, Failure.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), T ? T->GetPosesReceived() - PosesAtReady : 0, T ? T->GetPosesRejected() : 0,
		T && Ready >= 0.0 ? (T->GetPosesReceived() - PosesAtReady) / FMath::Max(0.1, FPlatformTime::Seconds() - Ready) : 0.0, LiveFrames / N, SumAgeMs / N,
		C(ETrackingEventType::LeftPunch), C(ETrackingEventType::RightPunch), C(ETrackingEventType::GuardOn), C(ETrackingEventType::DodgeLeft), C(ETrackingEventType::DodgeRight),
		SumMs > 0.0 ? 1000.0 * N / SumMs : 0.0, WorstMs, G ? UNexoraGraphicsSubsystem::LevelName(G->GetLevel()) : TEXT("-"),
		Failure.IsEmpty() ? TEXT("") : TEXT(" failure="), *Failure));
	FPlatformMisc::RequestExitWithStatus(false, Failure.IsEmpty() ? 0 : 1, TEXT("NexoraFollowSmoke"));
}
