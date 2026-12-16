// WDRockSplineActors.h - Rock spline actors (WD-006)
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WDRockTypes.h"
#include "WDRockSplineActors.generated.h"

class USplineComponent;

// Closed spline restricting the whole-island rock generation.
UCLASS(Blueprintable)
class VOXELLSLES_API AWDRockMainSpline : public AActor
{
	GENERATED_BODY()

public:
	AWDRockMainSpline();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Rock")
	TObjectPtr<USplineComponent> Spline;
};

// Closed spline for local Add/Reduce/Replace/Exclude art control.
UCLASS(Blueprintable)
class VOXELLSLES_API AWDRockArtRegion : public AActor
{
	GENERATED_BODY()

public:
	AWDRockArtRegion();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Rock")
	TObjectPtr<USplineComponent> Spline;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	EWDRockArtMode Mode = EWDRockArtMode::Add;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float DensityMultiplier = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float ClusterSizeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float RockScaleMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float EdgeFalloffCm = 800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	int32 RegionId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	bool bOverrideComposition = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	TArray<float> CompositionWeights;
};
