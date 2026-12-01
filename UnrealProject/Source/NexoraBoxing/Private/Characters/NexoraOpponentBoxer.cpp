// Copyright Nexora project.
#include "Characters/NexoraOpponentBoxer.h"

#include "Animation/AnimSequence.h"
#include "Characters/NexoraBoxerAnimInstance.h"
#include "Combat/BoxingCombatSubsystem.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "NexoraLog.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Visual/NexoraShapeKit.h"
#include "Settings/NexoraUserSettings.h"

using namespace NexoraShapes;

namespace
{
	// Body measurements in cm (actor space, origin between the feet, facing +X).
	constexpr float PelvisZ = 98.f;
	constexpr float UpperArm = 31.f;
	constexpr float Forearm = 29.f;
	const FVector ShoulderInBody(0.f, 21.f, 50.f); // relative to the pelvis pivot, Y mirrored per side
	const FVector HeadInBody(2.f, 0.f, 78.f);
}

ANexoraOpponentBoxer::ANexoraOpponentBoxer()
{
	PrimaryActorTick.bCanEverTick = true;
	Tags.Add(TEXT("NexoraCharacter")); // other activities find characters by this tag, not by class

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Character"));
	Body->SetupAttachment(Root);
	Body->SetRelativeRotation(FRotator(0.f, -90.f, 0.f)); // the imported mesh faces +Y; the actor faces +X
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	CharacterMesh = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Nexora/Characters/Opponent01/SK_Opponent01.SK_Opponent01")));
	Voice = CreateDefaultSubobject<UAudioComponent>(TEXT("Voice"));
	Voice->SetupAttachment(Body, TEXT("head"));
	Voice->bAutoActivate = false;
	Voice->bAllowSpatialization = true;
	BodyPivot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyPivot"));
	BodyPivot->SetupAttachment(Root);
	BodyPivot->SetRelativeLocation(FVector(0, 0, PelvisZ));

	Shorts = CreatePart(this, BodyPivot, TEXT("Shorts"), EShape::Cylinder);
	Waistband = CreatePart(this, BodyPivot, TEXT("Waistband"), EShape::Cylinder);
	Torso = CreatePart(this, BodyPivot, TEXT("Torso"), EShape::Sphere);
	Chest = CreatePart(this, BodyPivot, TEXT("Chest"), EShape::Sphere);
	Neck = CreatePart(this, BodyPivot, TEXT("Neck"), EShape::Cylinder);
	HeadPivot = CreateDefaultSubobject<USceneComponent>(TEXT("HeadPivot"));
	HeadPivot->SetupAttachment(BodyPivot);
	Head = CreatePart(this, HeadPivot, TEXT("Head"), EShape::Sphere);
	Hair = CreatePart(this, HeadPivot, TEXT("Hair"), EShape::Sphere);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const TCHAR* S = Side == 0 ? TEXT("L") : TEXT("R");
		Eyes.Add(CreatePart(this, HeadPivot, *FString::Printf(TEXT("Eye%s"), S), EShape::Sphere, false));
		Thighs.Add(CreatePart(this, Root, *FString::Printf(TEXT("Thigh%s"), S), EShape::Cylinder));
		Shins.Add(CreatePart(this, Root, *FString::Printf(TEXT("Shin%s"), S), EShape::Cylinder));
		Shoes.Add(CreatePart(this, Root, *FString::Printf(TEXT("Shoe%s"), S), EShape::Cube));
		UpperArms.Add(CreatePart(this, Root, *FString::Printf(TEXT("UpperArm%s"), S), EShape::Cylinder));
		Forearms.Add(CreatePart(this, Root, *FString::Printf(TEXT("Forearm%s"), S), EShape::Cylinder));
		Gloves.Add(CreatePart(this, Root, *FString::Printf(TEXT("Glove%s"), S), EShape::Sphere));
		Cuffs.Add(CreatePart(this, Root, *FString::Printf(TEXT("Cuff%s"), S), EShape::Cylinder));
	}

	// Static body layout (parts parented to BodyPivot / HeadPivot move with them).
	PlaceBox(Shorts, FVector(0, 0, -4.f), FVector(36.f, 40.f, 30.f));
	PlaceBox(Waistband, FVector(0, 0, 12.f), FVector(37.f, 41.f, 5.f));
	PlaceBox(Torso, FVector(0, 0, 30.f), FVector(30.f, 40.f, 50.f));
	PlaceBox(Chest, FVector(1.f, 0, 47.f), FVector(28.f, 50.f, 24.f));
	PlaceBox(Neck, FVector(0, 0, 62.f), FVector(13.f, 13.f, 14.f));
	HeadPivot->SetRelativeLocation(HeadInBody);
	PlaceBox(Head, FVector::ZeroVector, FVector(21.f, 18.f, 25.f));
	PlaceBox(Hair, FVector(-2.f, 0, 5.f), FVector(21.5f, 18.5f, 18.f));
	PlaceBox(Eyes[0], FVector(9.2f, -3.6f, 2.f), FVector(2.2f, 2.2f, 1.6f));
	PlaceBox(Eyes[1], FVector(9.2f, 3.6f, 2.f), FVector(2.2f, 2.2f, 1.6f));

	for (int32 i = 0; i < 2; ++i)
	{
		GloveCurrent[i] = FVector(30.f, i == 0 ? -16.f : 16.f, 140.f);
	}
}

