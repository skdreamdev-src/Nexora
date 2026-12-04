// Copyright Nexora project.
#include "Characters/NexoraPlayerArms.h"

#include "AnimationRuntime.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Tracking/PlayerPose.h"
#include "NexoraLog.h"
#include "Visual/NexoraShapeKit.h"

using namespace NexoraShapes;

namespace
{
	// Animated poses (no camera).
	const FVector ArmRest(46.f, 22.f, -30.f);
	const FVector ArmGuard(50.f, 14.f, -19.f); // low enough to keep the opponent in view
	const FVector ArmPunch(82.f, 5.f, -9.f);
	constexpr float PunchOutSeconds = 0.07f;
	constexpr float PunchBackSeconds = 0.16f;

	// The virtual arms: shoulders a little ahead of the eyes, so a guard does not cover the view.
	const FVector ArmShoulder(22.f, 18.f, -33.f);
	constexpr float UpperCm = 31.f;
	constexpr float ForeCm = 27.f;
	constexpr float WristToGloveCm = 11.f;
	// The visible cone (85 degrees wide, 16:9), minus the size of a glove.
	constexpr float MaxYaw = 36.f, MaxUp = 22.f, MaxDown = 25.f;
	// Hands held close to the face are drawn this far out and apart, so the opponent stays visible.
	constexpr float NearestCm = 50.f, SpreadCm = 8.f;

	/** Straight until 70 % of the limit, then easing towards it. */
	float SoftLimit(float A, float Limit)
	{
		const float Knee = 0.7f * Limit;
		const float M = FMath::Abs(A);
		return M <= Knee ? A : FMath::Sign(A) * (Knee + (Limit - Knee) * FMath::Tanh((M - Knee) / (Limit - Knee)));
	}
}

FVector FNexoraPlayerArms::Shoulder(int32 Hand)
{
	return FVector(ArmShoulder.X, (Hand == 0 ? -1.f : 1.f) * ArmShoulder.Y, ArmShoulder.Z);
}

FVector FNexoraPlayerArms::KeepInView(const FVector& P, int32 Hand)
{
	// A hand beside or behind the head still has a direction: show it at the edge of the view.
	const FVector Q(FMath::Max(P.X, 12.0), P.Y, P.Z);
	const double Dist = FMath::Clamp(Q.Size(), static_cast<double>(NearestCm), 92.0);
	const float Yaw = SoftLimit(FMath::RadiansToDegrees(FMath::Atan2(Q.Y, Q.X)), MaxYaw);
	const float RawPitch = FMath::RadiansToDegrees(FMath::Atan2(Q.Z, FMath::Sqrt(Q.X * Q.X + Q.Y * Q.Y)));
	const float Pitch = SoftLimit(RawPitch, RawPitch >= 0.f ? MaxUp : MaxDown);
	FVector Out = FRotator(Pitch, Yaw, 0.f).Vector() * Dist;
	Out.Y += (Hand == 0 ? -1.f : 1.f) * SpreadCm * (1.f - FMath::SmoothStep(52.f, 74.f, static_cast<float>(Out.X)));
	return Out;
}

FVector FNexoraPlayerArms::MapArm(const FNexoraArmPose& Arm, int32 Hand, FVector& OutElbow)
{
	const FVector S = Shoulder(Hand);
	OutElbow = S + Arm.Upper * UpperCm;
	const FVector Target = OutElbow + Arm.Fore * (ForeCm + WristToGloveCm);
	return KeepInView(Target, Hand);
}

