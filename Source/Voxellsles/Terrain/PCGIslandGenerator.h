// Copyright VoxelIsles. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "UObject/SoftObjectPtr.h"
#include "PCGIslandGenerator.generated.h"

class UMaterialInterface;

/**
 * C5 Island Generator PCG node.
 * Produces two point outputs (GrassDirt, Sand) describing the surface cubes of a C5-style voxel island.
 * No input pins: the island is generated from the owning PCG component's world bounds.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural))
class UPCGIslandGeneratorSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	UPCGIslandGeneratorSettings();

	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("C5IslandGenerator")); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGIslandGenerator", "NodeTitle", "C5 Island Generator"); }
	virtual FText GetNodeTooltipText() const override { return NSLOCTEXT("PCGIslandGenerator", "NodeTooltip", "Generates the surface cubes of a C5-style voxel island as two point sets (GrassDirt and Sand)."); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
	//~End UPCGSettings interface

public:
	/** Build managed exposed-face meshes instead of emitting points for the ISM spawners. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Chunks", meta = (PCG_Overridable))
	bool bUseHiddenFaceChunks = true;

	/** Lightweight Preview mesh (heightmap surface, no per-cube faces, no collision) instead of the full chunk meshes. Default off (Final). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Chunks", meta = (PCG_Overridable, EditCondition = "bUseHiddenFaceChunks"))
	bool bPreviewMode = false;

	/** Side length (in blocks) of each chunk mesh. Only changes mesh organization, never the terrain shape. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Chunks", meta = (PCG_Overridable, EditCondition = "bUseHiddenFaceChunks", ClampMin = "1", ClampMax = "128"))
	int32 ChunkSizeBlocks = 32;

	/** Generate collision for the chunk meshes. Disable to turn off walking collision. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Chunks", meta = (PCG_Overridable, EditCondition = "bUseHiddenFaceChunks"))
	bool bGenerateCollision = true;

	/** Material applied to grass/dirt block sections. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Chunks", meta = (PCG_Overridable, EditCondition = "bUseHiddenFaceChunks", AllowedClasses = "/Script/Engine.MaterialInterface"))
	TSoftObjectPtr<UMaterialInterface> GrassDirtMaterial;

	/** Material applied to sand block sections. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Chunks", meta = (PCG_Overridable, EditCondition = "bUseHiddenFaceChunks", AllowedClasses = "/Script/Engine.MaterialInterface"))
	TSoftObjectPtr<UMaterialInterface> SandMaterial;

	/** Random seed driving the island shape (ignored when bUseFixedHeightfield is true). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable))
	int32 IslandSeed = 24680;

	/** Sand height threshold (meters): a cube whose top face is at or below this height becomes sand. Higher values widen the beach band. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0"))
	int32 BeachHeightThreshold = 3;

	/** Overall terrain height multiplier (1.0 = accepted default). Does not change the island XY outline. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.01", UIMin = "0.1", UIMax = "4.0"))
	float HeightScale = 1.0f;

	/** Noise spatial scale multiplier (1.0 = accepted default). Larger values produce larger-scale undulation. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.25", ClampMax = "4.0"))
	float NoiseScale = 1.0f;

	/** Sea level offset in meters applied to the world Z of every block. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable))
	float SeaLevel = 0.0f;

	/** Maximum terrain height in meters (heights above this are clamped). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0"))
	int32 HeightCap = 96;

	/** Scales the central mountain ridge height (1.0 = accepted default). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "4.0"))
	float MountainStrength = 1.0f;

	/** Scales foothill and hill heights (1.0 = accepted default). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "4.0"))
	float HillStrength = 1.0f;

	/** Scales the lowland base height (1.0 = accepted default). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "4.0"))
	float LowlandHeight = 1.0f;

	/** Gaussian blur sigma for terrain smoothing (1.5 = accepted default; higher = smoother). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "8.0"))
	float TerrainSmoothness = 1.5f;

	/** Scales the noise perturbation of the coastline (1.0 = accepted default). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "4.0"))
	float CoastRoughness = 1.0f;

	/** Scales the map-edge falloff that shrinks the island near the borders (1.0 = accepted default). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "4.0"))
	float IslandFalloff = 1.0f;

	/** Block size in centimeters (fixed at 100 for a 1 m cube). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Island Shape", meta = (PCG_Overridable, ClampMin = "1"))
	float BlockSizeCm = 100.0f;

	/** When true, load a fixed raw int16 heightfield from FixedHeightfieldPath (temporary A1 reference verification). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings)
	bool bUseFixedHeightfield = false;

	/** Absolute path to the raw little-endian int16 heightfield file (N x N). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, meta = (EditCondition = "bUseFixedHeightfield"))
	FString FixedHeightfieldPath;

	/** Grid size N for the fixed heightfield (512 for the reference data). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, meta = (EditCondition = "bUseFixedHeightfield", ClampMin = "1"))
	int32 FixedHeightfieldSize = 512;
};

class FPCGIslandGeneratorElement : public IPCGElement
{
protected:
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override;
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
