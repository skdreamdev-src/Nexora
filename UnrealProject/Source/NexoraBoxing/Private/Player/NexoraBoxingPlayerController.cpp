// Copyright Nexora project.
#include "Player/NexoraBoxingPlayerController.h"

#include "Combat/BoxingCombatSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "NexoraLog.h"

void ANexoraBoxingPlayerController::CreateInputObjects()
{
	if (MappingContext)
	{
		return;
	}
	auto MakeAction = [this](const TCHAR* Name)
	{
		UInputAction* Action = NewObject<UInputAction>(this, Name);
		Action->ValueType = EInputActionValueType::Boolean;
		return Action;
	};
	LeftPunchAction = MakeAction(TEXT("IA_LeftPunch"));
	RightPunchAction = MakeAction(TEXT("IA_RightPunch"));
	GuardAction = MakeAction(TEXT("IA_Guard"));
	DodgeLeftAction = MakeAction(TEXT("IA_DodgeLeft"));
	DodgeRightAction = MakeAction(TEXT("IA_DodgeRight"));
	PauseAction = MakeAction(TEXT("IA_Pause"));
	StartAction = MakeAction(TEXT("IA_Start"));

	MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_BoxingFallback"));
	auto Map = [this](UInputAction* Action, std::initializer_list<FKey> Keys)
	{
		for (const FKey& Key : Keys)
		{
			MappingContext->MapKey(Action, Key);
		}
	};
	Map(LeftPunchAction, { EKeys::Q, EKeys::LeftMouseButton, EKeys::Gamepad_LeftShoulder });
	Map(RightPunchAction, { EKeys::E, EKeys::RightMouseButton, EKeys::Gamepad_RightShoulder });
	Map(GuardAction, { EKeys::SpaceBar, EKeys::LeftShift, EKeys::Gamepad_LeftTrigger });
	Map(DodgeLeftAction, { EKeys::A, EKeys::Left, EKeys::Gamepad_DPad_Left });
	Map(DodgeRightAction, { EKeys::D, EKeys::Right, EKeys::Gamepad_DPad_Right });
	Map(PauseAction, { EKeys::P, EKeys::Escape, EKeys::Gamepad_Special_Right });
	Map(StartAction, { EKeys::Enter, EKeys::Gamepad_FaceButton_Bottom });
}

void ANexoraBoxingPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	CreateInputObjects();

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Input)
	{
		UE_LOG(LogNexora, Error, TEXT("Enhanced Input component missing: check DefaultInputComponentClass in DefaultInput.ini."));
		return;
	}
	Input->BindAction(LeftPunchAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnLeftPunch);
	Input->BindAction(RightPunchAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnRightPunch);
	Input->BindAction(GuardAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnGuardPressed);
	Input->BindAction(GuardAction, ETriggerEvent::Completed, this, &ANexoraBoxingPlayerController::OnGuardReleased);
	Input->BindAction(DodgeLeftAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnDodgeLeft);
	Input->BindAction(DodgeRightAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnDodgeRight);
	Input->BindAction(PauseAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnPause);
	Input->BindAction(StartAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnStartOrRestart);
}

void ANexoraBoxingPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController())
	{
		return;
	}
	CreateInputObjects();
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Subsystem->AddMappingContext(MappingContext, 0);
	}
	SetInputMode(FInputModeGameOnly());
	SetShowMouseCursor(false);
}

void ANexoraBoxingPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	// A guard held through the countdown (or a pause) is applied once fighting is possible.
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		const FBoxingCombatSnapshot S = Combat->GetSnapshot();
		if (bGuardHeld && !S.bGuardActive && S.Phase == EBoxingSessionPhase::Fighting && !S.bPaused)
		{
			Combat->SetGuard(true);
		}
	}
}

UBoxingCombatSubsystem* ANexoraBoxingPlayerController::GetCombat() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UBoxingCombatSubsystem>() : nullptr;
}

void ANexoraBoxingPlayerController::OnLeftPunch()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->ThrowPunch(EBoxingHand::Left);
	}
}

void ANexoraBoxingPlayerController::OnRightPunch()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->ThrowPunch(EBoxingHand::Right);
	}
}

void ANexoraBoxingPlayerController::OnGuardPressed()
{
	bGuardHeld = true;
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->SetGuard(true);
	}
}

void ANexoraBoxingPlayerController::OnGuardReleased()
{
	bGuardHeld = false;
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->SetGuard(false);
	}
}

void ANexoraBoxingPlayerController::OnDodgeLeft()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->Dodge(EBoxingDodgeDirection::Left);
	}
}

void ANexoraBoxingPlayerController::OnDodgeRight()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->Dodge(EBoxingDodgeDirection::Right);
	}
}

void ANexoraBoxingPlayerController::OnPause()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->TogglePause();
	}
}

void ANexoraBoxingPlayerController::OnStartOrRestart()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		const FBoxingCombatSnapshot S = Combat->GetSnapshot();
		if (S.Phase == EBoxingSessionPhase::Finished || S.Phase == EBoxingSessionPhase::NotStarted)
		{
			Combat->StartSession();
		}
		else if (S.bPaused)
		{
			Combat->SetCombatPaused(false);
		}
	}
}
