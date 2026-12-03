// Copyright Nexora project.
#include "Games/NexoraGoalkeeper.h"

#include "Components/StaticMeshComponent.h"
#include "HAL/PlatformTime.h"
#include "Settings/NexoraUserSettings.h"
#include "Sound/SoundBase.h"
#include "Visual/NexoraShapeKit.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

using namespace NexoraShapes;

namespace
{
	constexpr float KeeperMachineX = 380.f;
	const FVector KeeperMuzzle(KeeperMachineX - 38.f, 0.f, 104.f);
	const FLinearColor KeeperAmber(1.f, 0.6f, 0.1f);
}

// ---------------------------------------------------------------- rig

FVector AGoalRig::TargetFor(EShotAim Aim)
{
	switch (Aim)
	{
	case EShotAim::Left: return FVector(28.f, -72.f, 118.f);
	case EShotAim::Right: return FVector(28.f, 72.f, 118.f);
	default: return FVector(28.f, 0.f, 172.f);
	}
}

AGoalRig::AGoalRig()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	auto Part = [this](const FString& Name, EShape Shape, TArray<TObjectPtr<UStaticMeshComponent>>& Into, bool bShadow = true)
	{
		UStaticMeshComponent* P = CreatePart(this, Root, *Name, Shape, bShadow);
		Into.Add(P);
		return P;
	};
	// The machine: four legs, a body, a top bar with the aim lamps, and a barrel toward the player.
	for (int32 i = 0; i < 4; ++i)
	{
		const float X = KeeperMachineX + (i < 2 ? -22.f : 22.f), Y = (i % 2 == 0) ? -22.f : 22.f;
		PlaceRod(Part(FString::Printf(TEXT("Leg%d"), i), EShape::Cylinder, Machine), FVector(X, Y, 0.f), FVector(X, Y, 75.f), 5.f);
	}
	PlaceBox(Part(TEXT("Body"), EShape::Cube, Machine), FVector(KeeperMachineX, 0.f, 98.f), FVector(70.f, 56.f, 46.f));
	PlaceBox(Part(TEXT("LampBar"), EShape::Cube, Machine), FVector(KeeperMachineX - 10.f, 0.f, 140.f), FVector(10.f, 96.f, 22.f));
	PlaceRod(Part(TEXT("LampPost"), EShape::Cylinder, Machine), FVector(KeeperMachineX - 6.f, 0.f, 120.f), FVector(KeeperMachineX - 6.f, 0.f, 133.f), 5.f);
	Barrel = CreatePart(this, Root, TEXT("Barrel"), EShape::Cylinder);
	PlaceRod(Barrel, FVector(KeeperMachineX - 10.f, 0.f, 104.f), KeeperMuzzle, 28.f);
	for (int32 i = 0; i < 3; ++i)
	{
		UStaticMeshComponent* L = CreatePart(this, Root, *FString::Printf(TEXT("AimLamp%d"), i), EShape::Cylinder, false);
		L->SetRelativeTransform(FTransform(FRotator(90.f, 0.f, 0.f), FVector(KeeperMachineX - 15.5f, -31.f + 31.f * i, 140.f), FVector(0.2f, 0.2f, 0.02f)));
		AimLamps.Add(L);
	}
	Ball = CreatePart(this, Root, TEXT("Ball"), EShape::Sphere, false);
	Ball->SetRelativeScale3D(FVector(0.22f));
	Ball->SetVisibility(false);
	// Field lines: the box in front of the goal and the penalty spot.
	auto Line = [&](const FString& Name, const FVector& C, const FVector& Size)
	{
		PlaceBox(Part(Name, EShape::Cube, Lines, false), C, Size);
	};
	Line(TEXT("BoxFront"), FVector(190.f, 0.f, 0.4f), FVector(6.f, 470.f, 0.8f));
	Line(TEXT("BoxLeft"), FVector(95.f, -235.f, 0.4f), FVector(190.f, 6.f, 0.8f));
	Line(TEXT("BoxRight"), FVector(95.f, 235.f, 0.4f), FVector(190.f, 6.f, 0.8f));
	UStaticMeshComponent* Spot = CreatePart(this, Root, TEXT("Spot"), EShape::Cylinder, false);
	PlaceBox(Spot, FVector(KeeperMachineX - 70.f, 0.f, 0.4f), FVector(18.f, 18.f, 0.8f));
	Lines.Add(Spot);
}

