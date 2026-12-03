// Copyright Nexora project. The drills' player pawn, input and HUD.
#include "Drills/NexoraDrillFramework.h"

#include "Camera/CameraComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Settings/NexoraUserSettings.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "UI/NexoraFrontEnd.h"
#include "UI/NexoraPoseHud.h"

#define LOCTEXT_NAMESPACE "NexoraDrills"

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
	Arms.Create(this, Camera);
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
	Arms.Dress(FLinearColor(0.55f, 0.04f, 0.03f));
}

void ANexoraDrillPawn::Punch(int32 Hand)
{
	Arms.Punch(Hand);
}

void ANexoraDrillPawn::Slip(float Direction)
{
	SlipAge = 0.f;
	SlipDir = Direction;
}

void ANexoraDrillPawn::Shake(float Strength)
{
	ShakeLeft = 0.35f;
	ShakeStrength = FMath::Clamp(Strength, 0.f, 1.f);
}

void ANexoraDrillPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	SlipAge += DeltaSeconds;
	ShakeLeft = FMath::Max(0.f, ShakeLeft - DeltaSeconds);
	const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	const float Motion = Settings ? FMath::Lerp(0.35f, 1.f, Settings->CameraMotionScale) : 1.f;
	const UPlayerTrackingSubsystem* Tracking = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	const FNexoraPlayerPose* Pose = Tracking && (!Settings || Settings->bFollowArms) ? Tracking->GetFreshPose() : nullptr;
	const bool bHead = Pose && Pose->HasPerson();
	HeadLive = FMath::FInterpConstantTo(HeadLive, bHead ? 1.f : 0.f, DeltaSeconds, 2.f);
	HeadOffset = FMath::VInterpTo(HeadOffset, bHead ? NexoraHead::ToCamera(Pose->Head) : FVector::ZeroVector, DeltaSeconds, 12.f);
	FVector Offset = HeadOffset + FVector(0.f, 0.f, FMath::Sin(Clock * 1.6f) * 0.8f);
	FRotator Rot(0.f, 0.f, FMath::Clamp(static_cast<float>(HeadOffset.Y) * 0.16f, -6.f, 6.f) * Motion);
	if (SlipAge < 0.45f)
	{
		// A player who really leaned already moved the camera.
		const float Curve = FMath::Sin(SlipAge / 0.45f * PI) * FMath::Lerp(1.f, 0.45f, HeadLive);
		Offset += FVector(-4.f * Curve, SlipDir * 34.f * Curve, -8.f * Curve);
		Rot.Roll += SlipDir * 6.f * Curve * Motion;
	}
	if (ShakeLeft > 0.f)
	{
		const float K = ShakeStrength * (ShakeLeft / 0.35f);
		Offset += FVector(-10.f * K, FMath::Sin(Clock * 61.f) * 3.f * K, FMath::Sin(Clock * 47.f) * 3.f * K);
		Rot.Pitch += FMath::Sin(Clock * 53.f) * 2.5f * K;
	}
	CameraRig->SetRelativeLocationAndRotation(FVector(0, 0, RigBaseZ) + Offset * Motion, Rot);
	Arms.Tick(DeltaSeconds, bGuard, 0.f, Pose);
}

// ---------------------------------------------------------------- input

void ANexoraDrillPlayerController::SetupInputComponent()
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
	UInputAction* Chat = Make(TEXT("IA_DrillChat"), { EKeys::T });
	UInputAction* Opt1 = Make(TEXT("IA_DrillOpt1"), { EKeys::One, EKeys::NumPadOne });
	UInputAction* Opt2 = Make(TEXT("IA_DrillOpt2"), { EKeys::Two, EKeys::NumPadTwo });
	UInputAction* Opt3 = Make(TEXT("IA_DrillOpt3"), { EKeys::Three, EKeys::NumPadThree });
	if (UEnhancedInputComponent* In = Cast<UEnhancedInputComponent>(InputComponent))
	{
		In->BindAction(Left, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnLeft);
		In->BindAction(Right, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnRight);
		In->BindAction(Guard, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnGuard);
		In->BindAction(Guard, ETriggerEvent::Completed, this, &ANexoraDrillPlayerController::OnGuardReleased);
		In->BindAction(SlipL, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnSlipLeft);
		In->BindAction(SlipR, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnSlipRight);
		In->BindAction(Pause, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnPause);
		In->BindAction(Chat, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnChat);
		In->BindAction(Opt1, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnOption1);
		In->BindAction(Opt2, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnOption2);
		In->BindAction(Opt3, ETriggerEvent::Started, this, &ANexoraDrillPlayerController::OnOption3);
	}
}

void ANexoraDrillPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (UEnhancedInputLocalPlayerSubsystem* S = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		if (Mapping) S->AddMappingContext(Mapping, 0);
	}
	if (UPlayerTrackingSubsystem* T = GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>())
	{
		Tracking = T;
		TrackingHandle = T->OnTrackingEvent.AddUObject(this, &ANexoraDrillPlayerController::HandleTracking);
		GuardHandle = T->OnGuardChanged.AddUObject(this, &ANexoraDrillPlayerController::HandleTrackingGuard);
	}
	if (UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>())
	{
		TypedHandle = F->OnTypedLine.AddUObject(this, &ANexoraDrillPlayerController::HandleTypedLine);
	}
}

void ANexoraDrillPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UPlayerTrackingSubsystem* T = Tracking.Get())
	{
		T->OnTrackingEvent.Remove(TrackingHandle);
		T->OnGuardChanged.Remove(GuardHandle);
	}
	if (UNexoraFrontEndSubsystem* F = GetGameInstance() ? GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>() : nullptr)
	{
		F->OnTypedLine.Remove(TypedHandle);
	}
	Super::EndPlay(Reason);
}

ANexoraDrillGameModeBase* ANexoraDrillPlayerController::Game() const
{
	return GetWorld() ? GetWorld()->GetAuthGameMode<ANexoraDrillGameModeBase>() : nullptr;
}

void ANexoraDrillPlayerController::SendMove(ENexoraMove M)
{
	if (ANexoraDrillGameModeBase* GM = Game())
	{
		GM->Move(M);
	}
}

void ANexoraDrillPlayerController::SendOption(int32 Index)
{
	if (ANexoraDrillGameModeBase* GM = Game())
	{
		GM->Option(Index);
	}
}

void ANexoraDrillPlayerController::OnGuard()
{
	// Settings > Guard toggles: a second press lowers it.
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	const ANexoraDrillPawn* P = GetPawn<ANexoraDrillPawn>();
	if (S && S->bToggleGuard && P && P->IsGuardUp())
	{
		if (ANexoraDrillGameModeBase* GM = Game()) GM->GuardReleased();
		return;
	}
	SendMove(ENexoraMove::Guard);
}

void ANexoraDrillPlayerController::OnGuardReleased()
{
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	if (S && S->bToggleGuard)
	{
		return; // lowered by the next press
	}
	if (ANexoraDrillGameModeBase* GM = Game())
	{
		GM->GuardReleased();
	}
}

void ANexoraDrillPlayerController::OnPause()
{
	if (ANexoraDrillGameModeBase* GM = Game())
	{
		GM->ShowPauseMenu();
	}
}

void ANexoraDrillPlayerController::OnChat()
{
	ANexoraDrillGameModeBase* GM = Game();
	UNexoraFrontEndSubsystem* F = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>();
	if (GM && GM->WantsChat() && F && !F->IsOpen() && !F->IsChatOpen())
	{
		F->OpenChat(LOCTEXT("ChatPrompt", "Type your answer (A, B, C or the words), then Enter"));
	}
}

void ANexoraDrillPlayerController::HandleTypedLine(const FString& Line)
{
	if (ANexoraDrillGameModeBase* GM = Game())
	{
		GM->Text(Line, true);
	}
}

