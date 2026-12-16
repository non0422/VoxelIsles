#pragma once

#include "CoreMinimal.h"
#include "WDForestTypes.generated.h"

UENUM(BlueprintType)
enum class EWDForestComposition : uint8
{
    Palm = 0,
    Broadleaf = 1,
    Conifer = 2,
    Mixed = 3
};

UENUM(BlueprintType)
enum class EWDForestArtMode : uint8
{
    Add = 0,
    Reduce = 1,
    Replace = 2,
    Exclude = 3
};

USTRUCT(BlueprintType)
struct FWDTreeProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Species;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FSoftObjectPath Mesh;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 1.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ScaleMin = 1.2f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ScaleMax = 1.8f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinCoastCells = 0.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxCoastCells = 10000.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinHeightCm = 80.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxHeightCm = 4500.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxSlopeRatio = 0.45f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float TrunkRadiusCm = 35.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CanopyRadiusCm = 400.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float PivotOffsetCm = 0.0f;
};

USTRUCT(BlueprintType)
struct FWDForestComposition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) EWDForestComposition Composition = EWDForestComposition::Broadleaf;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 1.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> MainSpecies;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> SupportSpecies;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float BaseDensity = 0.055f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinSpacingCm = 250.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ClusterSizeMultiplier = 1.0f;
};
