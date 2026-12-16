#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "WDRockTypes.h"
#include "PCGWDRockCluster.generated.h"

class UPCGComponent;
class APCGVolume;

/**
 * Second-layer rock node: expands each large rock (from PCGWDRockLarge) into a small
 * rock cluster by placing companion medium/small/pebble rocks around it.
 * Shares a spatial hash so companions never collide with the parent rock or each other.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), meta = (Keywords = "VoxelIsles Rock Cluster Placement"))
class VOXELLSLES_API UPCGWDRockClusterSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	virtual bool UseSeed() const override { return true; }

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override;
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class FPCGWDRockClusterElement : public IPCGElement
{
public:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