void ANexoraOpponentBoxer::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyLook(0.f, 0.f);
	UpdatePose(0.f, FBoxingCombatSnapshot());
}

void ANexoraOpponentBoxer::BeginPlay()
{
	Super::BeginPlay();
	LastFlash = LastGlow = -1.f;
	ApplyLook(0.f, 0.f);
	TryEnableCharacter();
	if (UWorld* World = GetWorld())
	{
		if (UBoxingCombatSubsystem* Subsystem = World->GetSubsystem<UBoxingCombatSubsystem>())
		{
			Combat = Subsystem;
			Subsystem->OnCombatEvent.AddDynamic(this, &ANexoraOpponentBoxer::HandleCombatEvent);
		}
	}
}

void ANexoraOpponentBoxer::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UBoxingCombatSubsystem* Subsystem = Combat.Get())
	{
		Subsystem->OnCombatEvent.RemoveDynamic(this, &ANexoraOpponentBoxer::HandleCombatEvent);
	}
	Super::EndPlay(Reason);
}

bool ANexoraOpponentBoxer::TryEnableCharacter()
{
	bCharacterMode = false;
	USkeletalMesh* Mesh = CharacterMesh.LoadSynchronous();
	if (!Mesh || !Mesh->GetSkeleton())
	{
		UE_LOG(LogNexora, Warning, TEXT("Opponent: character mesh %s or its skeleton not found; using the shape mannequin."), *CharacterMesh.ToString());
		return false;
	}
	UAnimSequence* Clips[NexoraBoxerClips::Num] = {};
	for (int32 I = 0; I < NexoraBoxerClips::Num; ++I)
	{
		const FString Package = AnimationPathPrefix + NexoraBoxerClips::Name(static_cast<EBoxerClip>(I));
		Clips[I] = LoadObject<UAnimSequence>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)));
		if (!Clips[I] || Clips[I]->GetSkeleton() != Mesh->GetSkeleton())
		{
			UE_LOG(LogNexora, Warning, TEXT("Opponent: clip %s missing or on another skeleton; using the shape mannequin."), *Package);
			return false;
		}
	}
	Body->SetSkeletalMeshAsset(Mesh);
	Body->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	Body->SetAnimInstanceClass(UNexoraBoxerAnimInstance::StaticClass());
	UNexoraBoxerAnimInstance* Anim = Cast<UNexoraBoxerAnimInstance>(Body->GetAnimInstance());
	if (!Anim)
	{
		UE_LOG(LogNexora, Warning, TEXT("Opponent: anim instance could not be created; using the shape mannequin."));
		return false;
	}
	for (int32 I = 0; I < NexoraBoxerClips::Num; ++I)
	{
		const EBoxerClip Clip = static_cast<EBoxerClip>(I);
		Anim->SetClip(Clip, Clips[I]);
		Mixer.SetClipInfo(Clip, UNexoraBoxerAnimInstance::DescribeClip(Clip, Clips[I]));
	}
	GloveMaterials.Reset();
	for (const TCHAR* Slot : { TEXT("M_GloveLeft"), TEXT("M_GloveRight") })
	{
		const int32 Index = Body->GetMaterialIndex(FName(Slot));
		UMaterialInstanceDynamic* Mid = Index != INDEX_NONE ? Body->CreateDynamicMaterialInstance(Index) : nullptr;
		GloveMaterials.Add(Mid);
		UE_LOG(LogNexora, Display, TEXT("Opponent: glove slot %s -> index %d, telegraph material %s"), Slot, Index, Mid ? *Mid->GetName() : TEXT("MISSING"));
	}
	// The shape mannequin stays as the fallback only.
	TArray<UStaticMeshComponent*> Parts;
	GetComponents(Parts);
	for (UStaticMeshComponent* Part : Parts)
	{
		Part->SetVisibility(false);
		Part->SetHiddenInGame(true);
	}
	Mixer.SetBase(EBoxerClip::Idle, 0.f);
	Mixer.GetLayers(Layers);
	Anim->SetLayers(Layers);
	bCharacterMode = true;
	const FBoxerClipInfo Jab = Mixer.GetClipInfo(EBoxerClip::Jab);
	UE_LOG(LogNexora, Display, TEXT("Opponent: rigged character %s with %d clips (jab strike %.3f-%.3f s)."),
		*Mesh->GetName(), NexoraBoxerClips::Num, Jab.StrikeStart, Jab.StrikeEnd);
	return true;
}

