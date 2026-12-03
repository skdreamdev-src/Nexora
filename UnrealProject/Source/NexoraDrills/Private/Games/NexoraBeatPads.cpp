// Copyright Nexora project.
#include "Games/NexoraBeatPads.h"

#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "NexoraLog.h"
#include "NexoraTime.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "Visual/NexoraShapeKit.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

using namespace NexoraShapes;

// ---------------------------------------------------------------- rig

FLinearColor ABeatPadsRig::LaneColor(EBeatLane Lane)
{
	switch (Lane)
	{
	case EBeatLane::Guard: return FLinearColor(1.f, 0.15f, 0.12f);
	case EBeatLane::SlipLeft:
	case EBeatLane::SlipRight: return FLinearColor(1.f, 0.6f, 0.1f);
	default: return FLinearColor(0.2f, 0.85f, 1.f);
	}
}

FVector ABeatPadsRig::PadPosition(EBeatLane Lane)
{
	switch (Lane)
	{
	case EBeatLane::Left: return FVector(168.f, -33.f, 138.f);
	case EBeatLane::Right: return FVector(168.f, 33.f, 138.f);
	case EBeatLane::Guard: return FVector(172.f, 0.f, 184.f);
	case EBeatLane::SlipLeft: return FVector(162.f, -74.f, 120.f);
	default: return FVector(162.f, 74.f, 120.f);
	}
}

float ABeatPadsRig::PadSize(EBeatLane Lane)
{
	return Lane == EBeatLane::Left || Lane == EBeatLane::Right ? 34.f : Lane == EBeatLane::Guard ? 26.f : 22.f;
}

ABeatPadsRig::ABeatPadsRig()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	const FRotator Facing(90.f, 0.f, 0.f); // discs facing the player
	for (int32 l = 0; l < 5; ++l)
	{
		const EBeatLane Lane = static_cast<EBeatLane>(l);
		const FVector P = PadPosition(Lane);
		const float D = PadSize(Lane);
		UStaticMeshComponent* Bezel = CreatePart(this, Root, *FString::Printf(TEXT("Bezel%d"), l), EShape::Cylinder);
		Bezel->SetRelativeTransform(FTransform(Facing, P + FVector(1.5f, 0.f, 0.f), FVector((D + 6.f) / 100.f, (D + 6.f) / 100.f, 0.03f)));
		Bezels.Add(Bezel);
		UStaticMeshComponent* Pad = CreatePart(this, Root, *FString::Printf(TEXT("Pad%d"), l), EShape::Cylinder, false);
		Pad->SetRelativeTransform(FTransform(Facing, P, FVector(D / 100.f, D / 100.f, 0.035f)));
		Pads.Add(Pad);
		for (int32 r = 0; r < RingsPerLane; ++r)
		{
			// A note: a small glowing ball that flies into its pad and arrives on the beat.
			UStaticMeshComponent* Ring = CreatePart(this, Root, *FString::Printf(TEXT("Note%d_%d"), l, r), EShape::Sphere, false);
			Ring->SetRelativeScale3D(FVector(0.1f));
			Ring->SetVisibility(false);
			Rings.Add(Ring);
		}
		// A stand for each pad.
		UStaticMeshComponent* Arm = CreatePart(this, Root, *FString::Printf(TEXT("Arm%d"), l), EShape::Cylinder);
		PlaceRod(Arm, P + FVector(6.f, 0.f, 0.f), FVector(P.X + 26.f, P.Y * 0.6f, 60.f), 3.f);
		Structure.Add(Arm);
	}
	UStaticMeshComponent* Base = CreatePart(this, Root, TEXT("Base"), EShape::Cylinder);
	PlaceBox(Base, FVector(200.f, 0.f, 30.f), FVector(70.f, 70.f, 60.f));
	Structure.Add(Base);
	for (int32 s = 0; s < 2; ++s)
	{
		// Speaker stacks on both sides.
		UStaticMeshComponent* Box = CreatePart(this, Root, *FString::Printf(TEXT("Speaker%d"), s), EShape::Cube);
		PlaceBox(Box, FVector(320.f, s == 0 ? -185.f : 185.f, 70.f), FVector(55.f, 60.f, 140.f));
		Structure.Add(Box);
	}
	for (int32 i = 0; i < 8; ++i)
	{
		UStaticMeshComponent* L = CreatePart(this, Root, *FString::Printf(TEXT("BeatLight%d"), i), EShape::Cylinder, false);
		PlaceBox(L, FVector(250.f + 24.f * i, (i % 2 == 0) ? -45.f : 45.f, 0.8f), FVector(14.f, 14.f, 1.6f));
		BeatLights.Add(L);
	}
}

