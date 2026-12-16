#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPtr.h"
#include "PCGManagedResource.h"
#include "IslandChunkMesh.generated.h"

class FIslandHeightfield;
struct FPCGContext;
class UMaterialInterface;
class UProceduralMeshComponent;
class UIslandManagedChunkList;

bool BuildIslandGeometry(AActor* Owner, UIslandManagedChunkList* Managed, const FIslandHeightfield& Field,
	const FVector& Origin, int32 BeachHeight, int32 ChunkSize, bool bGenerateCollision, bool bMergeTile,
	UMaterialInterface* Grass, UMaterialInterface* Sand, float SeaLevelCm);

bool BuildIslandChunks(FPCGContext& Context, const FIslandHeightfield& Field, const FVector& Origin, int32 BeachHeight, int32 ChunkSize, bool bGenerateCollision, const TSoftObjectPtr<UMaterialInterface>& GrassDirtMaterial, const TSoftObjectPtr<UMaterialInterface>& SandMaterial, float SeaLevelCm = 0.0f);

/**
 * Managed-resource list for island chunk procedural-mesh components. Overrides
 * Release to clear each component's mesh sections and collision data BEFORE the
 * components are destroyed, so that destroyed-but-not-yet-collected components
 * become empty shells instead of retaining vertex/index/collision allocations
 * (fixes the FIX01 leak where GC does not promptly reclaim destroyed chunk PMCs).
 */
UCLASS()
class UIslandManagedChunkList : public UPCGManagedComponentList
{
	GENERATED_BODY()

public:
	virtual bool Release(bool bHardRelease, TSet<TSoftObjectPtr<AActor>>& OutActorsToDelete) override;
};

/**
 * Lightweight Preview mesh: a single heightmap surface (one quad per sampled column)
 * with per-vertex colors (grass / sand / sea), no collision and no per-cube exposed
 * faces. Uses the SAME heightfield as the final chunk mesh; the Preview material is
 * an unlit vertex-color material so no textures are sampled. SampleStep > 1 decimates
 * the surface for even lower memory at preview time.
 */
bool BuildPreviewMesh(FPCGContext& Context, const FIslandHeightfield& Field, const FVector& Origin, int32 BeachHeight, float SeaLevelCm, UMaterialInterface* PreviewMaterial, int32 SampleStep = 1);
