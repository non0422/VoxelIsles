// Copyright Voxellsles. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "PCGVolume.h"
#include "Common/WDInfluence.h"
#include "WDRockInfluence.h"
#include "WDRockTypes.h"
#include "WDRockGeneratorActor.generated.h"

class AWDForestGenerator;
class AIslandOceanActor;
class FIslandTerrainDataProvider;
class UCapsuleComponent;

UENUM(BlueprintType)
enum class EWDRockGenerationMode : uint8
{
	Auto UMETA(DisplayName = "Auto"),
	WholeIsland UMETA(DisplayName = "Whole Island"),
	MainSpline UMETA(DisplayName = "Main Spline"),
};

/**
 * Rock generator controller. Mirrors AWDForestGenerator: a PCG volume that owns a
 * PCG_Rock graph, exposes art parameters, and publishes a queryable rock index.
 */
UCLASS(Blueprintable)
class VOXELLSLES_API AWDRockGenerator : public APCGVolume
{
	GENERATED_BODY()

public:
	AWDRockGenerator(const FObjectInitializer& ObjectInitializer);

	struct FRockRecord
	{
		int32 Cluster = -1;
		int32 Composition = 0;
		float Radius = 60.0f;
		float Pivot = 0.0f;
	};

	static FIntPoint RootKey(const FVector& P)
	{
		return FIntPoint(FMath::RoundToInt(P.X), FMath::RoundToInt(P.Y));
	}

	mutable TMap<FIntPoint, FRockRecord> RootRecords;
	mutable TArray<FWDRockRegion> PendingRegions;

	/** Query the published rock index (single point). */
	bool QueryRock(FVector2D XY, float RadiusCm, int32 MinPriority, FWDRockQuery& Result) const;

	/** Query the published rock index (batch). */
	bool QueryRockBatch(TConstArrayView<FVector2D> Points, float RadiusCm, int32 MinPriority, TArray<FWDRockQuery>& Results) const;

	/** Resolve the forest generator used for tree avoidance. */
	AWDForestGenerator* ResolveForestGenerator() const;

	// ---- Art / generation parameters ----
	UPROPERTY(VisibleInstanceOnly, Transient, Category = "Rock|General")
	FString RockStatus;

	UFUNCTION(BlueprintPure, Category = "Rock|General")
	bool IsRockSourceReady() const;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|General", meta = (ClampMin = "0", ClampMax = "1"))
	bool bEnableRocks = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|General")
	int32 RockSeed = 4242;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|General", meta = (ClampMin = "0", ClampMax = "10"))
	float GlobalDensity = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|General", meta = (ClampMin = "0.1", ClampMax = "4"))
	float ScaleMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|General")
	EWDRockGenerationMode GenerationMode = EWDRockGenerationMode::Auto;

	// Large rock landmarks
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|LargeRock", meta = (ClampMin = "0", ClampMax = "400"))
	int32 LargeRockCount = 40;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|LargeRock", meta = (ClampMin = "0", ClampMax = "20000"))
	float LargeRockMinSpacing = 2500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|LargeRock", meta = (ClampMin = "0", ClampMax = "2"))
	float LargeRockSpacingVariation = 0.30f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|LargeRock", meta = (ClampMin = "0.1", ClampMax = "2"))
	float LargeRockChance = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|LargeRock", meta = (ClampMin = "0", ClampMax = "1"))
	float LargeRockDensity = 0.35f;

	// Giant rocks (a size tier of the large branch, no separate system).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Giant", meta = (ClampMin = "0", ClampMax = "40"))
	int32 GiantRockCount = 8;

