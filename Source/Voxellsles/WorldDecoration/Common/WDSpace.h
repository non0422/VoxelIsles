// WDSpace.h - Open-space detection and size adaptation (WD-006-R2)
// Pure C++ generic utilities shared by rock, forest and future modules.
#pragma once

#include "CoreMinimal.h"

namespace WDSpace
{
	// A generic obstacle footprint for open-space checks (any module).
	struct FWDObstacle
	{
		FVector2D Center = FVector2D::ZeroVector;
		float FootprintRadiusCm = 0.0f;
	};

	// True if no obstacle footprint reaches within RadiusCm of XY.
	// Nearby is the already-narrowed obstacle list from a spatial index.
	FORCEINLINE bool IsOpen(const TArray<FWDObstacle>& Nearby, const FVector2D& XY, float RadiusCm)
	{
		const float R2 = RadiusCm * RadiusCm;
		for (const FWDObstacle& O : Nearby)
		{
			const float DX = O.Center.X - XY.X;
			const float DY = O.Center.Y - XY.Y;
			const float D2 = DX * DX + DY * DY;
			const float Reach = O.FootprintRadiusCm + RadiusCm;
			if (D2 <= Reach * Reach)
			{
				return false;
			}
		}
		return true;
	}

	// Distance (cm) to the nearest obstacle footprint edge; +MAX_FLT if none.
	FORCEINLINE float NearestDistance(const TArray<FWDObstacle>& Nearby, const FVector2D& XY)
	{
		float Best = TNumericLimits<float>::Max();
		for (const FWDObstacle& O : Nearby)
		{
			const float D = FVector2D::Distance(XY, O.Center) - O.FootprintRadiusCm;
			Best = FMath::Min(Best, D);
		}
		return Best;
	}

	// Adapts a base scale to available open space: larger open space lets the
	// object grow toward MaxScale; constrained space shrinks toward MinScale.
	// OpenSpaceCm is the measured clearance (see NearestDistance).
	FORCEINLINE float AdaptScale(float BaseScale, float OpenSpaceCm, float MinOpenCm, float MaxOpenCm, float MinScale, float MaxScale)
	{
		if (MaxOpenCm <= MinOpenCm)
		{
			return BaseScale;
		}
		const float T = FMath::Clamp((OpenSpaceCm - MinOpenCm) / (MaxOpenCm - MinOpenCm), 0.0f, 1.0f);
		return BaseScale * FMath::Lerp(MinScale, MaxScale, T);
	}
}
