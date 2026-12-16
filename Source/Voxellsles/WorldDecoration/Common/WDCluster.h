#pragma once

#include "CoreMinimal.h"

namespace WDCluster
{
	/** Uniform point in an ellipse, rotated around its center. */
	FVector2D SampleEllipse(const FVector2D& Center, float RX, float RY, float YawDeg, FRandomStream& Stream);

	/** Deterministic per-cluster random stream, independent from scattered/tree streams. */
	FRandomStream MakeStream(int32 GlobalSeed, int32 ClusterId, int32 Salt = 0);

	/** Effective cluster target count from usable area, density, mesh scale and clamps. */
	int32 TargetCount(float AreaM2, float BaseDensity, float ClusterDensity, float GlobalMultiplier, int32 MinCount, int32 MaxCount);
}
