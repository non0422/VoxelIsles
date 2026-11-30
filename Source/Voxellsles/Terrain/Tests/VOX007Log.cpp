// Copyright VoxelIsles. All Rights Reserved.

#include "VOX007Log.h"

#include "Engine/Engine.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogVOX007, Log, All);

void UVOX007Log::Emit(const FString& Line)
{
	UE_LOG(LogVOX007, Display, TEXT("%s"), *Line);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 120.f, FColor::Cyan, Line);
	}
}

void UVOX007Log::LogBool(const FString& Label, bool Value)
{
	Emit(FString::Printf(TEXT("VOX007 BP %s = %s"), *Label, Value ? TEXT("true") : TEXT("false")));
}

void UVOX007Log::LogDouble(const FString& Label, double Value)
{
	Emit(FString::Printf(TEXT("VOX007 BP %s = %.4f"), *Label, Value));
}

void UVOX007Log::LogInt64(const FString& Label, int64 Value)
{
	Emit(FString::Printf(TEXT("VOX007 BP %s = %lld"), *Label, Value));
}

void UVOX007Log::LogFloat(const FString& Label, float Value)
{
	Emit(FString::Printf(TEXT("VOX007 BP %s = %.4f"), *Label, Value));
}

void UVOX007Log::LogVector(const FString& Label, FVector Value)
{
	Emit(FString::Printf(TEXT("VOX007 BP %s = (%.2f, %.2f, %.2f)"), *Label, Value.X, Value.Y, Value.Z));
}

void UVOX007Log::LogQueryTerrain(const FString& Label, bool bOk, double HeightWorldZ, FVector Normal,
	float Slope, bool bLand, float CoastDistanceCells)
{
	Emit(FString::Printf(
		TEXT("VOX007 BP %s: ok=%d heightWorldZ=%.2f normal=(%.3f,%.3f,%.3f) slope=%.3f land=%d coastCells=%.2f"),
		*Label, bOk ? 1 : 0, HeightWorldZ, Normal.X, Normal.Y, Normal.Z, Slope, bLand ? 1 : 0, CoastDistanceCells));
}

void UVOX007Log::LogTerrainState(const FString& Label, bool bOk, int64 Version, EIslandOceanTerrainState DirtyState)
{
	const TCHAR* Dirty = DirtyState == EIslandOceanTerrainState::Clean ? TEXT("Clean")
		: DirtyState == EIslandOceanTerrainState::Dirty ? TEXT("Dirty") : TEXT("Unknown");
	Emit(FString::Printf(TEXT("VOX007 BP %s: ok=%d version=%lld dirty=%s"), *Label, bOk ? 1 : 0, Version, Dirty));
}

void UVOX007Log::LogTerrainFrame(const FString& Label, bool bOk, double SeaLevelWorldZ, FVector BoundsMin,
	FVector BoundsMax, int32 Seed, int32 GridSize, float BlockSizeCm)
{
	Emit(FString::Printf(
		TEXT("VOX007 BP %s: ok=%d seaZ=%.2f min=(%.1f,%.1f,%.1f) max=(%.1f,%.1f,%.1f) seed=%d N=%d block=%.2f"),
		*Label, bOk ? 1 : 0, SeaLevelWorldZ,
		BoundsMin.X, BoundsMin.Y, BoundsMin.Z, BoundsMax.X, BoundsMax.Y, BoundsMax.Z,
		Seed, GridSize, BlockSizeCm));
}

void UVOX007Log::LogQueryWater(const FString& Label, bool bOk, double TerrainWorldZ, double WaterDepthCm, bool bSubmerged)
{
	Emit(FString::Printf(TEXT("VOX007 BP %s: ok=%d terrainWorldZ=%.2f depth=%.2f submerged=%d"),
		*Label, bOk ? 1 : 0, TerrainWorldZ, WaterDepthCm, bSubmerged ? 1 : 0));
}

void UVOX007Log::LogWaterLevel(const FString& Label, bool bOk, double WaterLevelWorldZ)
{
	Emit(FString::Printf(TEXT("VOX007 BP %s: ok=%d waterLevelWorldZ=%.2f"), *Label, bOk ? 1 : 0, WaterLevelWorldZ));
}
