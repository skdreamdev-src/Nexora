// Copyright Nexora project.
#include "Games/NexoraCircuit.h"

#include "Components/StaticMeshComponent.h"
#include "HAL/PlatformTime.h"
#include "Sound/SoundBase.h"
#include "Visual/NexoraShapeKit.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

using namespace NexoraShapes;

namespace
{
	const FVector CircuitMountPoint(95.f, 0.f, 262.f);
	constexpr float CircuitChainLength = 82.f;
	constexpr float CircuitBagHeight = 110.f;
	const FVector CircuitBoardPos(230.f, 95.f, 0.f);
	const FLinearColor CircuitMedalColor[4] = { FLinearColor(0.1f, 0.12f, 0.15f), FLinearColor(0.8f, 0.42f, 0.15f), FLinearColor(0.75f, 0.78f, 0.82f), FLinearColor(1.f, 0.78f, 0.2f) };
	const FLinearColor CircuitCyan(0.1f, 0.75f, 1.f);

	const TCHAR* CircuitMoveShort(ENexoraMove M)
	{
		switch (M)
		{
		case ENexoraMove::PunchLeft: return TEXT("LEFT");
		case ENexoraMove::PunchRight: return TEXT("RIGHT");
		case ENexoraMove::SlipLeft: return TEXT("SLIP LEFT");
		case ENexoraMove::SlipRight: return TEXT("SLIP RIGHT");
		default: return TEXT("-");
		}
	}
}

// ---------------------------------------------------------------- rig

ACircuitRig::ACircuitRig()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Mount = CreatePart(this, Root, TEXT("Mount"), EShape::Cube);
	Chain = CreatePart(this, Root, TEXT("Chain"), EShape::Cylinder, false);
	Bag = CreatePart(this, Root, TEXT("Bag"), EShape::Cylinder);
	BagTop = CreatePart(this, Root, TEXT("BagTop"), EShape::Cylinder);
	BagBand = CreatePart(this, Root, TEXT("BagBand"), EShape::Cylinder, false);
	PlaceBox(Mount, CircuitMountPoint + FVector(0.f, 0.f, 6.f), FVector(40.f, 40.f, 12.f));
	// The station board: a stand, a panel, four medal lamps in a row and a counter light above.
	auto BoardPart = [this](const TCHAR* Name, EShape Shape)
	{
		UStaticMeshComponent* P = CreatePart(this, Root, Name, Shape);
		Board.Add(P);
		return P;
	};
	PlaceRod(BoardPart(TEXT("BoardPost"), EShape::Cylinder), CircuitBoardPos + FVector(4.f, 0.f, 0.f), CircuitBoardPos + FVector(4.f, 0.f, 150.f), 7.f);
	PlaceBox(BoardPart(TEXT("BoardFoot"), EShape::Cube), CircuitBoardPos + FVector(4.f, 0.f, 2.f), FVector(50.f, 50.f, 4.f));
	PlaceBox(BoardPart(TEXT("BoardPanel"), EShape::Cube), CircuitBoardPos + FVector(0.f, 0.f, 168.f), FVector(6.f, 92.f, 58.f));
	for (int32 i = 0; i < 4; ++i)
	{
		UStaticMeshComponent* L = CreatePart(this, Root, *FString::Printf(TEXT("StationLamp%d"), i), EShape::Cylinder, false);
		L->SetRelativeTransform(FTransform(FRotator(90.f, 0.f, 0.f), CircuitBoardPos + FVector(-3.5f, -33.f + 22.f * i, 158.f), FVector(0.15f, 0.15f, 0.02f)));
		StationLamps.Add(L);
	}
	CueLamp = CreatePart(this, Root, TEXT("CueLamp"), EShape::Cylinder, false);
	CueLamp->SetRelativeTransform(FTransform(FRotator(90.f, 0.f, 0.f), CircuitBoardPos + FVector(-3.5f, 0.f, 183.f), FVector(0.2f, 0.2f, 0.02f)));
}

