#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "WDForestTypes.h"
#include "PCGWDForestClusterTrees.generated.h"

class UPCGComponent;
class APCGVolume;

UCLASS(BlueprintType, ClassGroup = (Procedural), meta=(Keywords="VoxelIsles Forest Cluster Placement"))
class UPCGWDForestClusterTreesSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	virtual bool UseSeed() const override { return true; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	int32 MaxTreesPerCluster = 64;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	int32 MaxTotalTrees = 9000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float MainLayerFraction = 0.20f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float NormalLayerFraction = 0.50f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float SupportLayerFraction = 0.30f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float TreeDensityMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable, ClampMin = "0.0"))
	float TreeSpacingMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float TrunkClearanceFactor = 1.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float CanopyClearanceFactor = 0.30f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float SupportToleranceLargeCm = 260.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	float SupportToleranceSmallCm = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	TSoftObjectPtr<UPCGComponent> TerrainSourceComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	TSoftObjectPtr<APCGVolume> TerrainSourceVolume;

	/** Serialized-by-name terrain volume binding (level actors cannot be referenced by graph assets). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
	FString TerrainVolumeActorName = TEXT("PCGVolume1");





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

class FPCGWDForestClusterTreesElement : public IPCGElement
{
public:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* Settings) const override { return false; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