void ANexoraOpponentBoxer::UpdateCharacter(float DeltaSeconds, const FBoxingCombatSnapshot& Snapshot)
{
	Director.Update(Snapshot, DeltaSeconds, Mixer);
	Mixer.GetLayers(Layers);
	if (UNexoraBoxerAnimInstance* Anim = Cast<UNexoraBoxerAnimInstance>(Body->GetAnimInstance()))
	{
		Anim->SetLayers(Layers);
	}
	// Telegraph: the attacking glove glows through the wind-up (keyboard players learn the timing).
	const float Pulse = 0.8f + 0.2f * FMath::Sin(Clock * 18.f);
	static const bool bForceGlow = FParse::Param(FCommandLine::Get(), TEXT("NexoraForceTelegraph")); // render check
	if (bForceGlow)
	{
		for (UMaterialInstanceDynamic* Mid : GloveMaterials)
		{
			if (Mid) { Mid->SetVectorParameterValue(TEXT("Emissive"), TelegraphColor * TelegraphNits); }
		}
		return;
	}
	const float Telegraph = Director.GetTelegraph() * Pulse;
	if (FMath::IsNearlyEqual(Telegraph, LastTelegraph, 0.01f))
	{
		return;
	}
	LastTelegraph = Telegraph;
	const int32 Hand = Director.GetAttackHand() == EBoxingHand::Left ? 0 : 1;
	for (int32 I = 0; I < GloveMaterials.Num(); ++I)
	{
		if (UMaterialInstanceDynamic* Mid = GloveMaterials[I])
		{
			const UNexoraUserSettings* Settings = UNexoraUserSettings::Get();
			const float Boost = Settings && Settings->bHighContrastTelegraph ? 2.5f : 1.f;
			Mid->SetVectorParameterValue(TEXT("Emissive"), I == Hand ? TelegraphColor * (TelegraphNits * Boost * Telegraph) : FLinearColor::Black);
		}
	}
	if (Telegraph > 0.5f && !bLoggedTelegraph)
	{
		bLoggedTelegraph = true;
		const int32 Slot = Body->GetMaterialIndex(Hand == 0 ? FName(TEXT("M_GloveLeft")) : FName(TEXT("M_GloveRight")));
		UMaterialInterface* Shown = Body->GetMaterial(Slot);
		FLinearColor Value = FLinearColor::Black;
		const bool bHas = Shown && Shown->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("Emissive")), Value);
		UE_LOG(LogNexora, Verbose, TEXT("Opponent: telegraph %.2f -> slot %d renders %s (our MID: %s), Emissive param %s = %s"),
			Telegraph, Slot, Shown ? *Shown->GetName() : TEXT("null"), Shown == GloveMaterials[Hand] ? TEXT("yes") : TEXT("NO"),
			bHas ? TEXT("found") : TEXT("NOT FOUND"), *Value.ToString());
	}
}