void ACircuitRig::BeginPlay()
{
	Super::BeginPlay();
	ApplySurface(Mount, FLinearColor(0.08f, 0.08f, 0.09f), 0.35f, 0.9f);
	ApplySurface(Chain, FLinearColor(0.55f, 0.55f, 0.58f), 0.3f, 1.f);
	ApplySurface(Bag, FLinearColor(0.32f, 0.03f, 0.025f), 0.5f);
	ApplySurface(BagTop, FLinearColor(0.05f, 0.05f, 0.05f), 0.55f);
	ApplySurface(BagBand, FLinearColor(0.85f, 0.85f, 0.85f), 0.45f);
	for (UStaticMeshComponent* P : Board)
	{
		ApplySurface(P, FLinearColor(0.07f, 0.075f, 0.08f), 0.35f, 0.9f);
	}
	ShowState(FCircuitSnapshot());
}

void ACircuitRig::Hit(int32 Hand, float Strength)
{
	// Away from the player, and a little to the side of the fist that hit.
	SwingSpeed += FVector2D(55.f, Hand == 0 ? 18.f : -18.f) * Strength;
}

void ACircuitRig::ShowState(const FCircuitSnapshot& S)
{
	Shown = S;
}

void ACircuitRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	// A damped pendulum.
	const FVector2D Accel = -Swing * 12.f - SwingSpeed * 2.2f;
	SwingSpeed += Accel * DeltaSeconds;
	Swing += SwingSpeed * DeltaSeconds;
	Swing.X = FMath::Clamp(Swing.X, -25.f, 25.f);
	Swing.Y = FMath::Clamp(Swing.Y, -20.f, 20.f);
	const FRotator Tilt(-Swing.X, 0.f, Swing.Y);
	const FVector Down = Tilt.RotateVector(FVector(0.f, 0.f, -1.f));
	const FVector Top = CircuitMountPoint + Down * CircuitChainLength;
	PlaceRod(Chain, CircuitMountPoint, Top, 2.5f);
	const FVector Centre = Top + Down * (CircuitBagHeight * 0.5f);
	Bag->SetRelativeLocationAndRotation(Centre, Tilt);
	Bag->SetRelativeScale3D(FVector(0.4f, 0.4f, CircuitBagHeight / 100.f));
	BagTop->SetRelativeLocationAndRotation(Top + Down * 3.f, Tilt);
	BagTop->SetRelativeScale3D(FVector(0.405f, 0.405f, 0.06f));
	BagBand->SetRelativeLocationAndRotation(Centre - Down * 18.f, Tilt);
	BagBand->SetRelativeScale3D(FVector(0.408f, 0.408f, 0.08f));

	for (int32 i = 0; i < 4; ++i)
	{
		const bool bCurrent = Shown.Step == ECircuitStep::Station && static_cast<int32>(Shown.Station) == i;
		const bool bDone = Shown.Step == ECircuitStep::Finished || static_cast<int32>(Shown.Station) > i
			|| (Shown.Step == ECircuitStep::Rest && static_cast<int32>(Shown.Station) == i);
		FLinearColor Emissive = FLinearColor::Black;
		FLinearColor Base(0.03f, 0.035f, 0.04f);
		if (bCurrent)
		{
			Emissive = CircuitCyan * (250.f + 200.f * FMath::Sin(Clock * 6.f));
		}
		else if (bDone)
		{
			const int32 Medal = FMath::Clamp(Shown.Medals[i], 0, 3);
			Base = CircuitMedalColor[Medal];
			Emissive = CircuitMedalColor[Medal] * (Medal > 0 ? 260.f : 20.f);
		}
		ApplySurface(StationLamps[i], Base, 0.3f, 0.f, Emissive);
	}
	const bool bCounter = Shown.Step == ECircuitStep::Station && Shown.Station == ECircuitStation::GuardCounter;
	FLinearColor Cue = FLinearColor::Black;
	if (bCounter)
	{
		Cue = Shown.bCue ? FLinearColor(0.2f, 1.f, 0.35f) * 900.f : (Shown.bGuard ? FLinearColor(1.f, 0.1f, 0.05f) * 60.f : FLinearColor(1.f, 0.6f, 0.1f) * (150.f + 150.f * FMath::Sin(Clock * 8.f)));
	}
	ApplySurface(CueLamp, FLinearColor(0.03f, 0.035f, 0.04f), 0.3f, 0.f, Cue);
}

// ---------------------------------------------------------------- game mode

