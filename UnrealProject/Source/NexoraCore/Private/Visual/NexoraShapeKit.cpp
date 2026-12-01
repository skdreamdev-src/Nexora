// Copyright Nexora project.
#include "Visual/NexoraShapeKit.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace NexoraShapes
{
	namespace
	{
		struct FMeshes
		{
			ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Cube;
			ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Cylinder;
			ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Sphere;
			FMeshes()
				: Cube(TEXT("/Engine/BasicShapes/Cube.Cube"))
				, Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"))
				, Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"))
			{
			}
		};

		UMaterialInterface* ResolveParentMaterial(bool& bOutIsSurface)
		{
			static TWeakObjectPtr<UMaterialInterface> Surface;
			static TWeakObjectPtr<UMaterialInterface> Fallback;
			static double LastSurfaceAttempt = -1000.0;
			// The material may be created later in the same editor session (level
			// generation script), so a miss is retried, but at most once per second.
			const double NowSeconds = FPlatformTime::Seconds();
			if (!Surface.IsValid() && NowSeconds - LastSurfaceAttempt > 1.0)
			{
				LastSurfaceAttempt = NowSeconds;
				Surface = LoadObject<UMaterialInterface>(nullptr, SurfaceMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			}
			if (Surface.IsValid())
			{
				bOutIsSurface = true;
				return Surface.Get();
			}
			if (!Fallback.IsValid())
			{
				Fallback = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
			}
			bOutIsSurface = false;
			return Fallback.Get();
		}
	}

	UStaticMeshComponent* CreatePart(AActor* Owner, USceneComponent* Parent, FName Name, EShape Shape, bool bCastShadow)
	{
		static FMeshes Meshes;
		UStaticMeshComponent* Part = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		UStaticMesh* Mesh = Shape == EShape::Cube ? Meshes.Cube.Get() : Shape == EShape::Cylinder ? Meshes.Cylinder.Get() : Meshes.Sphere.Get();
		Part->SetStaticMesh(Mesh);
		Part->SetupAttachment(Parent);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCastShadow(bCastShadow);
		Part->CanCharacterStepUpOn = ECB_No;
		return Part;
	}

	void PlaceBox(UStaticMeshComponent* Part, const FVector& Center, const FVector& SizeCm, const FRotator& Rotation)
	{
		Part->SetRelativeTransform(FTransform(Rotation, Center, SizeCm / 100.0));
	}

	void PlaceRod(UStaticMeshComponent* Part, const FVector& A, const FVector& B, float DiameterCm)
	{
		const FVector Axis = B - A;
		const double Length = Axis.Size();
		const FRotator Rotation = Length > UE_KINDA_SMALL_NUMBER ? FRotationMatrix::MakeFromZ(Axis / Length).Rotator() : FRotator::ZeroRotator;
		Part->SetRelativeTransform(FTransform(Rotation, (A + B) * 0.5, FVector(DiameterCm, DiameterCm, FMath::Max(Length, 0.1)) / 100.0));
	}

	void ApplySurface(UStaticMeshComponent* Part, const FLinearColor& BaseColor, float Roughness, float Metallic, const FLinearColor& Emissive)
	{
		if (!Part)
		{
			return;
		}
		bool bSurface = false;
		UMaterialInterface* Parent = ResolveParentMaterial(bSurface);
		if (!Parent)
		{
			return;
		}
		UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0));
		if (!MID || MID->Parent != Parent)
		{
			MID = UMaterialInstanceDynamic::Create(Parent, Part);
			MID->SetFlags(RF_Transient);
			Part->SetMaterial(0, MID);
		}
		if (bSurface)
		{
			MID->SetVectorParameterValue(TEXT("BaseColor"), BaseColor);
			MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
			MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
			MID->SetVectorParameterValue(TEXT("Emissive"), Emissive);
		}
		else
		{
			MID->SetVectorParameterValue(TEXT("Color"), BaseColor + Emissive);
		}
	}

	FVector SolveTwoBoneJoint(const FVector& S, FVector& InOutT, float UpperLength, float LowerLength, const FVector& PoleDirection)
	{
		const float Reach = UpperLength + LowerLength - 0.5f;
		FVector ToTarget = InOutT - S;
		double Dist = ToTarget.Size();
		if (Dist < UE_KINDA_SMALL_NUMBER)
		{
			ToTarget = FVector::ForwardVector;
			Dist = 1.0;
		}
		const FVector Dir = ToTarget / Dist;
		const double MinDist = FMath::Abs(UpperLength - LowerLength) + 1.0;
		Dist = FMath::Clamp(Dist, MinDist, static_cast<double>(Reach));
		InOutT = S + Dir * Dist;

		const double A = UpperLength;
		const double B = LowerLength;
		const double X = (A * A - B * B + Dist * Dist) / (2.0 * Dist);
		const double H = FMath::Sqrt(FMath::Max(A * A - X * X, 0.0));
		FVector Pole = PoleDirection - Dir * FVector::DotProduct(PoleDirection, Dir);
		if (!Pole.Normalize())
		{
			Pole = FVector::DownVector;
		}
		return S + Dir * X + Pole * H;
	}
}