	/** Minimum open area radius (cm) around a giant rock candidate with no forest canopy/trunk. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Giant", meta = (ClampMin = "0", ClampMax = "10000"))
	float GiantMinOpenAreaCm = 1800.0f;

	/** Extra scale applied to giant rock anchors. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Giant", meta = (ClampMin = "0.5", ClampMax = "3"))
	float GiantScaleMultiplier = 1.0f;

	// Cluster (medium rocks gathered around a large rock)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Cluster", meta = (ClampMin = "0", ClampMax = "1"))
	bool bEnableClusters = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Cluster", meta = (ClampMin = "0", ClampMax = "64"))
	int32 MaxRocksPerCluster = 12;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Cluster", meta = (ClampMin = "0", ClampMax = "20000"))
	float ClusterMinSpacing = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Cluster", meta = (ClampMin = "0", ClampMax = "2"))
	float ClusterSizeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Cluster", meta = (ClampMin = "0", ClampMax = "2"))
	float ClusterDensity = 0.5f;

	// Scattered independent rocks
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Scattered", meta = (ClampMin = "0", ClampMax = "1"))
	bool bEnableScattered = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Scattered")
	int32 ScatteredSeed = 8787;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Scattered", meta = (ClampMin = "0", ClampMax = "1"))
	float ScatteredDensity = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Scattered", meta = (ClampMin = "0", ClampMax = "20000"))
	float ScatteredMinSpacing = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Scattered", meta = (ClampMin = "0", ClampMax = "20000"))
	int32 MaxScatteredRocks = 3000;

	// Environment
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Environment", meta = (ClampMin = "0", ClampMax = "5000"))
	float MinHeightCm = 80.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Environment", meta = (ClampMin = "0", ClampMax = "6000"))
	float MaxHeightCm = 4500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Environment", meta = (ClampMin = "0", ClampMax = "2"))
	float MaxSlopeRatio = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Environment", meta = (ClampMin = "0", ClampMax = "10000"))
	int32 MinCoastCells = 0;

	/** Rocks to place on sand beaches (rock name). Empty = no beach rocks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Environment")
	FString BeachRock = TEXT("terrain_stone");

	/** Allow rocks below the ocean surface (optional underwater mode). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Environment")
	bool bAllowUnderwater = false;

	// Placement
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Placement", meta = (ClampMin = "0", ClampMax = "100"))
	float EmbedDepthCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Placement", meta = (ClampMin = "0", ClampMax = "4"))
	float SupportMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Placement")
	bool bSnapToVoxel = true;

	/** Edge falloff (cm) used to feather density near the main spline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Placement", meta = (ClampMin = "0", ClampMax = "10000"))
	float SplineFalloffCm = 800.0f;

	/** Radius (cm) to avoid forest trunks when querying the forest snapshot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Placement", meta = (ClampMin = "0", ClampMax = "500"))
	float AvoidForestTrunkCm = 40.0f;

	// Performance
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Performance", meta = (ClampMin = "0", ClampMax = "50000"))
	int32 MaxTotalRocks = 6000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Performance", meta = (ClampMin = "0", ClampMax = "200000"))
	int32 CandidateSamples = 8192;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Performance", meta = (ClampMin = "0", ClampMax = "100000"))
	float CullDistanceCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Performance")
	bool bGenerateCollision = true;

	// Configuration
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Configuration")
	TSoftObjectPtr<class UWDCRockProfiles> ProfileAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Configuration")
	TSoftObjectPtr<class UWDCRockCompositions> CompositionAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Configuration")
	TSoftObjectPtr<class UPCGGraph> RockGraph;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Configuration")
	FString TerrainVolumeActorName = TEXT("PCGVolume1");

	/** Forest generator used for tree avoidance (soft ref; falls back to world lookup). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Configuration")
	TSoftObjectPtr<AWDForestGenerator> ForestGeneratorActor;

	// Debug
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Debug")
	bool bDrawRocks = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Debug")
	bool bDrawOccupancy = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rock|Debug")
	bool bDrawRegions = false;

	// ---- Actions ----
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Rock|Actions")
	void GenerateRock();

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Rock|Actions")
	void CleanupRock();

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Rock|Actions")
	void ResetRockParameters();

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Rock|Actions")
	void ApplyParametersToGraph();

private:
	friend struct FIslandPIEBridge;
	virtual void PostRegisterAllComponents() override;

	void RefreshColliders();
	void ClearColliders();
	void PublishRock(UPCGComponent* Component);
	void InvalidateRock(UPCGComponent* Component);
	bool SourceCurrent() const;
	bool EnsureGraphBound();

	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<UCapsuleComponent>> Colliders;

	uint32 RequestSerial = 0;
	FWDRockInfluenceIndex Published;
	TWeakPtr<const FIslandTerrainDataProvider> Snapshot;
	TWeakObjectPtr<AIslandOceanActor> Water;
	double LevelZ = 0.0;
	int64 SourceVersion = 0;
	int64 Revision = 0;
	mutable bool bPublished = false;
	bool bPending = false;
};