FNexoraArmChain FNexoraPlayerArms::SolveChain(const FVector& ShoulderAt, const FVector& GloveAt, const FVector& Pole,
	const FVector& Ahead, float Lu, float Lf, float GloveOff, int32 Hand)
{
	const auto Perp = [](const FVector& V, const FVector& Axis) { return V - Axis * FVector::DotProduct(V, Axis); };
	FNexoraArmChain C;
	const FVector H = Ahead.GetSafeNormal(UE_KINDA_SMALL_NUMBER, FVector::ForwardVector);
	FVector W = GloveAt - H * GloveOff;
	const FVector E = SolveTwoBoneJoint(ShoulderAt, W, Lu, Lf, Pole - ShoulderAt); // W may be pulled in
	const FVector U = (E - ShoulderAt).GetSafeNormal(UE_KINDA_SMALL_NUMBER, FVector::ForwardVector);
	const FVector F = (W - E).GetSafeNormal(UE_KINDA_SMALL_NUMBER, H);
	// The inside of the elbow faces where the forearm goes; for a straight arm, away from the pole.
	FVector Bend = Perp(W - E, U) - Perp(Pole - ShoulderAt, U) * 0.25f;
	if (Bend.SizeSquared() < 1e-4)
	{
		Bend = Perp(FVector::UpVector, U);
	}
	C.Upper = FRotationMatrix::MakeFromXZ(U, Bend).ToQuat();
	// The forearm turns from the upper arm about the elbow's hinge, the hand from the forearm.
	const FQuat Fore = FQuat::FindBetweenNormals(U, F) * C.Upper;
	const FQuat HandFrame = FQuat::FindBetweenNormals(F, H) * Fore;
	// The fist turns over (thumb in, palm down) as the arm straightens, as in a straight punch.
	const float Straight = FMath::SmoothStep(0.72f, 0.97f, static_cast<float>(FVector::Dist(W, ShoulderAt)) / (Lu + Lf));
	const float Turn = (Hand == 0 ? -1.f : 1.f) * FMath::DegreesToRadians(75.f) * Straight;
	C.Fore = FQuat(F, Turn * 0.5f) * Fore;
	C.Hand = FQuat(H, Turn) * HandFrame;
	C.Shoulder = ShoulderAt;
	C.Elbow = E;
	C.Wrist = W;
	C.Glove = W + H * GloveOff;
	return C;
}

void FNexoraPlayerArms::Create(AActor* Owner, USceneComponent* Camera)
{
	Model = Owner->CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("ArmsModel"));
	Model->SetupAttachment(Camera);
	Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Model->SetCastShadow(false);
	Model->SetGenerateOverlapEvents(false);
	Model->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	// The mesh's own bounds are its rest pose (arms straight ahead); the drawn arms reach further.
	Model->SetBoundsScale(8.f);
	Model->SetVisibility(false);
	for (int32 I = 0; I < 2; ++I)
	{
		const TCHAR* S = I == 0 ? TEXT("L") : TEXT("R");
		Uppers.Add(CreatePart(Owner, Camera, *FString::Printf(TEXT("UpperArm%s"), S), EShape::Cylinder, false));
		Elbows.Add(CreatePart(Owner, Camera, *FString::Printf(TEXT("Elbow%s"), S), EShape::Sphere, false));
		Forearms.Add(CreatePart(Owner, Camera, *FString::Printf(TEXT("Forearm%s"), S), EShape::Cylinder, false));
		Gloves.Add(CreatePart(Owner, Camera, *FString::Printf(TEXT("Glove%s"), S), EShape::Sphere, false));
		Cuffs.Add(CreatePart(Owner, Gloves[I], *FString::Printf(TEXT("Cuff%s"), S), EShape::Cylinder, false));
		Thumbs.Add(CreatePart(Owner, Gloves[I], *FString::Printf(TEXT("Thumb%s"), S), EShape::Sphere, false));
		Gloves[I]->SetRelativeScale3D(FVector(0.22f, 0.15f, 0.165f));
		// In the glove's (scaled) space: the cuff behind it, the thumb on its inner side.
		Cuffs[I]->SetRelativeTransform(FTransform(FRotator(90.f, 0, 0), FVector(-45.f, 0, 0), FVector(0.62f, 0.85f, 0.2f)));
		Thumbs[I]->SetRelativeTransform(FTransform(FRotator(0.f, I == 0 ? 18.f : -18.f, 0.f), FVector(6.f, I == 0 ? 42.f : -42.f, 14.f), FVector(0.52f, 0.42f, 0.4f)));
	}
}

