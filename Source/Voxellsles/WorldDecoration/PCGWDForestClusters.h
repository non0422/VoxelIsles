#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "WDForestTypes.h"
#include "WDForestCommon.h"
#include "PCGWDForestClusters.generated.h"

class UPCGComponent;
class APCGVolume;

UCLASS(BlueprintType, ClassGroup = (Procedural), meta=(Keywords="VoxelIsles Forest Cluster Distribution"))
class VOXELLSLES_API UPCGWDForestClustersSettings : public UPCGSettings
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

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    float MinRadiusCm = 500.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    float MaxRadiusCm = 1800.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    float AxisRatioMin = 0.65f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    float ClusterChance = 0.95f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Spacing", meta = (PCG_Overridable, ClampMin = "0.0"))
    float ClusterMinSpacingCm = 1800.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Spacing", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "1.0"))
    float ClusterSpacingVariation = 0.30f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Spacing", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "1.0"))
    float CenterSpacingFactor = 0.52f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable, ClampMin = "0"))
    int32 MaxClusterCount = 120;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable, ClampMin = "0.0"))
    float GlobalDensityMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    bool bEnableClusters = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    float EdgeFalloffRatio = 0.3f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    int32 MinValidPerimeter = 6;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    int32 ClusterSeed = 7411;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    TObjectPtr<APCGVolume> TerrainSourceVolume = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    TObjectPtr<UPCGComponent> TerrainSourceComponent = nullptr;

    /** Serialized-by-name terrain volume binding (level actors cannot be referenced by graph assets). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest", meta = (PCG_Overridable))
    FString TerrainVolumeActorName = TEXT("PCGVolume1");

protected:
    virtual TArray<FPCGPinProperties> InputPinProperties() const override;
    virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
    virtual FPCGElementPtr CreateElement() const override;
};

class FPCGWDForestClustersElement : public IPCGElement
{
public:
    virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
    virtual bool IsCacheable(const UPCGSettings* Settings) const override { return false; }
protected:
    virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
