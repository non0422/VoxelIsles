#pragma once

#include "CoreMinimal.h"
#include "PCGVolume.h"
#include "Common/WDInfluence.h"
#include "WDForestGeneratorActor.generated.h"

class UPCGGraphInterface;

UENUM(BlueprintType)
enum class EWDGenerationMode : uint8 { Auto, WholeIsland, MainSpline };

/**
 * User-facing forest controller. Place BP_ForestGenerator (subclass of this actor) in the level,
 * edit the categorized parameters and press Generate Forest.
 */
UCLASS(Blueprintable)
class VOXELLSLES_API AWDForestGenerator : public APCGVolume
{
	GENERATED_BODY()
public:
	struct FRootRecord { int32 Cluster, Composition; float Radius, Pivot, Canopy; };
	mutable TMap<FIntPoint, FRootRecord> RootRecords;
	mutable TArray<FWDInfluenceRegion> PendingRegions;
	static FIntPoint RootKey(const FVector& P) { return FIntPoint(FMath::RoundToInt(P.X), FMath::RoundToInt(P.Y)); }
	bool QueryForest(FVector2D XY, float RadiusCm, int32 MinPriority, FWDInfluenceQuery& Result) const;
	bool QueryForestBatch(TConstArrayView<FVector2D> Points, float RadiusCm, int32 MinPriority, TArray<FWDInfluenceQuery>& Results) const;

	UPROPERTY(VisibleInstanceOnly, Transient, Category="Forest|General")
	FString ForestStatus = TEXT("Generate after terrain and ocean are ready");

	UFUNCTION(BlueprintPure, Category="Forest|General")
	bool IsForestSourceReady() const;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest|General") EWDGenerationMode GenerationMode = EWDGenerationMode::Auto;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest|Environment") TSoftObjectPtr<UStaticMesh> BeachTreeMesh;
	UPROPERTY(EditAnywhere, Category="Forest|Environment", meta=(ClampMin="0")) float MinCoastCells = 0;
	UPROPERTY(EditAnywhere, Category="Forest|Placement", meta=(ClampMin="0.5", ClampMax="2")) float ScaleMultiplier = 1;
	UPROPERTY(EditAnywhere, Category="Forest|Placement", meta=(ClampMin="0")) float SupportMultiplier = 1;
	UPROPERTY(EditAnywhere, Category="Forest|Composition") FVector4 CompositionWeights = FVector4(1,1,1,1);
	UPROPERTY(EditAnywhere, Category="Forest|Performance", meta=(ClampMin="1")) int32 AttemptsPerLayer = 512;
	UPROPERTY(EditAnywhere, Category="Forest|Performance", meta=(ClampMin="1")) int32 ScatteredSamples = 8192;
	UPROPERTY(EditAnywhere, Category="Forest|Performance", meta=(ClampMin="0")) int32 CullDistanceCm = 0;
	UPROPERTY(EditAnywhere, Category="Forest|Debug") bool bDrawClusters = false;
	UPROPERTY(EditAnywhere, Category="Forest|Debug") bool bDrawOccupancy = false;
	UPROPERTY(EditAnywhere, Category="Forest|Debug") bool bDrawRegions = false;
	AWDForestGenerator(const FObjectInitializer& ObjectInitializer);

	// General
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|General") bool bEnableForest = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|General") int32 ForestSeed = 7411;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|General", meta = (ClampMin = "0.0")) float GlobalDensity = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|General") TSoftObjectPtr<UPCGGraphInterface> ForestGraph;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest|Configuration")
	TSoftObjectPtr<class UWDTreeProfiles> ProfileAsset;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest|Configuration")
	TSoftObjectPtr<class UWDForestCompositions> CompositionAsset;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Forest|Cluster", meta=(ClampMin="0.1"))
	float ClusterSizeMultiplier = 1.0f;

	// Clusters
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster") bool bEnableClusters = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster", meta = (ClampMin = "0")) int32 ClusterCount = 60;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster", meta = (ClampMin = "0.0")) float ClusterMinSpacing = 3000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster", meta = (ClampMin = "0.0", ClampMax = "1.0")) float ClusterSpacingVariation = 0.30f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster", meta = (ClampMin = "100.0")) float ClusterRadiusMin = 500.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster", meta = (ClampMin = "100.0")) float ClusterRadiusMax = 1800.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster", meta = (ClampMin = "0.0")) float ClusterDensity = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Cluster", meta = (ClampMin = "0.0")) float TreeSpacing = 1.0f;

	// Scattered trees
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered") bool bEnableScatteredTrees = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (ClampMin = "0.0", ClampMax = "1.0")) float ScatteredDensity = 0.30f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (ClampMin = "0.0")) float ScatteredMinSpacing = 650.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered") int32 ScatteredSeed = 9137;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (ClampMin = "0")) int32 MaxScatteredTrees = 4000;

	// Environment
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Environment") float MinHeightCm = 80.0f;
	/** Level PCG volume that owns the C5 terrain (usually PCGVolume1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Environment") FString TerrainVolumeActorName = TEXT("PCGVolume1");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Environment") float MaxHeightCm = 4200.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Environment", meta = (ClampMin = "0.0", ClampMax = "1.0")) float MaxSlopeRatio = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Environment", meta = (ClampMin = "0.0")) float SplineFalloff = 800.0f;

	// Performance
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Performance", meta = (ClampMin = "0")) int32 MaxTotalTrees = 9000;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Performance", meta = (ClampMin = "0")) int32 MaxClusterCount = 60;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Forest|Actions")
	void GenerateForest();

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Forest|Actions")
	void CleanupForest();

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Forest|Actions")
	void ResetForestParameters();

	/** Bind the graph. Elements resolve parameters from their executing actor. */
	UFUNCTION(BlueprintCallable, Category = "Forest|Actions")
	void ApplyParametersToGraph();

private:
	friend struct FIslandPIEBridge;
	virtual void PostRegisterAllComponents() override;
	void RefreshTrunks();
	void ClearTrunks();
	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<class UCapsuleComponent>> Trunks;
	uint32 RequestSerial = 0;
	void PublishForest(UPCGComponent* Component);
	void InvalidateForest(UPCGComponent* Component);
	bool SourceCurrent() const;
	FWDInfluenceIndex Published;
	TWeakPtr<const class FIslandTerrainDataProvider> Snapshot;
	TWeakObjectPtr<class AIslandOceanActor> Water;
	double LevelZ = 0;
	int64 SourceVersion = 0, Revision = 0;
	mutable bool bPublished = false;
	bool bPending = false;
	bool EnsureGraphBound();
};