bool FNexoraPlayerArms::UseModel(USkeletalMesh* Mesh)
{
	if (!Model || !Mesh)
	{
		UE_LOG(LogNexora, Warning, TEXT("Player arms: model %s not found; drawing basic shapes."), ModelPath);
		return false;
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	static const TCHAR* Bones[4] = { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand"), TEXT("fist") };
	FVector Ahead = FVector::ZeroVector;
	for (int32 I = 0; I < 2; ++I)
	{
		FVector P[4];
		for (int32 B = 0; B < 4; ++B)
		{
			const FName Name(*FString::Printf(TEXT("%s_%s"), Bones[B], I == 0 ? TEXT("l") : TEXT("r")));
			const int32 Index = Ref.FindBoneIndex(Name);
			if (Index == INDEX_NONE)
			{
				UE_LOG(LogNexora, Warning, TEXT("Player arms: bone %s missing in the model; drawing basic shapes."), *Name.ToString());
				return false;
			}
			const FTransform T = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Index);
			P[B] = T.GetLocation();
			if (B < 3)
			{
				BoneNames[I][B] = Name;
				RefPose[I][B] = T;
			}
		}
		UpperLen[I] = static_cast<float>(FVector::Dist(P[0], P[1]));
		ForeLen[I] = static_cast<float>(FVector::Dist(P[1], P[2]));
		GloveOffset[I] = static_cast<float>(FVector::Dist(P[2], P[3]));
		const bool bStraight = FVector::DotProduct((P[1] - P[0]).GetSafeNormal(), (P[3] - P[1]).GetSafeNormal()) > 0.995;
		if (!bStraight || UpperLen[I] < 15.f || UpperLen[I] > 45.f || ForeLen[I] < 15.f || ForeLen[I] > 45.f || GloveOffset[I] < 4.f || GloveOffset[I] > 25.f)
		{
			UE_LOG(LogNexora, Warning, TEXT("Player arms: the model's rest pose is not arms straight ahead (%.1f / %.1f / %.1f cm); drawing basic shapes."),
				UpperLen[I], ForeLen[I], GloveOffset[I]);
			return false;
		}
		Ahead += P[3] - P[0];
	}
	Ahead.Normalize();
	if (FMath::Abs(Ahead.Z) > 0.05)
	{
		UE_LOG(LogNexora, Warning, TEXT("Player arms: the model's arms do not point level ahead; drawing basic shapes."));
		return false;
	}
	RefFrame = FRotationMatrix::MakeFromXZ(Ahead, FVector::UpVector).ToQuat();
	Model->SetSkinnedAssetAndUpdate(Mesh, true);
	Model->SetVisibility(true);
	UE_LOG(LogNexora, Log, TEXT("Player arms: model %s (upper arm %.1f cm, forearm %.1f cm, wrist to glove %.1f cm)."),
		*Mesh->GetName(), UpperLen[0], ForeLen[0], GloveOffset[0]);
	return true;
}

void FNexoraPlayerArms::PoseModel(int32 Hand, const FNexoraArmChain& C)
{
	const FVector Pos[3] = { C.Shoulder, C.Elbow, C.Wrist };
	const FQuat Rot[3] = { C.Upper, C.Fore, C.Hand };
	const FQuat FromRest = RefFrame.Inverse();
	for (int32 B = 0; B < 3; ++B) // parent first: each bone is stored relative to its parent
	{
		const FTransform& R = RefPose[Hand][B];
		Model->SetBoneTransformByName(BoneNames[Hand][B], FTransform(Rot[B] * FromRest * R.GetRotation(), Pos[B], R.GetScale3D()),
			EBoneSpaces::ComponentSpace);
	}
	DrawnGlove[Hand] = C.Glove;
}

void FNexoraPlayerArms::Dress(const FLinearColor& GloveColor)
{
	static const bool bShapes = FParse::Param(FCommandLine::Get(), TEXT("NexoraShapeArms"));
	bModel = !bShapes && UseModel(LoadObject<USkeletalMesh>(nullptr, ModelPath));
	if (bModel)
	{
		for (const TCHAR* Slot : { TEXT("M_GloveLeft"), TEXT("M_GloveRight") })
		{
			const int32 Index = Model->GetMaterialIndex(FName(Slot));
			if (UMaterialInstanceDynamic* Mid = Index != INDEX_NONE ? Model->CreateDynamicMaterialInstance(Index) : nullptr)
			{
				Mid->SetVectorParameterValue(TEXT("BaseColor"), GloveColor);
			}
		}
		for (const TArray<TObjectPtr<UStaticMeshComponent>>* Parts : { &Gloves, &Thumbs, &Cuffs, &Forearms, &Elbows, &Uppers })
		{
			for (UStaticMeshComponent* Part : *Parts)
			{
				Part->SetVisibility(false);
			}
		}
		return;
	}
	if (Model)
	{
		Model->SetVisibility(false);
	}
	const FLinearColor Skin(0.42f, 0.27f, 0.19f);
	for (int32 I = 0; I < 2; ++I)
	{
		ApplySurface(Gloves[I], GloveColor, 0.28f);
		ApplySurface(Thumbs[I], GloveColor * 0.85f, 0.3f);
		ApplySurface(Cuffs[I], FLinearColor(0.85f, 0.85f, 0.85f), 0.6f);
		ApplySurface(Forearms[I], Skin, 0.55f);
		ApplySurface(Elbows[I], Skin, 0.55f);
		ApplySurface(Uppers[I], Skin, 0.55f);
	}
}

void FNexoraPlayerArms::Punch(int32 Hand)
{
	PunchAge[FMath::Clamp(Hand, 0, 1)] = 0.f;
}

void FNexoraPlayerArms::WeakPunch(int32 Hand)
{
	WeakAge[FMath::Clamp(Hand, 0, 1)] = 0.f;
}

void FNexoraPlayerArms::Tick(float Dt, bool bGuard, float BlockShake, const FNexoraPlayerPose* Pose)
{
	Clock += Dt;
	GuardBlend = FMath::FInterpTo(GuardBlend, bGuard ? 1.f : 0.f, Dt, 14.f);
	const double Now = FPlatformTime::Seconds();
	const bool bNewPose = Pose && Pose->Seq != LastSeq;
	const double PoseDt = bNewPose ? FMath::Clamp(Pose->ReceivedAt - LastPoseAt, 0.005, 0.5) : 0.0;

	for (int32 I = 0; I < 2; ++I)
	{
		const float Side = I == 0 ? -1.f : 1.f;
		PunchAge[I] += Dt;
		WeakAge[I] += Dt;

		// 1. By animation.
		const FVector Rest(ArmRest.X, Side * ArmRest.Y, ArmRest.Z + FMath::Sin(Clock * 2.2f + I) * 0.8f);
		const FVector Guard(ArmGuard.X, Side * ArmGuard.Y, ArmGuard.Z);
		float Ext = 0.f;
		if (PunchAge[I] < PunchOutSeconds)
		{
			Ext = FMath::Sin(PunchAge[I] / PunchOutSeconds * PI * 0.5f);
		}
		else if (PunchAge[I] < PunchOutSeconds + PunchBackSeconds)
		{
			Ext = 1.f - FMath::SmoothStep(0.f, 1.f, (PunchAge[I] - PunchOutSeconds) / PunchBackSeconds);
		}
		const float Weak = WeakAge[I] < 0.25f ? FMath::Sin(WeakAge[I] / 0.25f * PI) * 0.3f : 0.f;
		FVector Target = FMath::Lerp(Rest, Guard, GuardBlend);
		Target.X -= BlockShake * 7.f * GuardBlend;
		const FVector Out(ArmPunch.X, Side * ArmPunch.Y, ArmPunch.Z);

		// 2. By the camera.
		const FNexoraArmPose* Arm = Pose && Pose->Arms[I].bValid ? &Pose->Arms[I] : nullptr;
		Live[I] = FMath::FInterpConstantTo(Live[I], Arm ? 1.f : 0.f, Dt, Arm ? 8.f : 3.f);
		float LiveExtension = 0.f;
		if (Arm)
		{
			FVector Elbow;
			const FVector G = MapArm(*Arm, I, Elbow);
			if (bNewPose)
			{
				const FVector V = (G - LastTarget[I]) / PoseDt;
				Velocity[I] = LastTarget[I].IsZero() ? FVector::ZeroVector : FMath::Lerp(Velocity[I], V.GetClampedToMaxSize(420.0), 0.6);
				LastTarget[I] = G;
			}
			// Between two camera pictures keep moving as the hand was moving (a little), so the arm
			// does not step along at the camera's frame rate.
			const double Ahead = FMath::Clamp(Now - Pose->ReceivedAt, 0.0, 0.06) * 0.7;
			const FVector Want = LastTarget[I] + Velocity[I] * Ahead;
			const float Follow = 1.f - FMath::Exp(-34.f * Dt);
			LiveGlove[I] = Live[I] < 0.2f ? Want : FMath::Lerp(LiveGlove[I], Want, Follow);
			LiveElbow[I] = Live[I] < 0.2f ? Elbow : FMath::Lerp(LiveElbow[I], Elbow, Follow);
			LiveExtension = FMath::Clamp((LiveGlove[I].X - 52.f) / 24.f, 0.f, 1.f);
		}
		const float K = FMath::SmoothStep(0.f, 1.f, Live[I]);
		Target = FMath::Lerp(Target, LiveGlove[I], K);
		// A thrown punch drives the glove out fully; an arm that is already out is left alone.
		const float Drive = FMath::Max(Ext, Weak) * (1.f - K * LiveExtension);
		Target = FMath::Lerp(Target, Out, Drive);

		Glove[I] = (Ext > 0.f || K > 0.5f) ? Target : FMath::VInterpTo(Glove[I], Target, Dt, 18.f);

		// Elbow: the player's own, or below and outside for an animated arm.
		const FVector S = Shoulder(I);
		const FVector AnimElbow(Glove[I].X - 40.f, Side * (ArmRest.Y + 10.f), -50.f);
		FVector Elbow = FMath::Lerp(AnimElbow, LiveElbow[I], K * (1.f - Drive));
		FVector Forward = (Glove[I] - Elbow).GetSafeNormal(UE_KINDA_SMALL_NUMBER, FVector::ForwardVector);
		// An animated straight punch points ahead, whatever the elbow does.
		Forward = FMath::Lerp(Forward, FVector::ForwardVector, FMath::Max(1.f - K, Drive)).GetSafeNormal(UE_KINDA_SMALL_NUMBER, FVector::ForwardVector);
		if (bModel)
		{
			PoseModel(I, SolveChain(S, Glove[I], Elbow, Forward, UpperLen[I], ForeLen[I], GloveOffset[I], I));
			continue;
		}
		const float Twist = Drive * Side * -70.f; // knuckles turn over at full extension
		const FQuat Rot = FQuat::FindBetweenNormals(FVector::ForwardVector, Forward) * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Twist));
		Gloves[I]->SetRelativeTransform(FTransform(Rot, Glove[I], FVector(0.22f, 0.15f, 0.165f)));
		const FVector Wrist = Glove[I] - Forward * 11.f;
		PlaceRod(Forearms[I], Elbow, Wrist, 9.5f);
		PlaceBox(Elbows[I], Elbow, FVector(10.5f));
		PlaceRod(Uppers[I], FMath::Lerp(S - FVector(6.f, 0.f, 12.f), S, K), Elbow, 11.f);
	}
	if (bNewPose)
	{
		LastSeq = Pose->Seq;
		LastPoseAt = Pose->ReceivedAt;
	}
	if (Pose)
	{
		LogPose(*Pose);
	}
}

