// Copyright Nexora project.
#include "Player/NexoraBoxingPlayerController.h"

#include "Combat/BoxingCombatSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "NexoraLog.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "Tracking/TrackingProtocol.h"
#include "UI/NexoraBoxingHUD.h"
#include "Voice/NexoraVoiceSubsystem.h"
#include "Game/NexoraBoxingGameMode.h"
#include "Settings/NexoraUserSettings.h"
#include "UI/NexoraFrontEnd.h"

namespace
{
	const TCHAR* RejectReasonText(EBoxingRejectReason Reason)
	{
		switch (Reason)
		{
		case EBoxingRejectReason::None: return TEXT("accepted");
		case EBoxingRejectReason::NotFighting: return TEXT("ignored: no round running");
		case EBoxingRejectReason::Paused: return TEXT("ignored: paused");
		case EBoxingRejectReason::Cooldown: return TEXT("ignored: cooldown");
		case EBoxingRejectReason::Stamina: return TEXT("ignored: out of stamina");
		}
		return TEXT("?");
	}
}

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
	TrackingDebugAction = MakeAction(TEXT("IA_ToggleTrackingDebug"));
	TalkAction = MakeAction(TEXT("IA_Talk"));
	VoiceDebugAction = MakeAction(TEXT("IA_ToggleVoiceDebug"));
	ChatAction = MakeAction(TEXT("IA_Chat"));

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
	Map(TrackingDebugAction, { EKeys::F3, EKeys::Gamepad_Special_Left });
	Map(TalkAction, { EKeys::V, EKeys::Gamepad_RightThumbstick });
	Map(VoiceDebugAction, { EKeys::F4 });
	Map(ChatAction, { EKeys::T });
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
	Input->BindAction(TrackingDebugAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnToggleTrackingDebug);
	Input->BindAction(TalkAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnTalkPressed);
	Input->BindAction(TalkAction, ETriggerEvent::Completed, this, &ANexoraBoxingPlayerController::OnTalkReleased);
	Input->BindAction(VoiceDebugAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnToggleVoiceDebug);
	Input->BindAction(ChatAction, ETriggerEvent::Started, this, &ANexoraBoxingPlayerController::OnChat);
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
	BindTracking();
}

void ANexoraBoxingPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindTracking();
	Super::EndPlay(EndPlayReason);
}

void ANexoraBoxingPlayerController::BindTracking()
{
	UGameInstance* GameInstance = GetGameInstance();
	UPlayerTrackingSubsystem* Subsystem = GameInstance ? GameInstance->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}
	Tracking = Subsystem;
	TrackingEventHandle = Subsystem->OnTrackingEvent.AddUObject(this, &ANexoraBoxingPlayerController::HandleTrackingEvent);
	TrackingGuardHandle = Subsystem->OnGuardChanged.AddUObject(this, &ANexoraBoxingPlayerController::HandleTrackingGuard);
	bTrackerGuard = Subsystem->IsGuardActive();
}

void ANexoraBoxingPlayerController::UnbindTracking()
{
	if (UPlayerTrackingSubsystem* Subsystem = Tracking.Get())
	{
		Subsystem->OnTrackingEvent.Remove(TrackingEventHandle);
		Subsystem->OnGuardChanged.Remove(TrackingGuardHandle);
	}
	Tracking.Reset();
	bTrackerGuard = false;
}

void ANexoraBoxingPlayerController::HandleTrackingEvent(const FTrackingMessage& Message)
{
	UBoxingCombatSubsystem* Combat = GetCombat();
	if (!Combat)
	{
		return;
	}
	// "Left"/"right" are the player's anatomical sides (the tracker un-mirrors), as for the keys.
	EBoxingRejectReason Result = EBoxingRejectReason::None;
	switch (Message.Event)
	{
	case ETrackingEventType::LeftPunch:
	case ETrackingEventType::RightPunch:
		Result = Combat->ThrowPunch(Message.Event == ETrackingEventType::LeftPunch ? EBoxingHand::Left : EBoxingHand::Right);
		++TrackerStats.Punches;
		TrackerStats.PunchesAccepted += Result == EBoxingRejectReason::None ? 1 : 0;
		break;
	case ETrackingEventType::DodgeLeft:
	case ETrackingEventType::DodgeRight:
		Result = Combat->Dodge(Message.Event == ETrackingEventType::DodgeLeft ? EBoxingDodgeDirection::Left : EBoxingDodgeDirection::Right);
		++TrackerStats.Dodges;
		TrackerStats.DodgesAccepted += Result == EBoxingRejectReason::None ? 1 : 0;
		break;
	default:
		return; // guard arrives through HandleTrackingGuard; state events are shown by the HUD
	}
	TrackerStats.LastAction = NexoraTracking::EventName(Message.Event);
	TrackerStats.LastResult = RejectReasonText(Result);
	TrackerStats.LastActionTime = FPlatformTime::Seconds();
}