void ANexoraOpponentBoxer::HandleCombatEvent(const FBoxingCombatEvent& Event)
{
	if (bCharacterMode)
	{
		Director.OnCombatEvent(Event);
		return;
	}
	switch (Event.Type)
	{
	case EBoxingEventType::PunchLanded:
		HitReact = 0.7f;
		HitSide = Event.Hand == EBoxingHand::Left ? 1.f : -1.f; // the player's left hand pushes the head to our left
		break;
	case EBoxingEventType::PunchCounter:
		HitReact = 1.f;
		HitSide = Event.Hand == EBoxingHand::Left ? 1.f : -1.f;
		break;
	case EBoxingEventType::PunchBlocked:
		BlockReact = 1.f;
		break;
	case EBoxingEventType::OpponentWindUp:
		StrikeHand = FMath::RandBool() ? 1.f : -1.f;
		break;
	default:
		break;
	}
}

void ANexoraOpponentBoxer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	HitReact = FMath::Max(0.f, HitReact - DeltaSeconds * 3.5f);
	BlockReact = FMath::Max(0.f, BlockReact - DeltaSeconds * 5.f);

	if (bFacePlayer)
	{
		if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
		{
			if (const APawn* Pawn = PC->GetPawn())
			{
				FVector To = Pawn->GetActorLocation() - GetActorLocation();
				To.Z = 0.f;
				if (!To.IsNearlyZero())
				{
					SetActorRotation(FMath::RInterpTo(GetActorRotation(), To.Rotation(), DeltaSeconds, 6.f));
				}
			}
		}
	}

	const FBoxingCombatSnapshot Snapshot = Combat.IsValid() ? Combat->GetSnapshot() : FBoxingCombatSnapshot();
	UpdateMouth(DeltaSeconds);
	if (bCharacterMode)
	{
		UpdateCharacter(DeltaSeconds, Snapshot);
		return;
	}
	UpdatePose(DeltaSeconds, Snapshot);

	const bool bWindUp = Snapshot.OpponentState == EOpponentCombatState::WindUp;
	ApplyLook(HitReact, bWindUp ? Snapshot.OpponentStateProgress : 0.f);
}

FVector ANexoraOpponentBoxer::PlayerHeadLocal() const
{
	// Aim at the pawn's centre line at camera height, not at the camera itself:
	// a dodge moves the camera sideways and the punch should visibly miss.
	if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		const APawn* Pawn = PC->GetPawn();
		if (Pawn && PC->PlayerCameraManager)
		{
			const FVector PawnLoc = Pawn->GetActorLocation();
			const FVector Aim(PawnLoc.X, PawnLoc.Y, PC->PlayerCameraManager->GetCameraLocation().Z);
			return GetActorTransform().InverseTransformPosition(Aim);
		}
	}
	return FVector(110.f, 0.f, 165.f);
}