void ABeatPadsRig::BeginPlay()
{
	Super::BeginPlay();
	for (UStaticMeshComponent* B : Bezels)
	{
		ApplySurface(B, FLinearColor(0.55f, 0.57f, 0.6f), 0.25f, 1.f);
	}
	for (UStaticMeshComponent* S : Structure)
	{
		ApplySurface(S, FLinearColor(0.035f, 0.035f, 0.04f), 0.4f, 0.6f);
	}
}

void ABeatPadsRig::Flash(EBeatLane Lane, EBeatJudge Judge)
{
	const int32 L = static_cast<int32>(Lane);
	FlashLeft[L] = 0.22f;
	FlashJudge[L] = Judge;
}

void ABeatPadsRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const bool bRunning = Shown.Phase == EDrillPhase::Running;
	const float Pulse = bRunning ? FMath::Pow(1.f - Shown.BeatPhase, 3.f) : 0.f;
	int32 Used[5] = {};
	for (UStaticMeshComponent* R : Rings)
	{
		R->SetVisibility(false);
	}
	for (const FBeatNote& N : Shown.Upcoming)
	{
		const int32 L = static_cast<int32>(N.Lane);
		if (Used[L] >= RingsPerLane)
		{
			continue;
		}
		UStaticMeshComponent* Ring = Rings[L * RingsPerLane + Used[L]++];
		const float Until = FMath::Clamp((N.Time - Shown.SongTime) / ShownLookAhead, 0.f, 1.f);
		// From 2.6 m behind the pad straight into its face, arriving exactly when the note is due.
		Ring->SetRelativeLocation(PadPosition(N.Lane) + FVector(260.f * Until - 2.f, 0.f, 0.f));
		Ring->SetVisibility(true);
		ApplySurface(Ring, LaneColor(N.Lane), 0.3f, 0.f, LaneColor(N.Lane) * (120.f + 180.f * (1.f - Until)));
	}
	for (int32 l = 0; l < 5; ++l)
	{
		FlashLeft[l] = FMath::Max(0.f, FlashLeft[l] - DeltaSeconds);
		const EBeatLane Lane = static_cast<EBeatLane>(l);
		FLinearColor E = LaneColor(Lane) * (40.f + 60.f * Pulse);
		if (FlashLeft[l] > 0.f)
		{
			const FLinearColor C = FlashJudge[l] == EBeatJudge::Perfect ? FLinearColor(0.85f, 1.f, 0.9f) : FlashJudge[l] == EBeatJudge::Good ? LaneColor(Lane) : FLinearColor(1.f, 0.05f, 0.05f);
			E = C * (450.f * FlashLeft[l] / 0.22f);
		}
		ApplySurface(Pads[l], FLinearColor(0.05f, 0.055f, 0.06f), 0.35f, 0.f, E);
	}
	for (int32 i = 0; i < BeatLights.Num(); ++i)
	{
		const bool bOn = bRunning && (Shown.Beat % 4) == (i % 4);
		ApplySurface(BeatLights[i], FLinearColor(0.03f, 0.03f, 0.03f), 0.3f, 0.f,
			(i % 2 == 0 ? FLinearColor(0.2f, 0.85f, 1.f) : FLinearColor(1.f, 0.4f, 0.8f)) * (bOn ? 600.f * (0.3f + 0.7f * Pulse) : 15.f));
	}
}

// ---------------------------------------------------------------- game mode

ANexoraBeatPadsGameMode::ANexoraBeatPadsGameMode()
{
	ActivityId = TEXT("BeatPads");
	Title = LOCTEXT("BeatTitle", "Beat Pads");
	Tags.Add(TEXT("NexoraOwnMusic")); // the gym's music stays off; this game plays its own track
}

void ANexoraBeatPadsGameMode::SetupScene()
{
	Track = LoadGameSound(TEXT("Music/MUS_BeatPads"));
	Rig = SpawnProp<ABeatPadsRig>();
}

