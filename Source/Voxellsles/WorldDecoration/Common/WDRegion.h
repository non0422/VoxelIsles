#pragma once

#include "CoreMinimal.h"




namespace WDRegion
{
	bool Contains(const TArray<FVector2D>& Polygon, const FVector2D& P);
	float DistanceToEdge(const TArray<FVector2D>& Polygon, const FVector2D& P);
	float EdgeWeight(const TArray<FVector2D>& Polygon, float FalloffCm, const FVector2D& P);

	/** Clamp an ellipse footprint against a main spline polygon; true when the whole footprint is inside. */
	bool EllipseInsidePolygon(const TArray<FVector2D>& Polygon, const FVector2D& Center, float RX, float RY, float YawDeg, int32 Samples = 12);
}