ANexoraCircuitGameMode::ANexoraCircuitGameMode()
{
	ActivityId = TEXT("TrainingCircuit");
	Title = LOCTEXT("CircuitTitle", "Training Circuit");
}

void ANexoraCircuitGameMode::SetupScene()
{
	for (int32 i = 1; i <= 5; ++i)
	{
		if (USoundBase* S = LoadGameSound(*FString::Printf(TEXT("Sfx/SFX_PunchLand_%02d"), i))) BagSounds.Add(S);
	}
	Rig = SpawnProp<ACircuitRig>();
}

void ANexoraCircuitGameMode::BeginSession()
{
	FCircuitConfig C;
	if (bSmoke)
	{
		C.CountdownSeconds = 1.f;
		C.StationSeconds = 8.f;
		C.RestSeconds = 2.f;
		Model.Reset(C, 31);
	}
	else
	{
		const float K = DifficultyFactor();
		C.CueWindow /= K;
		Model.Reset(C, static_cast<int32>(FPlatformTime::Cycles() & 0x7fffffff));
	}
	Model.Start();
	StationsEnded = 0;
	SmokeClock = 0.f;
	SmokeStation = ECircuitStation::Count;
	bSmokeMistakeDone = false;
}

EDrillPhase ANexoraCircuitGameMode::GetPhase() const
{
	switch (Model.MakeSnapshot().Step)
	{
	case ECircuitStep::Countdown: return EDrillPhase::Countdown;
	case ECircuitStep::Station:
	case ECircuitStep::Rest: return EDrillPhase::Running;
	case ECircuitStep::Finished: return EDrillPhase::Finished;
	default: return EDrillPhase::Ready;
	}
}

void ANexoraCircuitGameMode::OnMove(ENexoraMove Move)
{
	const FCircuitSnapshot S = Model.MakeSnapshot();
	if (Rig && S.Step == ECircuitStep::Station && (Move == ENexoraMove::PunchLeft || Move == ENexoraMove::PunchRight))
	{
		const int32 Hand = Move == ENexoraMove::PunchLeft ? 0 : 1;
		Rig->Hit(Hand, 1.f);
		if (BagSounds.Num()) PlayCue(BagSounds[SoundIndex++ % BagSounds.Num()], 0.75f, Hand == 0 ? 1.02f : 0.97f);
	}
	Model.Move(Move);
}

void ANexoraCircuitGameMode::TickSession(float DeltaSeconds)
{
	Model.Tick(DeltaSeconds);
	TArray<FCircuitEvent> Events;
	Model.ConsumeEvents(Events);
	for (const FCircuitEvent& E : Events)
	{
		switch (E.Type)
		{
		case ECircuitEventType::StationStart:
			PlayCue(SoundBellStart);
			Feedback(FString::Printf(TEXT("STATION %d: %s"), static_cast<int32>(E.Station) + 1, FCircuitModel::StationName(E.Station)), FLinearColor(0.f, 0.75f, 1.f));
			break;
		case ECircuitEventType::Rep:
			if (E.Station == ECircuitStation::GuardCounter || E.Station == ECircuitStation::ComboFinisher)
			{
				PlayCue(SoundSelect, 0.8f, 1.1f);
				Feedback(FString::Printf(TEXT("%s  x%d"), E.Station == ECircuitStation::ComboFinisher ? TEXT("COMBO") : TEXT("COUNTER"), E.Reps), FLinearColor(0.3f, 1.f, 0.45f));
			}
			break;
		case ECircuitEventType::Wrong:
			PlayCue(SoundBack, 0.7f);
			Feedback(E.Note.ToUpper(), FLinearColor(1.f, 0.55f, 0.1f));
			break;
		case ECircuitEventType::CueShown: PlayCue(SoundTick, 1.f, 1.3f); break;
		case ECircuitEventType::CueMissed: Feedback(TEXT("TOO SLOW"), FLinearColor(1.f, 0.55f, 0.1f)); break;
		case ECircuitEventType::StationEnd:
			++StationsEnded;
			PlayCue(SoundBellEnd, 0.8f);
			Feedback(FString::Printf(TEXT("%d REPS - %s"), E.Reps, *FString(FCircuitModel::MedalName(E.Medal)).ToUpper()),
				E.Medal >= 3 ? FLinearColor(1.f, 0.8f, 0.2f) : E.Medal == 2 ? FLinearColor(0.85f, 0.88f, 0.92f) : E.Medal == 1 ? FLinearColor(0.9f, 0.5f, 0.2f) : FLinearColor(0.7f, 0.7f, 0.7f));
			break;
		default: break;
		}
	}
	if (Rig)
	{
		Rig->ShowState(Model.MakeSnapshot());
	}
}

