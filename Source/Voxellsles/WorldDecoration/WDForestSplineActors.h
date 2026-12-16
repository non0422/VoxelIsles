#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WDForestTypes.h"
#include "WDForestSplineActors.generated.h"

class USplineComponent;

UCLASS(Blueprintable)
class VOXELLSLES_API AWDForestMainSpline : public AActor
{
    GENERATED_BODY()
public:
    AWDForestMainSpline();
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forest")
    TObjectPtr<USplineComponent> Spline;
};

UCLASS(Blueprintable)
class VOXELLSLES_API AWDForestArtRegion : public AActor
{
    GENERATED_BODY()
public:
    AWDForestArtRegion();
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Forest")
    TObjectPtr<USplineComponent> Spline;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    EWDForestArtMode Mode = EWDForestArtMode::Add;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    float DensityMultiplier = 1.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    float ClusterSizeMultiplier = 1.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    float TreeScaleMultiplier = 1.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    float EdgeFalloffCm = 800.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    int32 Priority = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    int32 RegionId = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    bool bOverrideComposition = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest")
    TArray<float> CompositionWeights;
};