void ANexoraBoxingPlayerController::HandleTrackingGuard(bool bGuard)
{
	bTrackerGuard = bGuard;
	ApplyGuard();
	if (bGuard)
	{
		++TrackerStats.GuardRaises;
		const UBoxingCombatSubsystem* Combat = GetCombat();
		const bool bApplied = Combat && Combat->GetSnapshot().bGuardActive;
		TrackerStats.GuardApplied += bApplied ? 1 : 0;
		TrackerStats.LastAction = TEXT("GUARD_ON");
		TrackerStats.LastResult = bApplied ? TEXT("guard up") : TEXT("guard held until the round runs");
		TrackerStats.LastActionTime = FPlatformTime::Seconds();
	}
}

void ANexoraBoxingPlayerController::ApplyGuard()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->SetGuard(bGuardHeld || bTrackerGuard);
	}
}

void ANexoraBoxingPlayerController::OnToggleTrackingDebug()
{
	if (ANexoraBoxingHUD* BoxingHUD = GetHUD<ANexoraBoxingHUD>())
	{
		BoxingHUD->ToggleTrackingDebug();
	}
}

void ANexoraBoxingPlayerController::OnTalkPressed()
{
	UGameInstance* GameInstance = GetGameInstance();
	if (UNexoraVoiceSubsystem* Voice = GameInstance ? GameInstance->GetSubsystem<UNexoraVoiceSubsystem>() : nullptr)
	{
		Voice->SetTalkKeyDown(true);
	}
}

void ANexoraBoxingPlayerController::OnTalkReleased()
{
	UGameInstance* GameInstance = GetGameInstance();
	if (UNexoraVoiceSubsystem* Voice = GameInstance ? GameInstance->GetSubsystem<UNexoraVoiceSubsystem>() : nullptr)
	{
		Voice->SetTalkKeyDown(false);
	}
}

void ANexoraBoxingPlayerController::OnToggleVoiceDebug()
{
	if (ANexoraBoxingHUD* BoxingHUD = GetHUD<ANexoraBoxingHUD>())
	{
		BoxingHUD->ToggleVoiceDebug();
	}
}

void ANexoraBoxingPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	// A guard held through the countdown (or a pause), from either input, is applied once fighting is possible.
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		const FBoxingCombatSnapshot S = Combat->GetSnapshot();
		if ((bGuardHeld || bTrackerGuard) && !S.bGuardActive && S.Phase == EBoxingSessionPhase::Fighting && !S.bPaused)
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
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	bGuardHeld = (S && S->bToggleGuard) ? !bGuardHeld : true;
	ApplyGuard();
}

void ANexoraBoxingPlayerController::OnGuardReleased()
{
	const UNexoraUserSettings* S = UNexoraUserSettings::Get();
	if (S && S->bToggleGuard)
	{
		return; // toggle mode: the next press lowers it
	}
	bGuardHeld = false;
	ApplyGuard(); // stays up while the tracker reports guard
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
	if (ANexoraBoxingGameMode* GM = GetWorld()->GetAuthGameMode<ANexoraBoxingGameMode>())
	{
		GM->ShowPauseMenu(); // pauses the fight; Esc / Resume in the menu continues
		return;
	}
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		Combat->TogglePause();
	}
}

void ANexoraBoxingPlayerController::OnChat()
{
	if (UNexoraFrontEndSubsystem* FrontEnd = GetGameInstance()->GetSubsystem<UNexoraFrontEndSubsystem>())
	{
		if (!FrontEnd->IsOpen())
		{
			FrontEnd->OpenChat(NSLOCTEXT("NexoraBoxing", "ChatPrompt", "Say something to Tobi, then Enter (Esc to cancel)"));
		}
	}
}

void ANexoraBoxingPlayerController::OnStartOrRestart()
{
	if (UBoxingCombatSubsystem* Combat = GetCombat())
	{
		const FBoxingCombatSnapshot S = Combat->GetSnapshot();
		if (S.Phase == EBoxingSessionPhase::Finished || S.Phase == EBoxingSessionPhase::NotStarted)
		{
			if (ANexoraBoxingGameMode* GM = GetWorld()->GetAuthGameMode<ANexoraBoxingGameMode>())
			{
				GM->StartFight(); // with the player's settings
			}
			else
			{
				Combat->StartSession();
			}
		}
		else if (S.bPaused)
		{
			Combat->SetCombatPaused(false);
		}
	}
}
