// Copyright Nexora project.
#include "Player/NexoraBoxerPawn.h"

#include "Camera/CameraComponent.h"
#include "Combat/BoxingCombatSubsystem.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Tracking/PlayerTrackingSubsystem.h"
#include "Settings/NexoraUserSettings.h"

ANexoraBoxerPawn::ANexoraBoxerPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::Disabled;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	CameraRig = CreateDefaultSubobject<USceneComponent>(TEXT("CameraRig"));
	CameraRig->SetupAttachment(Root);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraRig);
	Camera->SetFieldOfView(85.f);
	Camera->bUsePawnControlRotation = false;

	Arms.Create(this, Camera);
}

void ANexoraBoxerPawn::BeginPlay()
{
	Super::BeginPlay();
	SnapToFloor();
	Arms.Dress(GloveColor);
	if (UBoxingCombatSubsystem* Subsystem = GetWorld()->GetSubsystem<UBoxingCombatSubsystem>())
	{
		Combat = Subsystem;
		Subsystem->OnCombatEvent.AddDynamic(this, &ANexoraBoxerPawn::HandleCombatEvent);
	}
}

void ANexoraBoxerPawn::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UBoxingCombatSubsystem* Subsystem = Combat.Get())
	{
		Subsystem->OnCombatEvent.RemoveDynamic(this, &ANexoraBoxerPawn::HandleCombatEvent);
	}
	Super::EndPlay(Reason);
}

void ANexoraBoxerPawn::SnapToFloor()
{
	// Player starts sit roughly 90 cm above the floor; find the real surface below.
	const FVector Start = GetActorLocation() + FVector(0, 0, 20.f);
	const FVector End = GetActorLocation() - FVector(0, 0, 400.f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(NexoraPawnFloor), false, this);
	const float FloorOffset = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params)
		? static_cast<float>(Hit.ImpactPoint.Z - GetActorLocation().Z)
		: -90.f;
	RigBaseZ = FloorOffset + EyeHeight;
	CameraRig->SetRelativeLocation(FVector(0, 0, RigBaseZ));
}

void ANexoraBoxerPawn::HandleCombatEvent(const FBoxingCombatEvent& Event)
{
	const int32 H = Event.Hand == EBoxingHand::Left ? 0 : 1;
	switch (Event.Type)
	{
	case EBoxingEventType::PunchLanded:
	case EBoxingEventType::PunchCounter:
	case EBoxingEventType::PunchBlocked:
		Arms.Punch(H);
		break;
	case EBoxingEventType::PunchRejected:
		if (Event.RejectReason == EBoxingRejectReason::Stamina)
		{
			Arms.WeakPunch(H); // too tired
		}
		break;
	case EBoxingEventType::PlayerHit:
		HitShake = 1.f;
		break;
	case EBoxingEventType::PlayerBlocked:
		BlockShake = 1.f;
		break;
	default:
		break;
	}
}

void ANexoraBoxerPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	HitShake = FMath::Max(0.f, HitShake - DeltaSeconds * 3.f);
	BlockShake = FMath::Max(0.f, BlockShake - DeltaSeconds * 5.f);

	const FBoxingCombatSnapshot S = Combat.IsValid() ? Combat->GetSnapshot() : FBoxingCombatSnapshot();

	const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	const UPlayerTrackingSubsystem* Tracking = GetGameInstance() ? GetGameInstance()->GetSubsystem<UPlayerTrackingSubsystem>() : nullptr;
	const FNexoraPlayerPose* Pose = Tracking && (!Settings || Settings->bFollowArms) ? Tracking->GetFreshPose() : nullptr;

	// Camera: the player's own head movement (webcam), breathing, dodge slip and hit reaction.
	const bool bHead = Pose && Pose->HasPerson();
	HeadLive = FMath::FInterpConstantTo(HeadLive, bHead ? 1.f : 0.f, DeltaSeconds, 2.f);
	HeadOffset = FMath::VInterpTo(HeadOffset, bHead ? NexoraHead::ToCamera(Pose->Head) : FVector::ZeroVector, DeltaSeconds, 12.f);
	FVector Offset(0.f, 0.f, FMath::Sin(Clock * 1.6f) * 0.8f);
	// His fist must end in front of the eyes, not behind them: ride the punch backwards.
	const bool bStriking = S.OpponentState == EOpponentCombatState::Striking;
	Ride = FMath::FInterpTo(Ride, bStriking ? 1.f : 0.f, DeltaSeconds, bStriking ? 24.f : 5.f);
	FRotator Rot = FRotator::ZeroRotator;
	if (S.bDodging)
	{
		const float Dir = S.DodgeDirection == EBoxingDodgeDirection::Left ? -1.f : 1.f;
		// A player who really leaned already moved the camera.
		const float Curve = FMath::Sin(S.DodgeProgress * PI) * FMath::Lerp(1.f, 0.45f, HeadLive);
		Offset += FVector(-4.f * Curve, Dir * 38.f * Curve, -9.f * Curve);
		Rot.Roll = Dir * 7.f * Curve;
	}
	if (HitShake > 0.f)
	{
		const float Shake = HitShake * HitShake;
		Offset += FVector(-10.f * Shake, FMath::Sin(Clock * 61.f) * 2.5f * Shake, FMath::Sin(Clock * 47.f) * 2.f * Shake);
		Rot.Pitch += 6.f * Shake;
		Rot.Yaw += FMath::Sin(Clock * 53.f) * 2.f * Shake;
	}
	Offset += HeadOffset;
	const float RideCm = 30.f * Ride; // not scaled by the comfort setting: it keeps his glove out of the view
	Rot.Roll += FMath::Clamp(static_cast<float>(HeadOffset.Y) * 0.16f, -6.f, 6.f);
	// Comfort setting: hit shake scales to zero; the slip keeps a third of its motion so it stays readable.
	const float Motion = Settings ? FMath::Clamp(Settings->CameraMotionScale, 0.f, 1.f) : 1.f;
	Offset *= FMath::Lerp(0.35f, 1.f, Motion);
	Rot.Pitch *= Motion;
	Rot.Yaw *= Motion;
	Rot.Roll *= FMath::Lerp(0.2f, 1.f, Motion);
	CameraRig->SetRelativeLocationAndRotation(FVector(-RideCm, 0, RigBaseZ) + Offset, Rot);

	Arms.Tick(DeltaSeconds, S.bGuardActive, BlockShake, Pose);
}