void ANexoraOpponentBoxer::UpdatePose(float DeltaSeconds, const FBoxingCombatSnapshot& S)
{
	const EOpponentCombatState State = S.OpponentState;
	const float P = S.OpponentStateProgress;
	const bool bFight = S.Phase == EBoxingSessionPhase::Fighting;

	// Boxer's bounce and sway.
	const float BounceRate = bFight ? 2.2f : 1.1f;
	FVector TargetOffset(0.f, FMath::Sin(Clock * BounceRate * 0.5f) * 4.f, FMath::Abs(FMath::Sin(Clock * BounceRate * PI * 0.5f)) * (bFight ? 2.5f : 0.8f));
	FRotator TargetLean(0.f, 0.f, 0.f);

	const FVector Aim = PlayerHeadLocal();
	const float Reach = FMath::Clamp(Aim.X - 30.f, 40.f, 120.f);

	FVector Glove[2];
	float Roll[2] = { 0.f, 0.f };
	for (int32 i = 0; i < 2; ++i)
	{
		const float Side = i == 0 ? -1.f : 1.f;
		Glove[i] = FVector(30.f, Side * 15.f, 142.f); // orthodox-ish guard at chin height
	}

	switch (State)
	{
	case EOpponentCombatState::Guarding:
		for (int32 i = 0; i < 2; ++i)
		{
			Glove[i] = FVector(24.f, (i == 0 ? -1.f : 1.f) * 7.5f, 166.f);
		}
		TargetLean.Pitch = -6.f; // tuck the chin
		break;
	case EOpponentCombatState::WindUp:
	{
		const int32 H = StrikeHand > 0.f ? 1 : 0;
		const float Pull = FMath::SmoothStep(0.f, 1.f, P);
		Glove[H] = FMath::Lerp(Glove[H], FVector(2.f, StrikeHand * 26.f, 150.f), Pull);
		Glove[1 - H] = FVector(26.f, -StrikeHand * 9.f, 162.f); // other hand covers
		TargetLean.Yaw = StrikeHand * 14.f * Pull;
		TargetLean.Pitch = 4.f * Pull;
		TargetOffset.X -= 6.f * Pull;
		break;
	}
	case EOpponentCombatState::Striking:
	{
		const int32 H = StrikeHand > 0.f ? 1 : 0;
		const float Thrust = FMath::Sin(FMath::Min(P, 1.f) * PI * 0.5f);
		Glove[H] = FMath::Lerp(FVector(10.f, StrikeHand * 20.f, 152.f), FVector(Reach, Aim.Y * 0.6f, Aim.Z - 6.f), Thrust);
		Glove[1 - H] = FVector(26.f, -StrikeHand * 9.f, 162.f);
		Roll[H] = StrikeHand * 80.f * Thrust; // corkscrew the fist
		TargetLean.Yaw = -StrikeHand * 16.f * Thrust;
		TargetLean.Pitch = -10.f * Thrust;
		TargetOffset.X += 26.f * Thrust; // step in
		break;
	}
	case EOpponentCombatState::Recovering:
		for (int32 i = 0; i < 2; ++i)
		{
			Glove[i] = FVector(32.f, (i == 0 ? -1.f : 1.f) * 20.f, 126.f);
		}
		TargetLean.Pitch = 3.f;
		break;
	case EOpponentCombatState::Stunned:
		for (int32 i = 0; i < 2; ++i)
		{
			Glove[i] = FVector(18.f, (i == 0 ? -1.f : 1.f) * 26.f, 108.f);
		}
		TargetLean.Roll = FMath::Sin(Clock * 3.f) * 9.f;
		TargetLean.Pitch = 8.f;
		TargetOffset.Y += FMath::Sin(Clock * 1.7f) * 8.f;
		break;
	default:
		break;
	}

	if (!bFight)
	{
		// Between rounds: relaxed hands.
		for (int32 i = 0; i < 2; ++i)
		{
			Glove[i] = FVector(20.f, (i == 0 ? -1.f : 1.f) * 24.f, 112.f);
		}
	}

	// Reactions on top of the state pose.
	TargetLean.Pitch += HitReact * 16.f;
	TargetLean.Roll += HitReact * HitSide * 10.f;
	TargetOffset.X -= HitReact * 10.f + BlockReact * 5.f;
	for (int32 i = 0; i < 2; ++i)
	{
		Glove[i].X -= BlockReact * 8.f;
	}

	// Smooth everything except the strike itself, which must read as fast.
	const float Speed = State == EOpponentCombatState::Striking ? 60.f : 12.f;
	if (DeltaSeconds <= 0.f)
	{
		BodyOffset = TargetOffset;
		BodyLean = TargetLean;
		GloveCurrent[0] = Glove[0];
		GloveCurrent[1] = Glove[1];
	}
	else
	{
		BodyOffset = FMath::VInterpTo(BodyOffset, TargetOffset, DeltaSeconds, 10.f);
		BodyLean = FMath::RInterpTo(BodyLean, TargetLean, DeltaSeconds, 10.f);
		for (int32 i = 0; i < 2; ++i)
		{
			GloveCurrent[i] = FMath::VInterpTo(GloveCurrent[i], Glove[i] + BodyOffset, DeltaSeconds, Speed);
		}
	}

	BodyPivot->SetRelativeLocationAndRotation(FVector(0, 0, PelvisZ) + BodyOffset, BodyLean);
	HeadPivot->SetRelativeRotation(FRotator(HitReact * 12.f, HitReact * HitSide * 18.f, 0.f));

	// Legs: hips follow the body, feet stay planted.
	const FTransform BodyToActor = BodyPivot->GetRelativeTransform();
	for (int32 i = 0; i < 2; ++i)
	{
		const float Side = i == 0 ? -1.f : 1.f;
		const FVector Hip = BodyToActor.TransformPosition(FVector(0.f, Side * 11.f, -10.f));
		const FVector Ankle(i == 0 ? 10.f : -12.f, Side * 17.f, 10.f); // staggered stance
		FVector AnkleTarget = Ankle;
		const FVector Knee = SolveTwoBoneJoint(Hip, AnkleTarget, 45.f, 44.f, FVector(1.f, Side * 0.2f, 0.f));
		PlaceRod(Thighs[i], Hip, Knee, 17.f);
		PlaceRod(Shins[i], Knee, AnkleTarget, 12.f);
		PlaceBox(Shoes[i], FVector(Ankle.X + 5.f, Ankle.Y, 5.f), FVector(28.f, 11.f, 10.f));
		PlaceArm(i, BodyToActor, GloveCurrent[i], Roll[i]);
	}
}