void ANexoraCircuitGameMode::FillHud(FNexoraDrillHud& Out) const
{
	const FCircuitSnapshot S = Model.MakeSnapshot();
	const int32 Secs = FMath::CeilToInt(S.StepRemaining);
	const int32 I = static_cast<int32>(S.Station);
	Out.Title = TEXT("TRAINING CIRCUIT");
	Out.Instructions = TEXT("Four stations of work with short rests: speed punches, slip rhythm, guard and counter, combos.");
	if (S.Step == ECircuitStep::Station)
	{
		Out.Status = FString::Printf(TEXT("Station %d/4  %s     0:%02d     reps %d"), I + 1, FCircuitModel::StationName(S.Station), Secs, S.Reps[I]);
		switch (S.Station)
		{
		case ECircuitStation::SpeedPunches: Out.Call = TEXT("LEFT - RIGHT - LEFT - RIGHT!"); break;
		case ECircuitStation::SlipRhythm: Out.Call = TEXT("SLIP LEFT - SLIP RIGHT!"); break;
		case ECircuitStation::GuardCounter:
			if (S.bCue)
			{
				Out.Call = S.CueProgress == 0 ? TEXT("COUNTER: LEFT - RIGHT!") : TEXT("...RIGHT!");
				Out.CallColor = FLinearColor(0.3f, 1.f, 0.45f);
				Out.CallBar = 1.f - S.CueAge / Model.GetConfig().CueWindow;
			}
			else
			{
				Out.Call = S.bGuard ? TEXT("HOLD YOUR GUARD... WAIT FOR THE LIGHT") : TEXT("GUARD UP!");
				Out.CallColor = S.bGuard ? FLinearColor(0.75f, 0.78f, 0.82f) : FLinearColor(1.f, 0.4f, 0.3f);
			}
			break;
		case ECircuitStation::ComboFinisher:
			Out.Call = TEXT("COPY THE COMBO");
			for (int32 n = 0; n < S.Combo.Num(); ++n)
			{
				Out.Panel.Add(FString::Printf(TEXT("%d.  %s"), n + 1, CircuitMoveShort(S.Combo[n])));
				Out.PanelColors.Add(n < S.ComboProgress ? FLinearColor(0.3f, 1.f, 0.45f) : n == S.ComboProgress ? FLinearColor(1.f, 0.85f, 0.3f) : FLinearColor(0.8f, 0.82f, 0.85f));
			}
			break;
		default: break;
		}
	}
	else if (S.Step == ECircuitStep::Rest)
	{
		Out.Status = FString::Printf(TEXT("REST  0:%02d     next: %s"), Secs, FCircuitModel::StationName(static_cast<ECircuitStation>(I + 1)));
		Out.Call = TEXT("BREATHE. SHAKE OUT YOUR ARMS.");
		Out.CallColor = FLinearColor(0.75f, 0.78f, 0.82f);
	}
	else
	{
		Out.Status = FString::Printf(TEXT("%d pts"), S.Score);
	}
	Out.Footer = FString::Printf(TEXT("Speed %d   slips %d   counters %d   combos %d      score %d"), S.Reps[0], S.Reps[1], S.Reps[2], S.Reps[3], S.Score);
	Out.Hints = TEXT("Q / E punch   A / D slip   SPACE guard   Esc pause   (or the webcam)");
}

void ANexoraCircuitGameMode::GetResults(TArray<FText>& OutLines) const
{
	const FCircuitSnapshot S = Model.MakeSnapshot();
	OutLines.Add(FText::Format(LOCTEXT("CScore", "Score   {0}"), S.Score));
	for (int32 i = 0; i < 4; ++i)
	{
		OutLines.Add(FText::FromString(FString::Printf(TEXT("%d. %s   %d reps   %s"), i + 1, FCircuitModel::StationName(static_cast<ECircuitStation>(i)), S.Reps[i],
			FCircuitModel::MedalName(S.Medals[i]))));
	}
	OutLines.Add(FText::Format(LOCTEXT("CWrong", "Moves that did not count   {0}   counter lights missed   {1}"), S.Wrong, S.CuesMissed));
}

