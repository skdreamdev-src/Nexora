// Copyright Nexora project. Helpers for blockout geometry built from engine basic shapes.
#pragma once

#include "CoreMinimal.h"

class AActor;
class UMaterialInterface;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

namespace NexoraShapes
{
	enum class EShape : uint8
	{
		Cube,     // 100 cm cube, pivot at centre
		Cylinder, // 100 cm diameter, 100 cm tall along Z, pivot at centre
		Sphere    // 100 cm diameter, pivot at centre
	};

	/** Project surface material (BaseColor/Roughness/Metallic/Emissive parameters). */
	inline const TCHAR* SurfaceMaterialPath = TEXT("/Game/Nexora/Materials/M_NexoraSurface.M_NexoraSurface");

	/** Creates a static mesh default subobject. Call only from an actor constructor. */
	NEXORABOXING_API UStaticMeshComponent* CreatePart(AActor* Owner, USceneComponent* Parent, FName Name, EShape Shape, bool bCastShadow = true);

	/** Places a part by centre and size in centimetres, relative to its parent. */
	NEXORABOXING_API void PlaceBox(UStaticMeshComponent* Part, const FVector& Center, const FVector& SizeCm, const FRotator& Rotation = FRotator::ZeroRotator);

	/** Places a cylinder part as a rod from A to B (parent space) with the given diameter. */
	NEXORABOXING_API void PlaceRod(UStaticMeshComponent* Part, const FVector& A, const FVector& B, float DiameterCm);

	/**
	 * Gives the part its own dynamic material with these values. Uses the project surface
	 * material when it exists, otherwise the engine basic-shape material (colour only).
	 * Safe to call repeatedly: an existing dynamic instance is reused.
	 */
	NEXORABOXING_API void ApplySurface(UStaticMeshComponent* Part, const FLinearColor& BaseColor, float Roughness = 0.6f,
		float Metallic = 0.f, const FLinearColor& Emissive = FLinearColor::Black);

	/** Two-bone IK in a plane: returns the elbow/knee position for root S, target T and pole direction. */
	NEXORABOXING_API FVector SolveTwoBoneJoint(const FVector& S, FVector& InOutT, float UpperLength, float LowerLength, const FVector& PoleDirection);
}