void ANexoraDrillPlayerController::HandleTracking(const FTrackingMessage& M)
{
	// When the player really moved: detection, plus what a typical webcam itself takes.
	constexpr float WebcamSeconds = 0.07f;
	const float Delay = FMath::Clamp(FMath::Max(0, M.CaptureLatencyMs) / 1000.f + WebcamSeconds, 0.f, 0.3f);
	ENexoraMove Out;
	switch (M.Event)
	{
	case ETrackingEventType::LeftPunch: Out = ENexoraMove::PunchLeft; break;
	case ETrackingEventType::RightPunch: Out = ENexoraMove::PunchRight; break;
	case ETrackingEventType::DodgeLeft: Out = ENexoraMove::SlipLeft; break;
	case ETrackingEventType::DodgeRight: Out = ENexoraMove::SlipRight; break;
	default: return;
	}
	if (ANexoraDrillGameModeBase* GM = Game())
	{
		GM->Move(Out, Delay);
	}
}

void ANexoraDrillPlayerController::HandleTrackingGuard(bool bUp)
{
	if (bUp)
	{
		if (ANexoraDrillGameModeBase* GM = Game())
		{
			GM->Move(ENexoraMove::Guard, 0.24f); // held for a moment before it counts as a guard
		}
	}
	else
	{
		OnGuardReleased();
	}
}

// ---------------------------------------------------------------- HUD

void ANexoraDrillHUD::Text(const FString& S, float X, float Y, float Scale, const FLinearColor& C, float AlignX, bool bLarge)
{
	UFont* Font = bLarge ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
	float W = 0.f, H = 0.f;
	GetTextSize(S, W, H, Font, Scale);
	DrawText(S, FLinearColor(0, 0, 0, C.A * 0.8f), X - W * AlignX + 2.f, Y + 2.f, Font, Scale);
	DrawText(S, C, X - W * AlignX, Y, Font, Scale);
}

