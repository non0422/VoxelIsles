// WDRockTypes.h - Rock system shared types (WD-006)
#pragma once

#include "CoreMinimal.h"
#include "WDRockTypes.generated.h"

// Art-region edit modes for local rock control (mirrors forest, independent domain).
UENUM(BlueprintType)
enum class EWDRockArtMode : uint8
{
	Add = 0,
	Reduce = 1,
	Replace = 2,
	Exclude = 3,
};

// Rock size/behavior class (drives collision + layer selection).
UENUM(BlueprintType)
enum class EWDRockClass : uint8
{
	Pebble = 0,
	Small = 1,
	Medium = 2,
	Large = 3,
	Giant = 4,
};

// A single rock mesh profile. RadiusCm is the footprint radius used for
// occupancy/spacing (there is no trunk/canopy separation for rocks).
USTRUCT(BlueprintType)
struct FWDRockProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	FSoftObjectPath Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	EWDRockClass Class = EWDRockClass::Small;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float Weight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float ScaleMin = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float ScaleMax = 1.4f;

	// Footprint radius in cm at unit scale.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float RadiusCm = 60.0f;

	// Positive sinks the rock into the terrain (embedding).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float PivotOffsetCm = 0.0f;

	// Environment acceptance (mirrors tree profiles).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	int32 MinCoastCells = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	int32 MaxCoastCells = 10000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float MinHeightCm = 80.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float MaxHeightCm = 4500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float MaxSlopeRatio = 0.55f;

	// Build a collision capsule for this rock (large rocks only by default).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	bool bCollision = false;

	// Vertical extent (Z) in cm at unit scale, for bounds + collision sizing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float RockHeightCm = 0.0f;
};

// A rock cluster "composition": which large anchor rocks form a cluster and
// which smaller rocks fill around them.
USTRUCT(BlueprintType)
struct FWDRockComposition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float Weight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	TArray<FString> MainRocks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	TArray<FString> CompanionRocks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float BaseDensity = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float MinSpacingCm = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock")
	float ClusterSizeMultiplier = 1.0f;
};