void FNexoraPlayerArms::LogPose(const FNexoraPlayerPose& Pose)
{
	// -NexoraPoseLog: what the camera said and where the gloves were drawn, every frame, for the
	// end-to-end test (Scripts/run_follow_test.ps1). Works in Shipping too.
	static const bool bOn = FParse::Param(FCommandLine::Get(), TEXT("NexoraPoseLog"));
	if (!bOn)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	PendingLog += FString::Printf(TEXT("%.4f,%lld,%lld,%.1f,%.3f,%.2f,%.2f,%.2f,%.2f,%.3f,%.2f,%.2f,%.2f,%.2f\n"), Now, Pose.Seq, Pose.SenderMs,
		(Now - Pose.ReceivedAt) * 1000.0, Live[0], Glove[0].X, Glove[0].Y, Glove[0].Z, Pose.CaptureLatencyMs,
		Live[1], Glove[1].X, Glove[1].Y, Glove[1].Z, Pose.Fps);
	if (Now - LogFlushed > 1.0)
	{
		LogFlushed = Now;
		const FString Path = FPaths::ProjectSavedDir() / TEXT("Smoke") / TEXT("PoseLog.csv");
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		FFileHelper::SaveStringToFile(PendingLog, *Path, FFileHelper::EEncodingOptions::ForceAnsi, &IFileManager::Get(), FILEWRITE_Append);
		PendingLog.Reset();
	}
}
