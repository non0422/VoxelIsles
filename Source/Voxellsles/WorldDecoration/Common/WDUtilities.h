#pragma once

#include "CoreMinimal.h"

namespace WDUtilities
{
	FORCEINLINE int32 StableHash(int32 A, int32 B, int32 C = 0)
	{
		uint32 H = static_cast<uint32>(A) * 0x9E3779B1u;
		H ^= static_cast<uint32>(B) * 0x85EBCA77u;
		H ^= static_cast<uint32>(C) * 0xC2B2AE3Du;
		H ^= H >> 16;
		H *= 0x7FEB352Du;
		H ^= H >> 15;
		return static_cast<int32>(H & 0x7FFFFFFF);
	}

	FORCEINLINE FVector2D JitterInCell(const FVector& CellLocation, float CellSizeCm, int32 Seed)
	{
		FRandomStream Stream(StableHash(Seed, FMath::RoundToInt(CellLocation.X), FMath::RoundToInt(CellLocation.Y)));
		const float R = CellSizeCm * 0.42f;
		return FVector2D(CellLocation.X + Stream.FRandRange(-R, R), CellLocation.Y + Stream.FRandRange(-R, R));
	}
}
