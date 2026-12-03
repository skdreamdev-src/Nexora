// Copyright Nexora project. The player's first-person arms, shared by every game.
#pragma once

#include "CoreMinimal.h"
#include "NexoraPlayerArms.generated.h"

class UStaticMeshComponent;
class USceneComponent;
struct FNexoraArmPose;
struct FNexoraPlayerPose;

/**
 * Two arms with gloves in front of the first-person camera.
 *
 * With a webcam they follow the player's own arms continuously (Pose Stream); without one, or for
 * an arm the camera cannot see, they rest, guard and punch by animation, as with keyboard or
 * gamepad. The two blend, so a key press still throws a punch while the camera is on.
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

private:
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Gloves;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Thumbs;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Cuffs;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Forearms;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Elbows;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Uppers;

	void LogPose(const FNexoraPlayerPose& Pose);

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