void ANexoraOpponentBoxer::PlaceArm(int32 Side, const FTransform& BodyToActor, const FVector& GloveTarget, float FistRoll)
{
	const float Mirror = Side == 0 ? -1.f : 1.f;
	const FVector Shoulder = BodyToActor.TransformPosition(FVector(ShoulderInBody.X, ShoulderInBody.Y * Mirror, ShoulderInBody.Z));
	FVector Wrist = GloveTarget - FVector(9.f, 0.f, 0.f); // glove centre sits ahead of the wrist
	const FVector Elbow = SolveTwoBoneJoint(Shoulder, Wrist, UpperArm, Forearm, FVector(-0.2f, Mirror * 0.6f, -1.f));
	PlaceRod(UpperArms[Side], Shoulder, Elbow, 11.f);
	PlaceRod(Forearms[Side], Elbow, Wrist, 9.f);
	const FVector Dir = (Wrist - Elbow).GetSafeNormal();
	const FRotator GloveRot = FRotationMatrix::MakeFromX(Dir).Rotator() + FRotator(0.f, 0.f, FistRoll);
	Gloves[Side]->SetRelativeTransform(FTransform(GloveRot, Wrist + Dir * 9.f, FVector(0.27f, 0.17f, 0.19f)));
	PlaceRod(Cuffs[Side], Wrist - Dir * 4.f, Wrist + Dir * 1.f, 10.5f);
}

void ANexoraOpponentBoxer::ApplyLook(float HitFlash, float WindUpGlow)
{
	// Only touch materials when the visible values change.
	if (FMath::IsNearlyEqual(HitFlash, LastFlash, 0.02f) && FMath::IsNearlyEqual(WindUpGlow, LastGlow, 0.02f))
	{
		return;
	}
	LastFlash = HitFlash;
	LastGlow = WindUpGlow;

	const FLinearColor Skin = FMath::Lerp(SkinColor, FLinearColor(0.6f, 0.08f, 0.05f), HitFlash * 0.5f);
	for (UStaticMeshComponent* Part : { Torso.Get(), Chest.Get(), Neck.Get(), Head.Get() })
	{
		ApplySurface(Part, Skin, 0.55f);
	}
	for (int32 i = 0; i < 2; ++i)
	{
		ApplySurface(UpperArms[i], Skin, 0.55f);
		ApplySurface(Forearms[i], Skin, 0.55f);
		ApplySurface(Thighs[i], Skin, 0.55f);
		ApplySurface(Shins[i], Skin, 0.55f);
		ApplySurface(Shoes[i], FLinearColor(0.02f, 0.02f, 0.02f), 0.5f);
		ApplySurface(Cuffs[i], FLinearColor(0.8f, 0.8f, 0.8f), 0.6f);
		ApplySurface(Eyes[i], FLinearColor(0.01f, 0.01f, 0.01f), 0.2f);
		// The attacking glove glows warm while winding up: a readable telegraph.
		const bool bAttackingHand = (i == 1) == (StrikeHand > 0.f);
		const FLinearColor Glow = bAttackingHand ? TelegraphColor * (TelegraphNits * WindUpGlow) : FLinearColor::Black;
		ApplySurface(Gloves[i], GloveColor, 0.3f, 0.f, Glow);
	}
	ApplySurface(Shorts, ShortsColor, 0.6f);
	ApplySurface(Waistband, FLinearColor(0.75f, 0.75f, 0.75f), 0.5f);
	ApplySurface(Hair, FLinearColor(0.015f, 0.01f, 0.008f), 0.8f);
}

