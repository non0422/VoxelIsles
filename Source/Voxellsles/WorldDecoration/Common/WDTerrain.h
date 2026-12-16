#pragma once

#include "CoreMinimal.h"

class UPCGComponent;
class UWorld;
class AIslandOceanActor;
class FIslandTerrainDataProvider;

/** Terrain sample contract shared by forest / future rock, grass and bush systems. */
struct FWDTerrainSample
{
	bool bInsideGrid = false;
	bool bLand = false;
	bool bValid = false;
	float HeightCm = 0.0f;
	float SlopeRatio = 1.0f;
	float CoastCells = 0.0f;
	float SeaLevelWorldZ = 0.0f;
	int64 TerrainVersion = 0;
	FIntPoint Grid = FIntPoint::ZeroValue;
	bool bWaterValid = false;
	double WaterLevelWorldZ = 0.0;
	float WaterDepthCm = 0.0f;
	bool bSurfaceSubmerged = true;

	bool DryLandOnly() const { return bValid && bLand && bWaterValid && WaterDepthCm <= -2.0f; }
	float SurfaceWorldZ() const { return SeaLevelWorldZ + HeightCm; }
};

namespace WDTerrain
{
	/** Resolve the C5 terrain provider from the executing PCG component or a named PCG volume. */
	TSharedPtr<const FIslandTerrainDataProvider> Resolve(UWorld* World, const FString& VolumeActorName, UPCGComponent* ExecutionComponent);

	/** Sample height, land, macro slope, coast distance and terrain version at one XY. */
	bool Sample(const FIslandTerrainDataProvider& Provider, const FVector& World, float SlopeRadiusCm, FWDTerrainSample& Out, TOptional<double> WaterZ = {});

	/** Five point support test at a trunk footprint. Returns max-min height (cm). */
	float SupportSpread(const FIslandTerrainDataProvider& Provider, const FVector& Center, float RadiusCm);

	/**
	 * Resolve the live ocean bound to the same terrain source used by the forest.
	 * Returns null and leaves OutWaterZ untouched when the binding is missing or invalid.
	 */
	AIslandOceanActor* ResolveOcean(UWorld* World, const FString& TerrainVolumeName, UPCGComponent* ExecutionComponent, double& OutWaterZ);

	/**
	 * Dry-land policy: every root sample must be above the real ocean surface.
	 * Invalid water data is treated as NOT dry, so generation never silently falls back to land.
	 */
	bool IsDryRoot(const FIslandTerrainDataProvider& Provider, double WaterZ, const FVector& XY, float RadiusCm);
}
