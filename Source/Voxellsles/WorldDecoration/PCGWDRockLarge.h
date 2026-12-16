// Copyright Voxellsles. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "WDRockTypes.h"
#include "WDRockCommon.h"
#include "PCGWDRockLarge.generated.h"

UCLASS(BlueprintType, ClassGroup = (Procedural), meta = (Keywords = "VoxelIsles Rock Large Distribution"))
class VOXELLSLES_API UPCGWDRockLargeSettings : public UPCGSettings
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
