// Copyright Voxelsles. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "PCGWDRockScattered.generated.h"

class UPCGComponent;
class UPCGPointData;

/**
 * Rock Scattered node. Consumes the rock-cluster output (Trees pin) to rebuild a shared
 * occupancy map, then distributes independent scattered small/pebble rocks (Candidates pin)
 * using its own seed, mirroring the forest scattered layer.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), meta = (Keywords = "VoxelIsles Rock Scattered Distribution"))
class VOXELLSLES_API UPCGWDRockScatteredSettings : public UPCGSettings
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

class FPCGWDRockScatteredElement : public IPCGElement
{
public:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
