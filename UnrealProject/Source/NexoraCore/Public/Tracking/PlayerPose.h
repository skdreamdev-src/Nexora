// Copyright Nexora project. Pose Stream v1: the player's arms and head, continuously, from the
// webcam tracker (MotionTracking/src/nexora_tracking/pose_stream.py; UDP, event port + 1).
#pragma once

#include "CoreMinimal.h"

enum class ENexoraPoseState : uint8
{
	Starting,
	NoCamera,
	NoPerson,
	Partial, // head and shoulders, no hands
	Ok,
};

/** One arm as two unit directions in the player's frame: X ahead (towards the screen), Y right, Z up. */
struct NEXORACORE_API FNexoraArmPose
{
	bool bValid = false;
	FVector Upper = FVector::DownVector; // shoulder -> elbow
	FVector Fore = FVector::DownVector;  // elbow -> wrist
	float Confidence = 0.f;
};

struct NEXORACORE_API FNexoraPlayerPose
{
	ENexoraPoseState State = ENexoraPoseState::Starting;
	FString Hint;
	FNexoraArmPose Arms[2]; // 0 left, 1 right (the player's own sides)
	/** Head and shoulders relative to the resting place, in shoulder widths (X closer, Y right, Z up). */
	FVector Head = FVector::ZeroVector;
	/** Mirrored stick figure: X, Y in 0..1 of the picture, Z visibility. Nose, then left/right shoulder, elbow, wrist, hip. */
	TArray<FVector> Figure;
	FString SessionId;
	int64 Seq = -1;
	int64 SenderMs = 0;
	int32 Camera = -1;
	float Fps = 0.f;
	float CaptureLatencyMs = 0.f;
	/** FPlatformTime::Seconds when it arrived. */
	double ReceivedAt = 0.0;

	bool HasPerson() const { return State == ENexoraPoseState::Ok || State == ENexoraPoseState::Partial; }
	/** Swaps left and right (a camera driver that delivers a mirrored picture). */
	void SwapSides();
};

namespace NexoraHead
{
	/** How far the first-person camera moves for a head offset (shoulder widths -> cm). */
	inline FVector ToCamera(const FVector& Head)
	{
		return FVector(FMath::Clamp(Head.X * 30.0, -14.0, 18.0), FMath::Clamp(Head.Y * 30.0, -42.0, 42.0), FMath::Clamp(Head.Z * 28.0, -32.0, 12.0));
	}
}

namespace NexoraPose
{
	constexpr int32 FigurePoints = 9;
	/** Validates one datagram (never trusts it: ranges, finite numbers, unit directions). */
	NEXORACORE_API bool Parse(TConstArrayView<uint8> Payload, FNexoraPlayerPose& Out, FString& OutError);
	/** What to tell the player, in plain words (empty: nothing wrong). */
	NEXORACORE_API FString HintText(const FNexoraPlayerPose& Pose);
}