// ---------------------------------------------------------------- speech

void ANexoraOpponentBoxer::PlaySpeech(USoundBase* Sound, const TArray<uint8>& Envelope, int32 EnvelopeFps, float Seconds)
{
	StopSpeech();
	SpeechEnvelope = Envelope;
	SpeechFps = FMath::Max(1, EnvelopeFps);
	SpeechSeconds = Seconds;
	SpeechStart = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0;
	if (Sound)
	{
		Voice->SetSound(Sound);
		Voice->Play();
	}
}

void ANexoraOpponentBoxer::StopSpeech()
{
	if (Voice && Voice->IsPlaying())
	{
		Voice->Stop();
	}
	SpeechStart = -1.0;
}

void ANexoraOpponentBoxer::ExtendSpeech(const TArray<uint8>& MoreEnvelope, float MoreSeconds)
{
	if (SpeechStart < 0.0)
	{
		return;
	}
	// The envelope is indexed by time: pad it to the current end before appending.
	const int32 EndFrame = FMath::CeilToInt(SpeechSeconds * SpeechFps);
	if (SpeechEnvelope.Num() < EndFrame)
	{
		SpeechEnvelope.AddZeroed(EndFrame - SpeechEnvelope.Num());
	}
	SpeechEnvelope.Append(MoreEnvelope);
	SpeechSeconds += MoreSeconds;
}

bool ANexoraOpponentBoxer::HasMouthShape() const
{
	return bCharacterMode && Body && Body->GetSkeletalMeshAsset() && Body->GetSkeletalMeshAsset()->FindMorphTarget(TEXT("MouthOpen"));
}

bool ANexoraOpponentBoxer::IsSpeaking() const
{
	return SpeechStart >= 0.0 && GetWorld() && GetWorld()->GetRealTimeSeconds() - SpeechStart < SpeechSeconds;
}

void ANexoraOpponentBoxer::UpdateMouth(float DeltaSeconds)
{
	float Target = 0.f;
	if (SpeechStart >= 0.0 && GetWorld())
	{
		const double T = GetWorld()->GetRealTimeSeconds() - SpeechStart;
		if (T >= SpeechSeconds)
		{
			SpeechStart = -1.0;
			// A procedural (synthesized) wave keeps its component alive: stop it at the end of the line.
			if (Voice && Voice->IsPlaying())
			{
				Voice->Stop();
			}
		}
		else if (SpeechEnvelope.Num() > 0)
		{
			const int32 Frame = FMath::Clamp(FMath::FloorToInt(T * SpeechFps), 0, SpeechEnvelope.Num() - 1);
			Target = SpeechEnvelope[Frame] / 255.f;
		}
	}
	// Quick to open, a little slower to close: reads as speech rather than flapping.
	const float Rate = Target > MouthOpen ? 30.f : 14.f;
	MouthOpen = FMath::FInterpTo(MouthOpen, Target, DeltaSeconds, Rate);
	// Keep the morph target active every frame, also at zero: switching it in and out of the
	// active list trips an engine check in the double-buffered GPU morph buffers.
	bHasMouthMorph = HasMouthShape();
	if (bHasMouthMorph)
	{
		Body->SetMorphTarget(TEXT("MouthOpen"), MouthOpen * 0.85f, /*bRemoveZeroWeight*/ false);
	}
}
