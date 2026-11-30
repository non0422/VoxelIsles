// Copyright VoxelIsles. All Rights Reserved.
//
// VOX-007 test-only helper: Blueprint-callable logging nodes. A test Blueprint wires the
// return values of the ocean/terrain query functions into these nodes, proving that the
// values are actually delivered to Blueprint (not merely that the function ran). The
// values are printed to the log and to the screen so a PIE run can be inspected.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "../Ocean/IslandOceanActor.h"
#include "VOX007Log.generated.h"

UCLASS()
class VOXELLSLES_API UVOX007Log : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogBool(const FString& Label, bool Value);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogDouble(const FString& Label, double Value);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogInt64(const FString& Label, int64 Value);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogFloat(const FString& Label, float Value);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogVector(const FString& Label, FVector Value);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogQueryTerrain(const FString& Label, bool bOk, double HeightWorldZ, FVector Normal,
		float Slope, bool bLand, float CoastDistanceCells);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogTerrainState(const FString& Label, bool bOk, int64 Version, EIslandOceanTerrainState DirtyState);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogTerrainFrame(const FString& Label, bool bOk, double SeaLevelWorldZ, FVector BoundsMin,
		FVector BoundsMax, int32 Seed, int32 GridSize, float BlockSizeCm);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogQueryWater(const FString& Label, bool bOk, double TerrainWorldZ, double WaterDepthCm, bool bSubmerged);

	UFUNCTION(BlueprintCallable, Category="VOX007|Log")
	static void LogWaterLevel(const FString& Label, bool bOk, double WaterLevelWorldZ);

	/** Test-only entry point: prints a single line to the log and to the PIE viewport. */
	static void Emit(const FString& Line);
};

