#pragma once

#include "CoreMinimal.h"

class FIslandTerrainDataProvider;

namespace WDPlacement
{
	/** Macro slope sampled beyond individual 1m voxel steps. */
	float MacroSlope(const FIslandTerrainDataProvider& Provider, const FVector& World, float RadiusCm);

	FVector SnapCenter(const FVector& In, float BlockSizeCm);
	FVector SnapCorner(const FVector& In, float BlockSizeCm);

	/** Tree root Z from the lowest support sample. Terrain is never modified. */
	float GroundZ(const FIslandTerrainDataProvider& Provider, const FVector& Center, float SupportRadiusCm,
		float PivotOffsetCm, float SinkCm = 3.0f);
}
