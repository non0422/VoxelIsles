// WDRockCommon.h - Rock generation helpers (WD-006)
#pragma once

#include "CoreMinimal.h"
#include "WDRockTypes.h"

class UPCGComponent;
class APCGVolume;
class FIslandTerrainDataProvider;
class UWorld;

struct VOXELLSLES_API FWDRockMainSplineInfo
{
	bool bPresent = false;
	bool bValid = false;
	TArray<FVector2D> Polygon;
	FBox2D Bounds = FBox2D(ForceInit);
	FString Error;
};

struct VOXELLSLES_API FWDRockArtRegionInfo
{
	int32 RegionId = 0;
	EWDRockArtMode Mode = EWDRockArtMode::Add;
	float DensityMultiplier = 1.0f;
	float ClusterSizeMultiplier = 1.0f;
	float RockScaleMultiplier = 1.0f;
	float EdgeFalloffCm = 800.0f;
	int32 Priority = 0;
	bool bOverrideComposition = false;
	float CompositionWeights[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	TArray<FVector2D> Polygon;
	FBox2D Bounds = FBox2D(ForceInit);
};

namespace WDRock
{
	// Terrain resolution (delegates to the shared island terrain registry).
	TSharedPtr<const FIslandTerrainDataProvider> ResolveProvider(UPCGComponent* ExecutionComponent, APCGVolume* SourceVolume, UPCGComponent* SourceComponent);
	APCGVolume* FindTerrainVolume(UWorld* World, const FString& VolumeActorName);
	TSharedPtr<const FIslandTerrainDataProvider> ResolveProviderByName(UWorld* World, const FString& VolumeActorName, UPCGComponent* ExecutionComponent);

	// Spline / art-region building (rock-specific actors).
	bool BuildMainSpline(UWorld* World, FWDRockMainSplineInfo& OutInfo);
	void BuildArtRegions(UWorld* World, TArray<FWDRockArtRegionInfo>& OutRegions);

	bool PointInPolygon(const TArray<FVector2D>& Polygon, const FVector2D& P);
	float DistanceToPolygonEdge(const TArray<FVector2D>& Polygon, const FVector2D& P);
	float ArtRegionWeight(const FWDRockArtRegionInfo& Region, const FVector2D& P);

	// Environment density / selection.
	float RockDensity(float CoastMeters, float HeightCm, float Noise01);
	float MacroSlope(const FIslandTerrainDataProvider& Provider, const FVector& World, float RadiusCm = 300.0f);
	void RockCompositionWeights(float CoastMeters, float HeightCm, float SlopeRatio, float OutWeights[4]);
	int32 PickWeighted(const float* Weights, int32 Count, FRandomStream& Stream);
	float RockWeight(const FWDRockProfile& Profile, float CoastMeters, float HeightCm, float SlopeRatio);
}
