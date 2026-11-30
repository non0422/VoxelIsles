// Copyright VoxelIsles. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "PCGTerrainQuery.generated.h"

class UPCGComponent;
class APCGVolume;
class AIslandOceanActor;

/**
 * PCG Terrain Query node.
 *
 * Input  : PCG points ("In") whose world positions are queried against the shared
 *          C5 island heightfield.
 * Output : the same points ("Out") with added attributes:
 *            Height          (float, cm above sea level, nearest-grid)
 *            Slope           (float, rise/run ratio)
 *            Normal          (FVector, macro terrain normal)
 *            TerrainType     (int32, 0 = grass/dirt, 1 = sand)
 *            DistanceToCoast (float, grid cells to nearest coastline)
 *            IsLand          (bool)
 *
 * Data-source design: the C5IslandGenerator publishes the single canonical
 * heightfield to the process-wide FIslandTerrainRegistry (keyed by the owning PCG
 * component). This node resolves that registry entry and reads it read-only, so it
 * never re-runs GenerateC5. Unspecified terrain source uses the executing component.
 * TerrainValid and WaterValid qualify the sampled attributes. WaterDepth is
 * nonnegative depth over the terrain surface, in cm. Point and surface
 * submergence use strict comparisons against the bound ocean's logical level.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural))
class UPCGTerrainQuerySettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	UPCGTerrainQuerySettings();

	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("TerrainQuery")); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGTerrainQuery", "NodeTitle", "Terrain Query"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGTerrainQuery", "NodeTooltip", "Adds C5 island terrain attributes (Height, Slope, Normal, TerrainType, DistanceToCoast, IsLand) from the shared terrain data provider."); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
	//~End UPCGSettings interface

public:
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	TSoftObjectPtr<UPCGComponent> TerrainSourceComponent;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	TSoftObjectPtr<APCGVolume> TerrainSourceVolume;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	TSoftObjectPtr<AIslandOceanActor> OceanSource;

	/** Legacy serialized setting; clear and replace with an explicit reference. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Settings", meta = (PCG_Overridable))
	FName TargetVolumeName = NAME_None;
};

class FPCGTerrainQueryElement : public IPCGElement
{
protected:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override;
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
