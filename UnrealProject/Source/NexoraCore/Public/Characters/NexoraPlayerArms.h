// Copyright Nexora project. The player's first-person arms, shared by every game.
#pragma once

#include "CoreMinimal.h"
#include "NexoraPlayerArms.generated.h"

class UPoseableMeshComponent;
class USkeletalMesh;
class UStaticMeshComponent;
class USceneComponent;
struct FNexoraArmPose;
struct FNexoraPlayerPose;

/** One arm of the arm model: joints and bone frames (X along the bone, Z the thumb side). */
struct FNexoraArmChain
{
	FVector Shoulder, Elbow, Wrist, Glove;
	FQuat Upper, Fore, Hand;
};

/**
 * Two arms with gloves in front of the first-person camera.
 *
 * With a webcam they follow the player's own arms continuously (Pose Stream); without one, or for
 * an arm the camera cannot see, they rest, guard and punch by animation, as with keyboard or
 * gamepad. The two blend, so a key press still throws a punch while the camera is on.
 *
 * Drawn with the arm model SK_PlayerArms (BlenderAssets/Characters/PlayerArms: real forearms and
 * gloves, one skin over shoulder, elbow and wrist). Its rest pose is both arms straight ahead,
 * thumbs up, so each bone is turned from there to the arm being drawn. If the model cannot be
 * loaded (or with -NexoraShapeArms) the arms are drawn from basic shapes as before.
 *
 * Poses are in camera space: X ahead, Y right, Z up, centimetres.
 */
USTRUCT()
struct NEXORACORE_API FNexoraPlayerArms
{
	GENERATED_BODY()

	/** Actor constructor only. */
	void Create(AActor* Owner, USceneComponent* Camera);
	/** BeginPlay: materials. */
	void Dress(const FLinearColor& Glove);

	void Punch(int32 Hand);
	/** A weak half-punch (too tired). */
	void WeakPunch(int32 Hand);
	/** Pose may be null: no (fresh) camera data. */
	void Tick(float DeltaSeconds, bool bGuard, float BlockShake, const FNexoraPlayerPose* Pose);

	/** 0..1 how far each arm follows the camera right now. */
	float GetLive(int32 Hand) const { return Live[Hand]; }
	FVector GetGlove(int32 Hand) const { return Glove[Hand]; }

	/** The glove (and elbow) for an arm the camera sees. Pure, for tests. */
	static FVector MapArm(const FNexoraArmPose& Arm, int32 Hand, FVector& OutElbow);
	/** Keeps a point inside the view, sliding along its edge instead of disappearing. */
	static FVector KeepInView(const FVector& P, int32 Hand);
	static FVector Shoulder(int32 Hand);

	/**
	 * The model's arm for a glove at GloveAt pointing along Ahead, the elbow bent towards Pole:
	 * fixed bone lengths (two-bone IK), the inside of the elbow and the thumb in the plane of the
	 * bend, the fist turning over (thumb in) as the arm straightens. Pure, for tests.
	 */
	static FNexoraArmChain SolveChain(const FVector& ShoulderAt, const FVector& GloveAt, const FVector& Pole, const FVector& Ahead,
		float UpperLen, float ForeLen, float GloveOffset, int32 Hand);
	/** The arm model is drawn (not the basic shapes). */
	bool HasModel() const { return bModel; }
	/** Where the model's glove is drawn (short of GetGlove only when the arm cannot reach). */
	FVector GetDrawnGlove(int32 Hand) const { return DrawnGlove[Hand]; }
	/** The model's bone lengths and wrist-to-glove distance, cm (0 without the model). */
	FVector GetModelLengths(int32 Hand) const { return FVector(UpperLen[Hand], ForeLen[Hand], GloveOffset[Hand]); }

	static constexpr const TCHAR* ModelPath = TEXT("/Game/Nexora/Characters/PlayerArms/SK_PlayerArms.SK_PlayerArms");

private:
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Gloves;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Thumbs;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Cuffs;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Forearms;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Elbows;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Uppers;
	UPROPERTY() TObjectPtr<UPoseableMeshComponent> Model;

	void LogPose(const FNexoraPlayerPose& Pose);
	bool UseModel(USkeletalMesh* Mesh);
	void PoseModel(int32 Hand, const FNexoraArmChain& Chain);

	bool bModel = false;
	FName BoneNames[2][3];
	FTransform RefPose[2][3]; // component space, rest pose
	FQuat RefFrame = FQuat::Identity; // the rest pose's (ahead, thumb up) frame
	float UpperLen[2] = { 0.f, 0.f };
	float ForeLen[2] = { 0.f, 0.f };
	float GloveOffset[2] = { 0.f, 0.f };
	FVector DrawnGlove[2] = { FVector::ZeroVector, FVector::ZeroVector };

	float Clock = 0.f;
	float GuardBlend = 0.f;
	float PunchAge[2] = { 10.f, 10.f };
	float WeakAge[2] = { 10.f, 10.f };
	float Live[2] = { 0.f, 0.f };
	FVector Glove[2] = { FVector(46.f, -22.f, -30.f), FVector(46.f, 22.f, -30.f) };
	FVector LiveGlove[2] = { FVector(46.f, -22.f, -30.f), FVector(46.f, 22.f, -30.f) };
	FVector LiveElbow[2] = { FVector(14.f, -30.f, -52.f), FVector(14.f, 30.f, -52.f) };
	FVector LastTarget[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector Velocity[2] = { FVector::ZeroVector, FVector::ZeroVector };
	int64 LastSeq = -1;
	double LastPoseAt = 0.0;
	FString PendingLog;
	double LogFlushed = 0.0;
};
