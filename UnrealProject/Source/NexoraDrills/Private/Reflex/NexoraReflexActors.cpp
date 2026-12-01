// Copyright Nexora project.
#include "Reflex/NexoraReflexActors.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "HAL/PlatformTime.h"
#include "NexoraTime.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Reflex/NexoraReflexGameMode.h"
#include "Settings/NexoraUserSettings.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "UI/NexoraFrontEnd.h"
#include "Visual/NexoraShapeKit.h"

using namespace NexoraShapes;

namespace
{
	const FLinearColor PunchLamp(0.2f, 0.85f, 1.f);
	const FLinearColor SlipLamp(1.f, 0.6f, 0.1f);
	const FLinearColor GuardLamp(1.f, 0.15f, 0.12f);
	constexpr float LampNits = 900.f;

	FLinearColor LampColor(EReflexCue Cue)
	{
		return Cue == EReflexCue::Guard ? GuardLamp : (Cue == EReflexCue::SlipLeft || Cue == EReflexCue::SlipRight) ? SlipLamp : PunchLamp;
	}
}

// ---------------------------------------------------------------- board

ANexoraReflexBoard::ANexoraReflexBoard()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Base = CreatePart(this, Root, TEXT("Base"), EShape::Cylinder);
	Post = CreatePart(this, Root, TEXT("Post"), EShape::Cylinder);
	Frame = CreatePart(this, Root, TEXT("Frame"), EShape::Cube);
	Panel = CreatePart(this, Root, TEXT("Panel"), EShape::Cube);
	// Actor +X faces the player. The player's left is the board's +Y.
	PlaceBox(Base, FVector(0, 0, 2.f), FVector(70.f, 70.f, 4.f));
	PlaceRod(Post, FVector(-6.f, 0, 4.f), FVector(-6.f, 0, 112.f), 7.f);
	PlaceBox(Frame, FVector(0, 0, 150.f), FVector(8.f, 132.f, 88.f));
	PlaceBox(Panel, FVector(4.5f, 0, 150.f), FVector(2.f, 124.f, 80.f));
	struct FSpot { EReflexCue Cue; FVector Pos; float Size; };
	const FSpot Spots[] = {
		{ EReflexCue::PunchLeft, FVector(6.f, 28.f, 146.f), 30.f },
		{ EReflexCue::PunchRight, FVector(6.f, -28.f, 146.f), 30.f },
		{ EReflexCue::SlipLeft, FVector(6.f, 53.f, 146.f), 12.f },
		{ EReflexCue::SlipRight, FVector(6.f, -53.f, 146.f), 12.f },
		{ EReflexCue::Guard, FVector(6.f, 0.f, 177.f), 14.f },
	};
	for (const FSpot& S : Spots)
	{
		const FString Name = FString::Printf(TEXT("Lamp%d"), static_cast<int32>(S.Cue));
		UStaticMeshComponent* Bezel = CreatePart(this, Root, *(Name + TEXT("Bezel")), EShape::Cylinder);
		UStaticMeshComponent* L = CreatePart(this, Root, *Name, EShape::Cylinder, false);
		// Discs facing the player: the cylinder's axis along X.
		Bezel->SetRelativeTransform(FTransform(FRotator(90.f, 0, 0), S.Pos - FVector(0.8f, 0, 0), FVector((S.Size + 5.f) / 100.f, (S.Size + 5.f) / 100.f, 0.025f)));
		L->SetRelativeTransform(FTransform(FRotator(90.f, 0, 0), S.Pos, FVector(S.Size / 100.f, S.Size / 100.f, 0.03f)));
		Lamps.Add(L);
		Bezels.Add(Bezel);
	}
}

