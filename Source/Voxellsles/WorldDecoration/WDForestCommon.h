#pragma once

#include "CoreMinimal.h"
#include "WDForestTypes.h"

class UPCGComponent;
class APCGVolume;
class UWorld;
class USplineComponent;
class FIslandTerrainDataProvider;

/** Runtime description of a tagged main spline actor. */
struct FWDMainSplineInfo
{
	bool bPresent = false;
	bool bValid = false;
	TArray<FVector2D> Polygon;
	FBox2D Bounds = FBox2D(ForceInit);
	FString Error;
};

/** Runtime description of a tagged local art-region spline actor. */
struct FWDArtRegionInfo
{
	int32 RegionId = 0;
	EWDForestArtMode Mode = EWDForestArtMode::Add;
	float DensityMultiplier = 1.0f;
	float ClusterSizeMultiplier = 1.0f;
	float TreeScaleMultiplier = 1.0f;
	float EdgeFalloffCm = 800.0f;
	int32 Priority = 0;
	bool bOverrideComposition = false;
	float CompositionWeights[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	TArray<FVector2D> Polygon;
	FBox2D Bounds = FBox2D(ForceInit);
};

/** Shared, forest-agnostic-ish helpers used by both forest nodes. */
namespace WDForest
{
	TSharedPtr<const FIslandTerrainDataProvider> ResolveProvider(UPCGComponent* ExecutionComponent,
		APCGVolume* SourceVolume, UPCGComponent* SourceComponent);

	/** Find a terrain-owning PCGVolume by actor label or object name. */
	APCGVolume* FindTerrainVolume(UWorld* World, const FString& VolumeActorName);

	/** Resolve terrain using a serializable actor-name binding, falling back to the executing component. */
	TSharedPtr<const FIslandTerrainDataProvider> ResolveProviderByName(UWorld* World,
		const FString& VolumeActorName, UPCGComponent* ExecutionComponent);

	bool BuildMainSpline(UWorld* World, FWDMainSplineInfo& OutInfo);
	void BuildArtRegions(UWorld* World, TArray<FWDArtRegionInfo>& OutRegions);

	bool PointInPolygon(const TArray<FVector2D>& Polygon, const FVector2D& P);
	float DistanceToPolygonEdge(const TArray<FVector2D>& Polygon, const FVector2D& P);

	/** 0..1 influence of an art region, with soft edge falloff. */
	float ArtRegionWeight(const FWDArtRegionInfo& Region, const FVector2D& P);

	/** Coast / altitude / noise driven cluster density. */
	float ClusterDensity(float CoastMeters, float HeightCm, float Noise01);

	/** Terrain slope sampled over a macro footprint, ignoring single-block voxel steps. */
	float MacroSlope(const FIslandTerrainDataProvider& Provider, const FVector& World, float RadiusCm = 300.0f);

	/** Continuous composition weights (index order Palm/Broadleaf/Conifer/Mixed). */
	void CompositionWeights(float CoastMeters, float HeightCm, float SlopeRatio,
		float OutWeights[4]);

	/** Pick deterministic weighted index. */
	int32 PickWeighted(const float* Weights, int32 Count, FRandomStream& Stream);

	FVector SnapToVoxelCenter(const FVector& In, float BlockSizeCm);
	FVector SnapToVoxelCorner(const FVector& In, float BlockSizeCm);
}

namespace WDForest { float SpeciesWeight(const FWDTreeProfile&, float, float, float); }