void AGoalRig::BeginPlay()
{
	Super::BeginPlay();
	for (UStaticMeshComponent* P : Machine)
	{
		ApplySurface(P, FLinearColor(0.12f, 0.32f, 0.18f), 0.4f, 0.5f);
	}
	ApplySurface(Barrel, FLinearColor(0.02f, 0.02f, 0.025f), 0.3f, 0.8f);
	ApplySurface(Ball, FLinearColor(0.92f, 0.92f, 0.9f), 0.45f);
	for (UStaticMeshComponent* L : Lines)
	{
		ApplySurface(L, FLinearColor(0.9f, 0.9f, 0.88f), 0.7f, 0.f, FLinearColor::White * 8.f);
	}
}

void AGoalRig::ShowState(const FKeeperSnapshot& S)
{
	Shown = S;
}

void AGoalRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	const FKeeperSnapshot& S = Shown;
	const bool bRunning = S.Phase == EDrillPhase::Running;
	for (int32 i = 0; i < 3; ++i)
	{
		FLinearColor E = FLinearColor::Black;
		if (bRunning && static_cast<int32>(S.Aim) == i)
		{
			if (S.Stage == EShotStage::Aiming)
			{
				E = KeeperAmber * (150.f + 700.f * FMath::Clamp(S.StageTime / FMath::Max(S.StageDuration, 0.01f), 0.f, 1.f));
			}
			else if (S.Stage == EShotStage::Flying)
			{
				E = FLinearColor::White * 400.f;
			}
		}
		ApplySurface(AimLamps[i], FLinearColor(0.04f, 0.04f, 0.045f), 0.25f, 0.f, E);
	}
	FVector P = KeeperMuzzle;
	bool bShow = false;
	if (bRunning && S.Stage == EShotStage::Aiming)
	{
		bShow = true; // loaded in the barrel
	}
	else if (bRunning && S.Stage == EShotStage::Flying)
	{
		const float T = FMath::Clamp(S.StageTime / FMath::Max(S.StageDuration, 0.01f), 0.f, 1.f);
		P = FMath::Lerp(KeeperMuzzle, TargetFor(S.Aim), T) + FVector(0.f, 0.f, 140.f * T * (1.f - T));
		bShow = true;
	}
	else if (S.Record.Num() > 0 && S.Stage == EShotStage::Waiting && S.StageTime < 0.7f && S.Phase != EDrillPhase::Ready)
	{
		const float T = S.StageTime / 0.7f;
		const FVector Target = TargetFor(S.Aim);
		const float Side = S.Aim == EShotAim::Left ? -1.f : S.Aim == EShotAim::Right ? 1.f : 0.f;
		// Saved: knocked back up and away. Goal: on past the keeper into the net.
		P = S.Record.Last() ? Target + FVector(170.f * T, Side * 70.f * T, 120.f * T - 160.f * T * T) : Target + FVector(-220.f * T, Side * 20.f * T, -30.f * T);
		bShow = true;
	}
	// A goal goes past the player's head, not through the eyes (a mesh around the camera also cost
	// up to two seconds on integrated graphics).
	bShow = bShow && (P.X > 52.f || FVector2D(P.Y, P.Z - 165.f).Size() > 75.f);
	Ball->SetVisibility(bShow);
	if (bShow)
	{
		Ball->SetRelativeLocationAndRotation(P, FRotator(Clock * 400.f, Clock * 250.f, 0.f));
	}
}

// ---------------------------------------------------------------- game mode

ANexoraGoalkeeperGameMode::ANexoraGoalkeeperGameMode()
{
	ActivityId = TEXT("Goalkeeper");
	Title = LOCTEXT("KeeperTitle", "Goalkeeper");
}