void ANexoraReflexBoard::BeginPlay()
{
	Super::BeginPlay();
	ApplySurface(Base, FLinearColor(0.03f, 0.03f, 0.035f), 0.4f, 0.8f);
	ApplySurface(Post, FLinearColor(0.55f, 0.56f, 0.58f), 0.3f, 1.f);
	ApplySurface(Frame, FLinearColor(0.08f, 0.085f, 0.09f), 0.35f, 0.9f);
	ApplySurface(Panel, FLinearColor(0.012f, 0.014f, 0.018f), 0.25f, 0.f);
	for (UStaticMeshComponent* B : Bezels)
	{
		ApplySurface(B, FLinearColor(0.6f, 0.62f, 0.64f), 0.25f, 1.f);
	}
	ShowCue(EReflexCue::None, 0.f);
}

UStaticMeshComponent* ANexoraReflexBoard::Lamp(EReflexCue C) const
{
	const int32 I = static_cast<int32>(C) - 1;
	return Lamps.IsValidIndex(I) ? Lamps[I].Get() : nullptr;
}

void ANexoraReflexBoard::ShowCue(EReflexCue InCue, float InProgress)
{
	Cue = InCue;
	Progress = InProgress;
}

void ANexoraReflexBoard::Flash(bool bGood)
{
	FlashLeft = 0.3f;
	bFlashGood = bGood;
}

float ANexoraReflexBoard::GetLampLevel(EReflexCue C) const
{
	return Levels[static_cast<int32>(C)];
}

void ANexoraReflexBoard::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	FlashLeft = FMath::Max(0.f, FlashLeft - DeltaSeconds);
	for (int32 C = 1; C < static_cast<int32>(EReflexCue::Count); ++C)
	{
		const EReflexCue Which = static_cast<EReflexCue>(C);
		UStaticMeshComponent* L = Lamp(Which);
		if (!L)
		{
			continue;
		}
		float Level = 0.f;
		FLinearColor Color = LampColor(Which);
		if (FlashLeft > 0.f)
		{
			// Answer feedback on every lamp: green for right, red for wrong or late.
			Level = FlashLeft / 0.3f;
			Color = bFlashGood ? FLinearColor(0.2f, 1.f, 0.35f) : FLinearColor(1.f, 0.1f, 0.08f);
		}
		else if (Which == Cue)
		{
			// Bright, then dimming as the answer window runs out.
			Level = 1.f - 0.65f * Progress;
		}
		Levels[C] = Level;
		ApplySurface(L, FLinearColor(0.04f, 0.045f, 0.05f), 0.15f, 0.f, Color * (LampNits * Level));
	}
}

// ---------------------------------------------------------------- pawn

ANexoraDrillPawn::ANexoraDrillPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	CameraRig = CreateDefaultSubobject<USceneComponent>(TEXT("CameraRig"));
	CameraRig->SetupAttachment(Root);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraRig);
	Camera->SetFieldOfView(85.f);
	for (int32 i = 0; i < 2; ++i)
	{
		const TCHAR* S = i == 0 ? TEXT("L") : TEXT("R");
		Gloves.Add(CreatePart(this, Camera, *FString::Printf(TEXT("Glove%s"), S), EShape::Sphere, false));
		Cuffs.Add(CreatePart(this, Gloves[i], *FString::Printf(TEXT("Cuff%s"), S), EShape::Cylinder, false));
		Gloves[i]->SetRelativeScale3D(FVector(0.22f, 0.15f, 0.165f)); // same 14 oz look as in the boxing game
		Cuffs[i]->SetRelativeTransform(FTransform(FRotator(90.f, 0, 0), FVector(-45.f, 0, 0), FVector(0.62f, 0.85f, 0.2f)));
	}
}

void ANexoraDrillPawn::BeginPlay()
{
	Super::BeginPlay();
	const FVector Start = GetActorLocation() + FVector(0, 0, 20.f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(NexoraDrillFloor), false, this);
	const float Floor = GetWorld()->LineTraceSingleByChannel(Hit, Start, GetActorLocation() - FVector(0, 0, 400.f), ECC_Visibility, Params)
		? static_cast<float>(Hit.ImpactPoint.Z - GetActorLocation().Z) : -90.f;
	RigBaseZ = Floor + 165.f;
	for (int32 i = 0; i < 2; ++i)
	{
		ApplySurface(Gloves[i], FLinearColor(0.55f, 0.04f, 0.03f), 0.28f);
		ApplySurface(Cuffs[i], FLinearColor(0.85f, 0.85f, 0.85f), 0.6f);
	}
}