void ANexoraDrillHUD::DrawHUD()
{
	Super::DrawHUD();
	const ANexoraDrillGameModeBase* GM = GetWorld()->GetAuthGameMode<ANexoraDrillGameModeBase>();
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
	const FLinearColor Accent(0.f, 0.75f, 1.f), Dim(0.75f, 0.78f, 0.82f);
	FNexoraDrillHud S;
	GM->FillHud(S);
	UFont* Medium = GEngine->GetMediumFont();

	const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	if (S.RedFlash > 0.f && !(Settings && Settings->bReduceFlashes))
	{
		const float A = 0.35f * FMath::Clamp(S.RedFlash, 0.f, 1.f);
		const float E = 70.f * UIScale;
		DrawRect(FLinearColor(0.8f, 0.f, 0.f, A), 0, 0, W, E);
		DrawRect(FLinearColor(0.8f, 0.f, 0.f, A), 0, H - E, W, E);
		DrawRect(FLinearColor(0.8f, 0.f, 0.f, A), 0, E, E, H - 2 * E);
		DrawRect(FLinearColor(0.8f, 0.f, 0.f, A), W - E, E, E, H - 2 * E);
	}

	// Top panel: the game and its status line.
	DrawRect(FLinearColor(0.01f, 0.015f, 0.03f, 0.55f), W * 0.5f - 260.f * UIScale, 16.f * UIScale, 520.f * UIScale, 92.f * UIScale);
	Text(S.Title, W * 0.5f, 22.f * UIScale, UIScale * 1.1f, Accent, 0.5f);
	Text(S.Status, W * 0.5f, 52.f * UIScale, UIScale * 1.25f, FLinearColor::White, 0.5f);

	const int32 Count = GM->GetCountdownNumber();
	if (Count > 0)
	{
		Text(FString::FromInt(Count), W * 0.5f, H * 0.3f, UIScale * 4.f, FLinearColor::White, 0.5f, true);
		if (!S.Instructions.IsEmpty())
		{
			Text(S.Instructions, W * 0.5f, H * 0.62f, UIScale * 1.1f, Dim, 0.5f);
		}
	}
	else if (!S.Call.IsEmpty())
	{
		Text(S.Call, W * 0.5f, H * 0.18f, UIScale * 2.4f, S.CallColor, 0.5f, true);
		if (S.CallBar >= 0.f)
		{
			const float BarW = 360.f * UIScale * FMath::Clamp(S.CallBar, 0.f, 1.f);
			DrawRect(S.CallColor.CopyWithNewOpacity(0.85f), W * 0.5f - BarW * 0.5f, H * 0.18f + 70.f * UIScale, BarW, 6.f * UIScale);
		}
	}

	// Centre-left panel (questions, sequences), with simple word wrap.
	if (S.Panel.Num())
	{
		const float PX = 36.f * UIScale, PW = W * 0.40f, Scale = UIScale * 1.15f;
		TArray<TPair<FString, FLinearColor>> Lines;
		for (int32 i = 0; i < S.Panel.Num(); ++i)
		{
			const FLinearColor C = S.PanelColors.IsValidIndex(i) ? S.PanelColors[i] : FLinearColor::White;
			TArray<FString> Words;
			S.Panel[i].ParseIntoArray(Words, TEXT(" "));
			FString Cur;
			for (const FString& Word : Words)
			{
				const FString Trial = Cur.IsEmpty() ? Word : Cur + TEXT(" ") + Word;
				float TW = 0.f, TH = 0.f;
				GetTextSize(Trial, TW, TH, Medium, Scale);
				if (TW > PW - 40.f * UIScale && !Cur.IsEmpty())
				{
					Lines.Add({ Cur, C });
					Cur = Word;
				}
				else
				{
					Cur = Trial;
				}
			}
			Lines.Add({ Cur, C });
			Lines.Add({ FString(), C }); // a little space between entries
		}
		const float LH = 30.f * UIScale;
		const float PH = Lines.Num() * LH + 24.f * UIScale;
		const float PY = H * 0.5f - PH * 0.5f;
		DrawRect(FLinearColor(0.01f, 0.015f, 0.03f, 0.72f), PX, PY, PW, PH);
		DrawRect(Accent.CopyWithNewOpacity(0.8f), PX, PY, 4.f * UIScale, PH);
		float Y = PY + 14.f * UIScale;
		for (const auto& L : Lines)
		{
			if (!L.Key.IsEmpty())
			{
				Text(L.Key, PX + 22.f * UIScale, Y, Scale, L.Value);
			}
			Y += L.Key.IsEmpty() ? LH * 0.35f : LH;
		}
	}

	FString Msg;
	FLinearColor MsgColor;
	float Age = 0.f;
	if (GM->GetFeedback(Msg, MsgColor, Age) && Age < 0.9f)
	{
		Text(Msg, W * 0.5f, H * 0.72f, UIScale * 1.5f, MsgColor.CopyWithNewOpacity(FMath::Clamp((0.9f - Age) / 0.25f, 0.f, 1.f)), 0.5f, true);
	}

	if (!S.Subtitle.IsEmpty() && (!Settings || Settings->bSubtitles))
	{
		const float Scale = UIScale * 1.15f * (Settings ? Settings->SubtitleScale : 1.f);
		const FString Line = S.Speaker.IsEmpty() ? S.Subtitle : S.Speaker + TEXT(":  ") + S.Subtitle;
		float TW = 0.f, TH = 0.f;
		GetTextSize(Line, TW, TH, Medium, Scale);
		const float Y = H - 150.f * UIScale;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), W * 0.5f - TW * 0.5f - 14.f, Y - 6.f, TW + 28.f, TH + 12.f);
		Text(Line, W * 0.5f, Y, Scale, FLinearColor::White, 0.5f);
	}
	NexoraPoseHud::Draw(Canvas, GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>(), UIScale, true);
	if (!S.Footer.IsEmpty())
	{
		Text(S.Footer, 30.f * UIScale, H - 70.f * UIScale, UIScale, Dim);
	}
	if (!S.Hints.IsEmpty())
	{
		Text(S.Hints, W - 30.f * UIScale, H - 44.f * UIScale, UIScale, Dim, 1.f);
	}
}

#undef LOCTEXT_NAMESPACE
