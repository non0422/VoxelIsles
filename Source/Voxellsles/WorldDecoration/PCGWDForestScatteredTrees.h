#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "WDForestTypes.h"
#include "PCGWDForestScatteredTrees.generated.h"

class UPCGComponent;

/**
 * Independent scattered-tree layer.
 * Input "Trees" provides the already accepted cluster trees (occupancy is rebuilt from it).
 * Input "Candidates" provides the common candidate grid. Output is cluster + scattered trees.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), meta=(Keywords="VoxelIsles Forest Scattered Distribution"))
class VOXELLSLES_API UPCGWDForestScatteredTreesSettings : public UPCGSettings
{
	GENERATED_BODY()
public:
	virtual bool UseSeed() const override { return true; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	bool bEnableScattered = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	int32 ScatteredSeed = 9137;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "1.0"))
	float ScatteredDensity = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable, ClampMin = "0.0"))
	float ScatteredMinSpacingCm = 650.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable, ClampMin = "0"))
	int32 MaxScatteredTrees = 4000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	float GlobalDensityMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	float MinHeightCm = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	float MaxHeightCm = 4200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	float MaxSlopeRatio = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	float TrunkClearanceFactor = 1.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Scattered", meta = (PCG_Overridable))
	float CanopyClearanceFactor = 0.25f;

	/** Serialized-by-name terrain volume binding (graph assets cannot reference level actors). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Forest|Terrain", meta = (PCG_Overridable))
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

class FPCGWDForestScatteredTreesElement : public IPCGElement
{
public:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* Settings) const override { return false; }
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