void ANexoraBeatPadsGameMode::BeginSession()
{
	StopMusic();
	FBeatConfig C;
	if (bSmoke)
	{
		C.Bars = 12;
		C.CountdownSeconds = 1.f;
		Model.Reset(C, 404);
	}
	else
	{
		// Difficulty here widens or tightens the timing windows (the song's tempo is fixed).
		const float K = DifficultyFactor();
		C.PerfectWindow /= K;
		C.GoodWindow /= K;
		C.InputDelay = IsPlayedWithCamera() ? 0.3f : 0.f;
		Model.Reset(C, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	}
	Model.Start();
	AudioSeconds = -1.f;
	SmokeDone.Reset();
	SmokeSkipped = SmokeLate = 0;
}

void ANexoraBeatPadsGameMode::StartMusic()
{
	StopMusic();
	if (!Track)
	{
		UE_LOG(LogNexora, Warning, TEXT("Beat Pads: MUS_BeatPads missing (run AudioAssets/build_audio.py and Scripts/import_audio.ps1)"));
		return;
	}
	Music = UGameplayStatics::CreateSound2D(this, Track, 1.f, 1.f, 0.f, nullptr, false, false);
	if (Music)
	{
		Music->OnAudioPlaybackPercentNative.AddUObject(this, &ANexoraBeatPadsGameMode::OnPlaybackPercent);
		Music->Play();
	}
	if (NexoraTime::CueLogEnabled())
	{
		UE_LOG(LogNexora, Display, TEXT("NEXORA_CUE frame=%llu sound=MUS_BeatPads pitch=1.000 db=0.00 space=1"), static_cast<unsigned long long>(GFrameCounter));
	}
}

void ANexoraBeatPadsGameMode::StopMusic()
{
	if (Music)
	{
		Music->OnAudioPlaybackPercentNative.RemoveAll(this);
		Music->Stop();
		Music = nullptr;
	}
}

void ANexoraBeatPadsGameMode::OnPlaybackPercent(const UAudioComponent* Component, const USoundWave* Wave, const float Percent)
{
	if (Wave)
	{
		AudioSeconds = Percent * Wave->Duration;
	}
}

void ANexoraBeatPadsGameMode::SetSessionPaused(bool bPaused)
{
	Model.SetPaused(bPaused);
	if (Music)
	{
		Music->SetPaused(bPaused);
	}
}

void ANexoraBeatPadsGameMode::OnMove(ENexoraMove Move)
{
	EBeatLane Lane;
	if (FBeatPadsModel::LaneFor(Move, Lane))
	{
		Model.Hit(Lane, MoveDelay);
	}
}

void ANexoraBeatPadsGameMode::TickSession(float DeltaSeconds)
{
	if (AudioSeconds > 0.f && !bSmoke) // the smoke test runs on a fixed game clock, not the audio's
	{
		Model.SyncSongTime(AudioSeconds);
	}
	Model.Tick(DeltaSeconds);
	TArray<FBeatEvent> Events;
	Model.ConsumeEvents(Events);
	for (const FBeatEvent& E : Events)
	{
		switch (E.Type)
		{
		case EBeatEventType::Go:
			StartMusic();
			break;
		case EBeatEventType::Judged:
			if (Rig) Rig->Flash(E.Lane, E.Judge);
			if (E.Judge == EBeatJudge::Miss)
			{
				Feedback(TEXT("MISS"), FLinearColor(1.f, 0.3f, 0.25f));
			}
			else
			{
				Feedback(FString::Printf(TEXT("%s  x%d"), E.Judge == EBeatJudge::Perfect ? TEXT("PERFECT") : TEXT("GOOD"), E.Combo),
					E.Judge == EBeatJudge::Perfect ? FLinearColor(0.4f, 1.f, 0.6f) : FLinearColor(0.3f, 0.8f, 1.f));
			}
			break;
		case EBeatEventType::Finished:
			if (Music) Music->FadeOut(1.5f, 0.f);
			PlayCue(SoundBellEnd, 0.6f);
			break;
		default:
			break;
		}
	}
	if (Rig)
	{
		Rig->ShowState(Model.MakeSnapshot(), Model.GetConfig().LookAhead);
	}
}

void ANexoraBeatPadsGameMode::FillHud(FNexoraDrillHud& Out) const
{
	const FBeatSnapshot S = Model.MakeSnapshot();
	const int32 Left = FMath::Max(0, FMath::CeilToInt(S.SongLength - S.SongTime));
	Out.Title = TEXT("BEAT PADS");
	Out.Status = FString::Printf(TEXT("0:%02d     %d pts     combo %d     x%d"), Left, S.Score, S.Combo, 1 + FMath::Min(S.Combo / 10, 3));
	Out.Instructions = TEXT("Hit each pad as its note arrives, on the beat: left / right punch, guard for the top pad, slips for the side pads.");
	if (S.Phase == EDrillPhase::Running && S.SongTime < Model.GetConfig().CountInBeats * Model.BeatSeconds())
	{
		Out.Call = FString::Printf(TEXT("%d"), FMath::Min(Model.GetConfig().CountInBeats, S.Beat + 1));
		Out.CallColor = FLinearColor(0.75f, 0.78f, 0.82f);
	}
	Out.Footer = FString::Printf(TEXT("Perfect %d   good %d   miss %d   best combo %d   accuracy %d%%"), S.Perfect, S.Good, S.Miss, S.MaxCombo, FMath::RoundToInt(100.f * S.Accuracy));
	Out.Hints = TEXT("Q / E punch   SPACE guard   A / D slip   Esc pause   (or the webcam)");
}

void ANexoraBeatPadsGameMode::GetResults(TArray<FText>& OutLines) const
{
	const FBeatSnapshot S = Model.MakeSnapshot();
	OutLines = {
		FText::Format(LOCTEXT("BScore", "Score   {0}   grade {1}"), S.Score, FText::FromString(FBeatPadsModel::Grade(S.Accuracy))),
		FText::Format(LOCTEXT("BHits", "Perfect {0}   good {1}   missed {2}   of {3} notes   best combo {4}"), S.Perfect, S.Good, S.Miss, S.Notes, S.MaxCombo),
		FText::Format(LOCTEXT("BAcc", "Accuracy   {0}%   (perfect within 70 ms of the beat, good within 140 ms)"), FMath::RoundToInt(100.f * S.Accuracy)),
		LOCTEXT("BMusic", "Track: an original Nexora training beat, 112 BPM."),
	};
}

void ANexoraBeatPadsGameMode::SmokeStep(float DeltaSeconds)
{
	const FBeatSnapshot S = Model.MakeSnapshot();
	if (S.Phase != EDrillPhase::Running)
	{
		return;
	}
	for (const FBeatNote& N : S.Upcoming)
	{
		if (SmokeDone.Contains(N.Id))
		{
			continue;
		}
		// A scripted player: 20 ms after each note (perfect); every 7th note 100 ms late (good);
		// every 9th note left alone (a miss).
		const bool bSkip = N.Id % 9 == 0;
		const bool bLate = !bSkip && N.Id % 7 == 0;
		const float Due = N.Time + (bLate ? 0.10f : 0.02f);
		if (S.SongTime < Due)
		{
			continue;
		}
		SmokeDone.Add(N.Id);
		if (bSkip)
		{
			++SmokeSkipped;
			continue;
		}
		SmokeLate += bLate ? 1 : 0;
		Move(FBeatPadsModel::MoveFor(N.Lane));
		if (N.Lane == EBeatLane::Guard)
		{
			GuardReleased();
		}
	}
}

bool ANexoraBeatPadsGameMode::SmokeWantsShot() const
{
	const FBeatSnapshot S = Model.MakeSnapshot();
	return S.Combo >= 6 && S.Upcoming.Num() >= 3;
}

FString ANexoraBeatPadsGameMode::SmokeVerdict() const
{
	const FBeatSnapshot S = Model.MakeSnapshot();
	if (S.Notes < 40) return FString::Printf(TEXT("only %d notes in 12 bars"), S.Notes);
	if (S.Perfect + S.Good + S.Miss != S.Notes) return TEXT("not every note was judged");
	if (S.Miss != SmokeSkipped) return FString::Printf(TEXT("%d misses, expected the %d skipped notes"), S.Miss, SmokeSkipped);
	if (S.Good < SmokeLate) return FString::Printf(TEXT("%d good, expected at least the %d late hits"), S.Good, SmokeLate);
	if (S.Perfect < S.Notes / 2) return FString::Printf(TEXT("only %d perfect of %d"), S.Perfect, S.Notes);
	if (!Track) return TEXT("MUS_BeatPads is not imported");
	return FString();
}

FString ANexoraBeatPadsGameMode::SmokeSummary() const
{
	const FBeatSnapshot S = Model.MakeSnapshot();
	return FString::Printf(TEXT("notes=%d perfect=%d good=%d miss=%d strays=%d max_combo=%d accuracy=%.2f grade=%s score=%d track=%s"),
		S.Notes, S.Perfect, S.Good, S.Miss, S.Strays, S.MaxCombo, S.Accuracy, FBeatPadsModel::Grade(S.Accuracy), S.Score, Track ? TEXT("yes") : TEXT("missing"));
}

#undef LOCTEXT_NAMESPACE
