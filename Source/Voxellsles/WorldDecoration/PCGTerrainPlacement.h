// Copyright VoxelIsles. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "PCGTerrainPlacement.generated.h"

class UPCGComponent;
class APCGVolume;

/**
 * Common terrain placement node.
 *
 * Reads the shared C5 heightfield from FIslandTerrainRegistry (never regenerates
 * terrain), converts each point's XY to the exact column-top world Z, and marks
 * environment validity. The node is intentionally generic so rocks, bushes and
 * grass systems can reuse it with different MinHeight / MaxSlope settings.
 *
 * Output points always carry:
 *   Height            (float, cm above terrain sea level)
 *   SurfaceWorldZ     (double, absolute world Z of the terrain surface)
 *   Slope             (float, rise/run ratio)
 *   DistanceToCoast   (float, grid cells)
 *   TerrainVersion    (int64)
 *   PlacementValid    (bool)
 *   RejectReason      (int32: 0 valid, 1 no terrain, 2 outside grid,
 *                             3 not land, 4 below MinHeight, 5 slope too high)
 *
 * When bSnapZ is true, valid points have their transform Z replaced by
 * SurfaceWorldZ + ZOffsetCm. Invalid points keep their input Z and are not
 * snapped, so downstream filters can discard them explicitly.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), meta=(Keywords="VoxelIsles Common Placement Terrain"))
class UPCGTerrainPlacementSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	UPCGTerrainPlacementSettings();

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("TerrainPlacement")); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGTerrainPlacement", "NodeTitle", "Terrain Placement"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGTerrainPlacement", "NodeTooltip", "Snaps points to the C5 terrain surface and validates land, height and slope."); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;

public:
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	TSoftObjectPtr<UPCGComponent> TerrainSourceComponent;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	TSoftObjectPtr<APCGVolume> TerrainSourceVolume;

	/** Minimum terrain height above sea level in cm. Below this a point is rejected (water/shore). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	float MinHeightCm = 80.0f;

	/** Maximum terrain slope as rise/run (0.45 ~= 24 degrees). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	float MaxSlopeRatio = 0.45f;

	/** Additional world-Z offset applied after snapping (negative sinks slightly). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	float ZOffsetCm = 0.0f;

	/** Replace the point transform Z with the queried surface Z. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	bool bSnapZ = true;
};

class FPCGTerrainPlacementElement : public IPCGElement
{
protected:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