void ANexoraCircuitGameMode::SmokeStep(float DeltaSeconds)
{
	const FCircuitSnapshot S = Model.MakeSnapshot();
	if (S.Step != ECircuitStep::Station)
	{
		if (S.Step == ECircuitStep::Rest && SmokeStation == ECircuitStation::GuardCounter)
		{
			GuardReleased();
		}
		return;
	}
	if (S.Station != SmokeStation)
	{
		SmokeStation = S.Station;
		SmokeClock = 0.f;
		bSmokeMistakeDone = false;
		if (S.Station == ECircuitStation::GuardCounter)
		{
			Move(ENexoraMove::Guard);
		}
	}
	SmokeClock += DeltaSeconds;
	// A scripted player per station, each with one deliberate mistake.
	switch (S.Station)
	{
	case ECircuitStation::SpeedPunches:
		if (SmokeClock >= 0.22f)
		{
			SmokeClock = 0.f;
			if (!bSmokeMistakeDone && S.Reps[0] == 3) { bSmokeMistakeDone = true; Move(SmokeHand == 0 ? ENexoraMove::PunchRight : ENexoraMove::PunchLeft); break; }
			Move(SmokeHand == 0 ? ENexoraMove::PunchLeft : ENexoraMove::PunchRight);
			SmokeHand = 1 - SmokeHand;
		}
		break;
	case ECircuitStation::SlipRhythm:
		if (SmokeClock >= 0.4f)
		{
			SmokeClock = 0.f;
			Move(SmokeSlip > 0 ? ENexoraMove::SlipRight : ENexoraMove::SlipLeft);
			SmokeSlip = -SmokeSlip;
		}
		break;
	case ECircuitStation::GuardCounter:
		if (S.bCue && S.CueProgress == 0 && S.CueAge >= 0.15f) Move(ENexoraMove::PunchLeft);
		else if (S.bCue && S.CueProgress == 1 && S.CueAge >= 0.3f) Move(ENexoraMove::PunchRight);
		break;
	case ECircuitStation::ComboFinisher:
		if (SmokeClock >= 0.3f && S.Combo.Num())
		{
			SmokeClock = 0.f;
			if (!bSmokeMistakeDone && S.ComboProgress == 2)
			{
				bSmokeMistakeDone = true;
				Move(S.Combo[2] == ENexoraMove::PunchLeft ? ENexoraMove::SlipRight : ENexoraMove::PunchLeft);
				break;
			}
			Move(S.Combo[S.ComboProgress]);
		}
		break;
	default:
		break;
	}
}

bool ANexoraCircuitGameMode::SmokeWantsShot() const
{
	const FCircuitSnapshot S = Model.MakeSnapshot();
	return S.Step == ECircuitStep::Station && S.Station == ECircuitStation::ComboFinisher && S.ComboProgress >= 1;
}

FString ANexoraCircuitGameMode::SmokeVerdict() const
{
	const FCircuitSnapshot S = Model.MakeSnapshot();
	if (StationsEnded != 4) return FString::Printf(TEXT("%d stations ended, expected 4"), StationsEnded);
	for (int32 i = 0; i < 4; ++i)
	{
		if (S.Medals[i] < 1) return FString::Printf(TEXT("no medal at %s (%d reps)"), FCircuitModel::StationName(static_cast<ECircuitStation>(i)), S.Reps[i]);
	}
	if (S.Wrong < 2) return FString::Printf(TEXT("%d wrong moves counted, expected the deliberate ones"), S.Wrong);
	return FString();
}

FString ANexoraCircuitGameMode::SmokeSummary() const
{
	const FCircuitSnapshot S = Model.MakeSnapshot();
	return FString::Printf(TEXT("speed=%d slips=%d counters=%d combos=%d medals=%d,%d,%d,%d wrong=%d score=%d"),
		S.Reps[0], S.Reps[1], S.Reps[2], S.Reps[3], S.Medals[0], S.Medals[1], S.Medals[2], S.Medals[3], S.Wrong, S.Score);
}

#undef LOCTEXT_NAMESPACE