void ANexoraDrillPawn::Punch(int32 Hand)
{
	PunchAge[FMath::Clamp(Hand, 0, 1)] = 0.f;
}

void ANexoraDrillPawn::Slip(float Direction)
{
	SlipAge = 0.f;
	SlipDir = Direction;
}

void ANexoraDrillPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	SlipAge += DeltaSeconds;
	const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	const float Motion = Settings ? FMath::Lerp(0.35f, 1.f, Settings->CameraMotionScale) : 1.f;
	FVector Offset(0.f, 0.f, FMath::Sin(Clock * 1.6f) * 0.8f);
	FRotator Rot = FRotator::ZeroRotator;
	if (SlipAge < 0.45f)
	{
		const float Curve = FMath::Sin(SlipAge / 0.45f * PI);
		Offset += FVector(-4.f * Curve, SlipDir * 34.f * Curve, -8.f * Curve);
		Rot.Roll = SlipDir * 6.f * Curve * Motion;
	}
	CameraRig->SetRelativeLocationAndRotation(FVector(0, 0, RigBaseZ) + Offset * Motion, Rot);
	GuardBlend = FMath::FInterpTo(GuardBlend, bGuard ? 1.f : 0.f, DeltaSeconds, 14.f);
	for (int32 i = 0; i < 2; ++i)
	{
		const float Side = i == 0 ? -1.f : 1.f;
		PunchAge[i] += DeltaSeconds;
		const FVector Rest(46.f, Side * 21.f, -27.f + FMath::Sin(Clock * 2.2f + i) * 0.8f);
		const FVector Guard(36.f, Side * 11.5f, -16.f);
		const FVector Out(82.f, Side * 5.f, -9.f);
		FVector Target = FMath::Lerp(Rest, Guard, GuardBlend);
		const float Ext = PunchAge[i] < 0.11f ? FMath::Sin(PunchAge[i] / 0.11f * PI * 0.5f)
			: PunchAge[i] < 0.27f ? 1.f - FMath::SmoothStep(0.f, 1.f, (PunchAge[i] - 0.11f) / 0.16f) : 0.f;
		Target = FMath::Lerp(Target, Out, Ext);
		Gloves[i]->SetRelativeLocation(FMath::VInterpTo(Gloves[i]->GetRelativeLocation(), Target, DeltaSeconds, Ext > 0.f ? 60.f : 18.f));
	}
}

// ---------------------------------------------------------------- input

void ANexoraReflexPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	Mapping = NewObject<UInputMappingContext>(this, TEXT("IMC_Drill"));
	auto Make = [this](const TCHAR* Name, std::initializer_list<FKey> Keys)
	{
		UInputAction* A = NewObject<UInputAction>(this, Name);
		A->ValueType = EInputActionValueType::Boolean;
		for (const FKey& K : Keys) Mapping->MapKey(A, K);
		Actions.Add(A);
		return A;
	};
	UInputAction* Left = Make(TEXT("IA_DrillLeft"), { EKeys::Q, EKeys::LeftMouseButton, EKeys::Gamepad_LeftShoulder });
	UInputAction* Right = Make(TEXT("IA_DrillRight"), { EKeys::E, EKeys::RightMouseButton, EKeys::Gamepad_RightShoulder });
	UInputAction* Guard = Make(TEXT("IA_DrillGuard"), { EKeys::SpaceBar, EKeys::LeftShift, EKeys::Gamepad_LeftTrigger });
	UInputAction* SlipL = Make(TEXT("IA_DrillSlipL"), { EKeys::A, EKeys::Left, EKeys::Gamepad_DPad_Left });
	UInputAction* SlipR = Make(TEXT("IA_DrillSlipR"), { EKeys::D, EKeys::Right, EKeys::Gamepad_DPad_Right });
	UInputAction* Pause = Make(TEXT("IA_DrillPause"), { EKeys::P, EKeys::Escape, EKeys::Gamepad_Special_Right });
	if (UEnhancedInputComponent* In = Cast<UEnhancedInputComponent>(InputComponent))
	{
		In->BindAction(Left, ETriggerEvent::Started, this, &ANexoraReflexPlayerController::OnLeft);
		In->BindAction(Right, ETriggerEvent::Started, this, &ANexoraReflexPlayerController::OnRight);
		In->BindAction(Guard, ETriggerEvent::Started, this, &ANexoraReflexPlayerController::OnGuard);
		In->BindAction(Guard, ETriggerEvent::Completed, this, &ANexoraReflexPlayerController::OnGuardReleased);
		In->BindAction(SlipL, ETriggerEvent::Started, this, &ANexoraReflexPlayerController::OnSlipLeft);
		In->BindAction(SlipR, ETriggerEvent::Started, this, &ANexoraReflexPlayerController::OnSlipRight);
		In->BindAction(Pause, ETriggerEvent::Started, this, &ANexoraReflexPlayerController::OnPause);
	}
}

void ANexoraReflexPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (UEnhancedInputLocalPlayerSubsystem* S = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		if (Mapping) S->AddMappingContext(Mapping, 0);
	}
	if (UPlayerTrackingSubsystem* T = GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>())
	{
		Tracking = T;
		TrackingHandle = T->OnTrackingEvent.AddUObject(this, &ANexoraReflexPlayerController::HandleTracking);
		GuardHandle = T->OnGuardChanged.AddUObject(this, &ANexoraReflexPlayerController::HandleTrackingGuard);
	}
}

void ANexoraReflexPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UPlayerTrackingSubsystem* T = Tracking.Get())
	{
		T->OnTrackingEvent.Remove(TrackingHandle);
		T->OnGuardChanged.Remove(GuardHandle);
	}
	Super::EndPlay(Reason);
}

void ANexoraReflexPlayerController::Move(EReflexCue M)
{
	if (ANexoraReflexGameMode* GM = GetWorld()->GetAuthGameMode<ANexoraReflexGameMode>())
	{
		GM->Act(M);
	}
}

void ANexoraReflexPlayerController::OnGuardReleased()
{
	if (ANexoraDrillPawn* P = GetPawn<ANexoraDrillPawn>())
	{
		P->SetGuard(false);
	}
}

void ANexoraReflexPlayerController::OnPause()
{
	if (ANexoraReflexGameMode* GM = GetWorld()->GetAuthGameMode<ANexoraReflexGameMode>())
	{
		GM->ShowPauseMenu();
	}
}

void ANexoraReflexPlayerController::HandleTracking(const FTrackingMessage& M)
{
	switch (M.Event)
	{
	case ETrackingEventType::LeftPunch: Move(EReflexCue::PunchLeft); break;
	case ETrackingEventType::RightPunch: Move(EReflexCue::PunchRight); break;
	case ETrackingEventType::DodgeLeft: Move(EReflexCue::SlipLeft); break;
	case ETrackingEventType::DodgeRight: Move(EReflexCue::SlipRight); break;
	default: break;
	}
}

void ANexoraReflexPlayerController::HandleTrackingGuard(bool bUp)
{
	if (bUp)
	{
		Move(EReflexCue::Guard);
	}
	else
	{
		OnGuardReleased();
	}
}

// ---------------------------------------------------------------- HUD

void ANexoraReflexHUD::Text(const FString& S, float X, float Y, float Scale, const FLinearColor& C, float AlignX, bool bLarge)
{
	UFont* Font = bLarge ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
	float W = 0.f, H = 0.f;
	GetTextSize(S, W, H, Font, Scale);
	DrawText(S, FLinearColor(0, 0, 0, C.A * 0.8f), X - W * AlignX + 2.f, Y + 2.f, Font, Scale);
	DrawText(S, C, X - W * AlignX, Y, Font, Scale);
}

