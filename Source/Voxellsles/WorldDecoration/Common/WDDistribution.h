#pragma once

#include "CoreMinimal.h"



namespace WDDistribution
{
	/** Two octaves of deterministic low frequency noise in 0..1 - clearings without ring bands. */
	float Noise01(const FVector2D& P, float Scale = 1.0f);

	/** Continuous coast-to-inland density ramp (0.02..0.26 before altitude/slope factors). */
	float CoastDensity(float CoastMeters, float HeightCm, float Noise01);
}