void ANexoraGoalkeeperGameMode::SetupScene()
{
	SoundKick = LoadGameSound(TEXT("Sfx/SFX_Kick"));
	SoundWhistle = LoadGameSound(TEXT("Sfx/SFX_Whistle"));
	for (int32 i = 1; i <= 5; ++i)
	{
		if (USoundBase* S = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_PunchBlocked_%02d"), i))) SaveSounds.Add(S);
		if (USoundBase* W = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_Whoosh_%02d"), i))) Whooshes.Add(W);
	}
	Rig = SpawnProp<AGoalRig>();
}

void ANexoraGoalkeeperGameMode::BeginSession()
{
	FKeeperConfig C;
	if (bSmoke)
	{
		C.CountdownSeconds = 1.f;
		Model.Reset(C, 2024);
	}
	else
	{
		const float K = DifficultyFactor();
		C.FlightStart /= K;
		C.FlightEnd /= K;
		C.AimStart /= K;
		C.AimEnd /= K;
		Model.Reset(C, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	}
	Model.Start();
	SmokeActedShot = -1;
}

void ANexoraGoalkeeperGameMode::TickSession(float DeltaSeconds)
{
	Model.Tick(DeltaSeconds);
	TArray<FKeeperEvent> Events;
	Model.ConsumeEvents(Events);
	for (const FKeeperEvent& E : Events)
	{
		switch (E.Type)
		{
		case EKeeperEventType::Go: PlayCue(SoundWhistle ? SoundWhistle.Get() : SoundBellStart.Get()); break;
		case EKeeperEventType::Kick: PlayCue(SoundKick ? SoundKick.Get() : SoundTick.Get(), 1.f); break;
		case EKeeperEventType::Saved:
			if (SaveSounds.Num()) PlayCue(SaveSounds[SoundIndex++ % SaveSounds.Num()], 1.f, 1.05f);
			PlayCue(SoundSelect, 0.8f);
			Feedback(FString::Printf(TEXT("SAVED!  +%d"), E.Points), FLinearColor(0.3f, 1.f, 0.45f));
			break;
		case EKeeperEventType::Goal:
			if (Whooshes.Num()) PlayCue(Whooshes[SoundIndex++ % Whooshes.Num()], 0.9f, 0.8f);
			PlayCue(SoundBack, 0.9f);
			Feedback(E.bTooLate ? FString::Printf(TEXT("GOAL - it went %s"), FGoalkeeperModel::AimName(E.Aim)) : FString(TEXT("GOAL - wrong way")), FLinearColor(1.f, 0.3f, 0.25f));
			break;
		case EKeeperEventType::Early: Feedback(TEXT("WAIT FOR THE KICK"), FLinearColor(1.f, 0.6f, 0.15f)); break;
		case EKeeperEventType::Finished: PlayCue(SoundWhistle ? SoundWhistle.Get() : SoundBellEnd.Get(), 1.f, 0.9f); break;
		default: break;
		}
	}
	if (Rig)
	{
		Rig->ShowState(Model.MakeSnapshot());
	}
}

void ANexoraGoalkeeperGameMode::FillHud(FNexoraDrillHud& Out) const
{
	const FKeeperSnapshot S = Model.MakeSnapshot();
	const int32 Total = Model.GetConfig().Shots;
	Out.Title = TEXT("GOALKEEPER");
	Out.Status = FString::Printf(TEXT("Shot %d/%d     saves %d     goals %d     %d pts"), FMath::Min(S.Shot + 1, Total), Total, S.Saves, S.Goals, S.Score);
	Out.Instructions = TEXT("Watch the machine's lamp. After the kick: left or right punch (or slip) to dive that way, guard to catch a high ball in the middle.");
	const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	if (S.Phase == EDrillPhase::Running && S.Stage == EShotStage::Aiming)
	{
		// The lamp is the read; with high-contrast warnings the aim is also written on screen.
		Out.Call = Settings && Settings->bHighContrastTelegraph ? FString::Printf(TEXT("%s!"), FGoalkeeperModel::AimName(S.Aim)) : FString(TEXT("WATCH THE LAMP"));
		Out.CallColor = FLinearColor(1.f, 0.7f, 0.25f);
	}
	FString Record;
	for (int32 i = 0; i < Total; ++i)
	{
		Record += i < S.Record.Num() ? (S.Record[i] ? TEXT("O ") : TEXT("X ")) : TEXT(". ");
	}
	Out.Footer = FString::Printf(TEXT("Shots  %s   (O saved, X goal)"), *Record);
	Out.Hints = TEXT("Q / E or A / D dive   SPACE catch high   Esc pause   (or the webcam)");
}

void ANexoraGoalkeeperGameMode::GetResults(TArray<FText>& OutLines) const
{
	const FKeeperSnapshot S = Model.MakeSnapshot();
	const int32 Total = Model.GetConfig().Shots;
	const FText Rating = S.Saves >= Total - 1 ? LOCTEXT("KRWall", "A wall.") : S.Saves >= Total * 0.7f ? LOCTEXT("KRSafe", "Safe hands.")
		: S.Saves >= Total * 0.5f ? LOCTEXT("KRKeeper", "A solid keeper.") : LOCTEXT("KRRookie", "Rookie - read the lamp a little earlier.");
	OutLines = {
		FText::Format(LOCTEXT("KScore", "Score   {0}"), S.Score),
		FText::Format(LOCTEXT("KSaves", "Saves   {0} of {1}   {2}"), S.Saves, Total, Rating),
		FText::Format(LOCTEXT("KReact", "Average reaction after the kick   {0} ms   best streak {1}"), FMath::RoundToInt(S.AverageReactionMs), S.BestStreak),
	};
}

void ANexoraGoalkeeperGameMode::SmokeStep(float DeltaSeconds)
{
	const FKeeperSnapshot S = Model.MakeSnapshot();
	if (S.Phase != EDrillPhase::Running || S.Stage != EShotStage::Flying || S.StageTime < 0.3f || SmokeActedShot == S.Shot)
	{
		return;
	}
	SmokeActedShot = S.Shot;
	// A scripted keeper: the right dive 0.3 s after each kick, except shot 4 (wrong way) and shot 7 (no move).
	if (S.Shot == 6)
	{
		return;
	}
	EShotAim Dive = S.Aim;
	if (S.Shot == 3)
	{
		Dive = S.Aim == EShotAim::Left ? EShotAim::Right : EShotAim::Left;
	}
	Move(Dive == EShotAim::Left ? ENexoraMove::PunchLeft : Dive == EShotAim::Right ? ENexoraMove::PunchRight : ENexoraMove::Guard);
	if (Dive == EShotAim::Center)
	{
		GuardReleased();
	}
}

bool ANexoraGoalkeeperGameMode::SmokeWantsShot() const
{
	const FKeeperSnapshot S = Model.MakeSnapshot();
	return S.Shot >= 1 && S.Stage == EShotStage::Flying && S.StageTime > 0.2f;
}

FString ANexoraGoalkeeperGameMode::SmokeVerdict() const
{
	const FKeeperSnapshot S = Model.MakeSnapshot();
	if (S.Record.Num() != Model.GetConfig().Shots) return FString::Printf(TEXT("%d shots taken"), S.Record.Num());
	if (S.Saves != 8 || S.Goals != 2) return FString::Printf(TEXT("%d saves and %d goals, expected 8 and 2"), S.Saves, S.Goals);
	if (S.AverageReactionMs < 250.f || S.AverageReactionMs > 450.f) return FString::Printf(TEXT("average reaction %.0f ms, expected about 300"), S.AverageReactionMs);
	return FString();
}

FString ANexoraGoalkeeperGameMode::SmokeSummary() const
{
	const FKeeperSnapshot S = Model.MakeSnapshot();
	return FString::Printf(TEXT("shots=%d saves=%d goals=%d avg_ms=%.0f best_streak=%d score=%d"), S.Record.Num(), S.Saves, S.Goals, S.AverageReactionMs, S.BestStreak, S.Score);
}

#undef LOCTEXT_NAMESPACE