void ANexoraReflexHUD::NoteResult(const FReflexEvent& E)
{
	ResultTime = NexoraTime::Now();
	switch (E.Type)
	{
	case EReflexEventType::Hit:
		ResultText = FString::Printf(TEXT("%.0f ms   +%d"), E.ReactionMs, E.Points);
		ResultColor = FLinearColor(0.3f, 1.f, 0.45f);
		break;
	case EReflexEventType::Wrong:
		ResultText = FString::Printf(TEXT("WRONG - it was %s"), FReflexDrillModel::CueName(E.Cue));
		ResultColor = FLinearColor(1.f, 0.25f, 0.2f);
		break;
	case EReflexEventType::Late:
		ResultText = TEXT("TOO LATE");
		ResultColor = FLinearColor(1.f, 0.55f, 0.1f);
		break;
	default:
		break;
	}
}

void ANexoraReflexHUD::DrawHUD()
{
	Super::DrawHUD();
	const ANexoraReflexGameMode* GM = GetWorld()->GetAuthGameMode<ANexoraReflexGameMode>();
	if (!Canvas || !GM)
	{
		return;
	}
	const UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (F && F->IsOpen())
	{
		return;
	}
	UIScale = FMath::Max(0.6f, Canvas->ClipY / 1080.f);
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const FReflexSnapshot S = GM->GetSnapshot();
	const FLinearColor Accent(0.f, 0.75f, 1.f), Dim(0.75f, 0.78f, 0.82f);
	DrawRect(FLinearColor(0.01f, 0.015f, 0.03f, 0.55f), W * 0.5f - 230.f * UIScale, 16.f * UIScale, 460.f * UIScale, 92.f * UIScale);
	Text(TEXT("REFLEX LIGHTS"), W * 0.5f, 22.f * UIScale, UIScale * 1.1f, Accent, 0.5f);
	const int32 Secs = FMath::CeilToInt(S.PhaseTimeRemaining);
	Text(FString::Printf(TEXT("%d:%02d     %d pts     streak %d"), Secs / 60, Secs % 60, S.Score, S.Streak), W * 0.5f, 52.f * UIScale, UIScale * 1.25f, FLinearColor::White, 0.5f);
	if (S.Phase == EReflexPhase::Countdown)
	{
		Text(FString::FromInt(FMath::Max(1, Secs)), W * 0.5f, H * 0.3f, UIScale * 4.f, FLinearColor::White, 0.5f, true);
		Text(TEXT("Answer each lamp: punch the lit pad, slip toward the arrow, guard on red."), W * 0.5f, H * 0.62f, UIScale * 1.1f, Dim, 0.5f);
	}
	else if (S.Phase == EReflexPhase::Running && S.Cue != EReflexCue::None)
	{
		// The call on screen too (accessibility): the lamp's word and a shrinking timer.
		const FString Call = FString(FReflexDrillModel::CueName(S.Cue)) + TEXT("!");
		Text(Call, W * 0.5f, H * 0.18f, UIScale * 2.4f, FLinearColor(1.f, 0.85f, 0.3f), 0.5f, true);
		const float BarW = 360.f * UIScale * (1.f - S.CueProgress);
		DrawRect(FLinearColor(1.f, 0.85f, 0.3f, 0.85f), W * 0.5f - BarW * 0.5f, H * 0.18f + 70.f * UIScale, BarW, 6.f * UIScale);
	}
	if (NexoraTime::Now() - ResultTime < 0.9 && !ResultText.IsEmpty())
	{
		Text(ResultText, W * 0.5f, H * 0.72f, UIScale * 1.5f, ResultColor, 0.5f, true);
	}
	const float Avg = S.AverageReactionMs;
	Text(FString::Printf(TEXT("Hits %d   wrong %d   late %d   average %s"), S.Hits, S.Wrong, S.Late,
		Avg > 0.f ? *FString::Printf(TEXT("%.0f ms"), Avg) : TEXT("-")), 30.f * UIScale, H - 70.f * UIScale, UIScale, Dim);
	Text(TEXT("Q / E punch   A / D slip   SPACE guard   Esc pause   (or the webcam)"), W - 30.f * UIScale, H - 44.f * UIScale, UIScale, Dim, 1.f);
}
