// Copyright Nexora project.
#include "Player/NexoraBoxerPawn.h"

#include "Camera/CameraComponent.h"
#include "Combat/BoxingCombatSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Visual/NexoraShapeKit.h"
#include "Settings/NexoraUserSettings.h"

using namespace NexoraShapes;

namespace
{
	// Glove poses in camera space (X forward, Y right, Z up), cm.
	const FVector RestPose(46.f, 22.f, -30.f);
	const FVector GuardPose(36.f, 11.5f, -16.f); // low enough to keep the opponent in view
	const FVector PunchPose(82.f, 5.f, -9.f);
	constexpr float PunchOut = 0.07f;  // seconds to full extension
	constexpr float PunchBack = 0.16f; // seconds to retract
}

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

	for (int32 i = 0; i < 2; ++i)
	{
		const TCHAR* S = i == 0 ? TEXT("L") : TEXT("R");
		Gloves.Add(CreatePart(this, Camera, *FString::Printf(TEXT("Glove%s"), S), EShape::Sphere, false));
		Cuffs.Add(CreatePart(this, Gloves[i], *FString::Printf(TEXT("Cuff%s"), S), EShape::Cylinder, false));
		Forearms.Add(CreatePart(this, Camera, *FString::Printf(TEXT("Forearm%s"), S), EShape::Cylinder, false));
		// Cuff sits behind the glove; values are in the glove's (scaled) space.
		Cuffs[i]->SetRelativeTransform(FTransform(FRotator(90.f, 0, 0), FVector(-45.f, 0, 0), FVector(0.62f, 0.85f, 0.2f)));
		GloveCurrent[i] = FVector(RestPose.X, (i == 0 ? -1.f : 1.f) * RestPose.Y, RestPose.Z);
	}
}

void ANexoraBoxerPawn::BeginPlay()
{
	Super::BeginPlay();
	SnapToFloor();
	for (int32 i = 0; i < 2; ++i)
	{
		ApplySurface(Gloves[i], GloveColor, 0.28f);
		ApplySurface(Cuffs[i], FLinearColor(0.85f, 0.85f, 0.85f), 0.6f);
		ApplySurface(Forearms[i], FLinearColor(0.42f, 0.27f, 0.19f), 0.55f);
	}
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
		PunchAge[H] = 0.f;
		break;
	case EBoxingEventType::PunchRejected:
		if (Event.RejectReason == EBoxingRejectReason::Stamina)
		{
			RejectAge[H] = 0.f; // weak half-punch: too tired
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

	// Camera: breathing, dodge slip and hit reaction.
	FVector Offset(0.f, 0.f, FMath::Sin(Clock * 1.6f) * 0.8f);
	FRotator Rot = FRotator::ZeroRotator;
	if (S.bDodging)
	{
		const float Dir = S.DodgeDirection == EBoxingDodgeDirection::Left ? -1.f : 1.f;
		const float Curve = FMath::Sin(S.DodgeProgress * PI);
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
	// Comfort setting: hit shake scales to zero; the slip keeps a third of its motion so it stays readable.
	const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
	const float Motion = Settings ? FMath::Clamp(Settings->CameraMotionScale, 0.f, 1.f) : 1.f;
	Offset *= FMath::Lerp(0.35f, 1.f, Motion);
	Rot.Pitch *= Motion;
	Rot.Yaw *= Motion;
	Rot.Roll *= FMath::Lerp(0.2f, 1.f, Motion);
	CameraRig->SetRelativeLocationAndRotation(FVector(0, 0, RigBaseZ) + Offset, Rot);

	UpdateGloves(DeltaSeconds, S);
}

void ANexoraBoxerPawn::UpdateGloves(float DeltaSeconds, const FBoxingCombatSnapshot& S)
{
	GuardBlend = FMath::FInterpTo(GuardBlend, S.bGuardActive ? 1.f : 0.f, DeltaSeconds, 14.f);
	for (int32 i = 0; i < 2; ++i)
	{
		const float Side = i == 0 ? -1.f : 1.f;
		PunchAge[i] += DeltaSeconds;
		RejectAge[i] += DeltaSeconds;

		const FVector Rest(RestPose.X, Side * RestPose.Y, RestPose.Z + FMath::Sin(Clock * 2.2f + i) * 0.8f);
		const FVector Guard(GuardPose.X, Side * GuardPose.Y, GuardPose.Z);
		FVector Target = FMath::Lerp(Rest, Guard, GuardBlend);

		float Extension = 0.f;
		if (PunchAge[i] < PunchOut)
		{
			Extension = FMath::Sin(PunchAge[i] / PunchOut * PI * 0.5f);
		}
		else if (PunchAge[i] < PunchOut + PunchBack)
		{
			Extension = 1.f - FMath::SmoothStep(0.f, 1.f, (PunchAge[i] - PunchOut) / PunchBack);
		}
		const float Weak = RejectAge[i] < 0.25f ? FMath::Sin(RejectAge[i] / 0.25f * PI) * 0.3f : 0.f;
		const FVector Punch(PunchPose.X, Side * PunchPose.Y, PunchPose.Z);
		Target = FMath::Lerp(Target, Punch, FMath::Max(Extension, Weak));
		Target.X -= BlockShake * 7.f * GuardBlend;

		// Punches snap; everything else eases.
		GloveCurrent[i] = Extension > 0.f ? Target : FMath::VInterpTo(GloveCurrent[i], Target, DeltaSeconds, 18.f);

		const float Twist = Extension * Side * -70.f; // knuckles turn over at full extension
		Gloves[i]->SetRelativeTransform(FTransform(FRotator(0.f, 0.f, Twist), GloveCurrent[i], FVector(0.22f, 0.15f, 0.165f)));
		// Forearm from just behind the glove down/back out of view.
		const FVector Wrist = GloveCurrent[i] - FVector(11.f, 0.f, 0.f);
		const FVector Elbow(Wrist.X - 38.f, Side * (RestPose.Y + 10.f), -48.f);
		PlaceRod(Forearms[i], Elbow, Wrist, 9.5f);
	}
}
