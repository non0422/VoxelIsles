// Copyright VoxelIsles. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IslandHeightfield.h"
#include "UObject/ObjectKey.h"

class UPCGComponent;

/**
 * Signature of the generation inputs that determine the heightfield itself.
 * Everything else (BeachHeightThreshold, SeaLevel, materials, collision, chunk
 * size, Preview/Final mode) changes the mesh / classification / frame but NOT the
 * heightfield, so it can be reused across those edits.
 *
 * Float fields are compared exactly (bitwise). Default values match the accepted
 * reference island, so any non-default edit produces a different signature and
 * triggers a fresh GenerateC5.
 */
struct VOXELLSLES_API FIslandTerrainSignature
{
	int32 Seed = 0;
	int32 N = 0;
	int32 HeightCap = 96;
	float HeightScale = 1.0f;
	float NoiseScale = 1.0f;
	float MountainStrength = 1.0f;
	float HillStrength = 1.0f;
	float LowlandHeight = 1.0f;
	float TerrainSmoothness = 1.5f;
	float CoastRoughness = 1.0f;
	float IslandFalloff = 1.0f;
	float BlockSizeCm = 100.0f;

	bool operator==(const FIslandTerrainSignature& Other) const
	{
		return Seed == Other.Seed
			&& N == Other.N
			&& HeightCap == Other.HeightCap
			&& HeightScale == Other.HeightScale
			&& NoiseScale == Other.NoiseScale
			&& MountainStrength == Other.MountainStrength
			&& HillStrength == Other.HillStrength
			&& LowlandHeight == Other.LowlandHeight
			&& TerrainSmoothness == Other.TerrainSmoothness
			&& CoastRoughness == Other.CoastRoughness
			&& IslandFalloff == Other.IslandFalloff
			&& BlockSizeCm == Other.BlockSizeCm;
	}
	bool operator!=(const FIslandTerrainSignature& Other) const { return !(*this == Other); }
};

class UPCGIslandGeneratorSettings;
enum class EIslandTerrainDirty : uint8 { Unknown, Clean, Dirty };
enum class EIslandTerrainEvent : uint8 { Published, Changed, Invalidated };
DECLARE_MULTICAST_DELEGATE_ThreeParams(FIslandTerrainEvent, const UPCGComponent*, EIslandTerrainEvent, int64);

struct VOXELLSLES_API FIslandTerrainSettings
{
	FIslandTerrainSignature Shape;
	FBox Bounds = FBox(ForceInit);
	float SeaLevel = 0;
	int32 BeachHeightThreshold = 3;
	bool bUseHiddenFaceChunks = true;
	bool bPreviewMode = false;
	bool bGenerateCollision = true;
	int32 ChunkSizeBlocks = 32;
	FSoftObjectPath GrassDirtMaterial, SandMaterial;
	bool bUseFixedHeightfield = false;
	int32 FixedHeightfieldSize = 512;
	FString FixedHeightfieldPath;
	static FIslandTerrainSettings Capture(const UPCGIslandGeneratorSettings& Settings, const FBox& Bounds);
	bool operator==(const FIslandTerrainSettings&) const = default;
};

/** Immutable snapshot; metadata revisions share the underlying height samples. */
class VOXELLSLES_API FIslandTerrainDataProvider
{
public:
	FIslandTerrainDataProvider(TSharedRef<const FIslandHeightfield> Samples, const FIslandTerrainSettings& Settings, int64 Revision);
	bool IsValid() const { return Heightfield->IsValid() && BlockSizeCm > 0; }
	int64 GetVersion() const { return Version; }
	const FIslandHeightfield* GetHeightfield() const { return &Heightfield.Get(); }
	TSharedRef<const FIslandHeightfield> GetSharedHeightfield() const { return Heightfield; }
	const FIslandTerrainSettings& GetSettings() const { return EffectiveSettings; }
	/** World (cm) -> grid cell (1 m). Floors to the containing cell. */
	FIntPoint WorldToGrid(const FVector& World) const;

	/** Grid cell center in world (cm). HeightCm is the column top-face height above the sea-level plane. */
	FVector GridToWorld(const FIntPoint& Grid, float HeightCm) const;

	/** World-space terrain bounds (cm). XY from the grid footprint, Z from sea level to the max column height. */
	FBox GetTerrainBounds() const;

	/** True if the column at grid (X, Y) is land (height > 0). Out-of-bounds is sea (false). */
	bool IsLand(int32 X, int32 Y) const { return Heightfield->GetHeight(X, Y) > 0; }

	/**
	 * Column top-face height in cm above the sea-level plane at the given world
	 * location. NEAREST-GRID: floors the world position to its containing cell
	 * (exact block-top match) and clamps the result to the grid. Sea columns return
	 * their (negative) sea-floor height in cm; land returns H*100 cm. Absolute world
	 * Z = GridMinWorld.Z + GetSeaLevelCm() + result.
	 */
	float GetHeightAtLocation(const FVector& World) const;

	/**
	 * Magnitude of the heightfield grid gradient at the containing cell, as a
	 * dimensionless RATIO (rise / run = tan of the slope angle). Finite-difference
	 * of the int16 heights with one-sided differences at the grid border.
	 */
	float GetSlopeAtLocation(const FVector& World) const;

	/**
	 * Macro terrain normal from the heightfield gradient (normalize(-dhdx, -dhdy, 1)).
	 * This is the smoothed terrain normal, NOT the per-cube face normal produced by
	 * the voxel mesher.
	 */
	FVector GetNormalAtLocation(const FVector& World) const;

	/**
	 * Block classification of a column: Sand when the column is land and its top
	 * block top-face height H <= BeachHeightThreshold, otherwise GrassDirt. Sea
	 * columns (H <= 0) fall back to GrassDirt.
	 */
	EIslandBlockType GetTerrainType(int32 X, int32 Y) const;

	/**
	 * Euclidean grid distance (in cells == metres) to the nearest coastline, where
	 * a coastline is any land cell adjacent (4-neighbourhood) to a sea cell or the
	 * grid edge. Computed once on first use and cached in a lazily-filled
	 * TArray<float> (so it is not resident until requested).
	 */
	float GetDistanceToCoast(int32 X, int32 Y) const;

	/** Sea-level offset in cm (InSeaLevelMeters * 100). */
	float GetSeaLevelCm() const { return SeaLevelCm; }

	int32 GetBeachHeightThreshold() const { return BeachHeightThreshold; }

	/** Island seed used to generate the heightfield. */
	int32 GetIslandSeed() const { return Seed; }

	/** Grid side length in cells (== the heightfield's N). */
	int32 GetGridSize() const { return Heightfield->GetSize(); }

	/** PCG volume min corner in world space (cm). */
	const FVector& GetGridMinWorld() const { return GridMinWorld; }

	/** Cell side length in cm. */
	float GetBlockSizeCm() const { return BlockSizeCm; }

	/** Absolute world Z of the sea-level plane (cm). */
	float GetSeaLevelWorldZ() const { return GridMinWorld.Z + SeaLevelCm; }

	/** True if the grid cell is strictly within [0, N) (no clamping, unlike WorldToGrid). */
	bool IsInsideGrid(const FIntPoint& Grid) const;

	/** True if the world XY lies strictly inside the grid footprint (no clamping). */
	bool IsInsideGrid(const FVector& World) const;

private:
	/** Gradient (dh/dx, dh/dy) of the heightfield at grid cell (X, Y), metres per cell. */
	FVector2D ComputeGradient(int32 X, int32 Y) const;

	/** Lazily fills DistanceToCoastCache with the exact Euclidean distance transform. */
	void EnsureDistanceToCoastCache() const;

	TSharedRef<const FIslandHeightfield> Heightfield;
	FIslandTerrainSettings EffectiveSettings;
	mutable FCriticalSection CacheLock;

	FVector GridMinWorld = FVector::ZeroVector; // PCG volume min corner (cm)
	float BlockSizeCm = 100.0f;                 // 1 m cell side
	float SeaLevelCm = 0.0f;                    // sea-level offset (cm)
	int32 BeachHeightThreshold = 3;
	int32 Seed = 0;

	int64 Version = 0;

	// Lazy distance-to-coast field (row-major N*N, units = grid cells). Empty until
	// first GetDistanceToCoast call so it is not always resident.
	mutable TArray<float> DistanceToCoastCache;
};

/** Game-thread only. Listeners bind to one component and survive its cleanup/regeneration. */
class VOXELLSLES_API FIslandTerrainRegistry
{
public:
	static FIslandTerrainRegistry& Get();
	TSharedPtr<const FIslandTerrainDataProvider> Find(const UPCGComponent* Component) const;
	EIslandTerrainDirty GetDirtyState(const UPCGComponent* Component) const;
	FDelegateHandle Subscribe(UPCGComponent* Component, FIslandTerrainEvent::FDelegate Listener);
	void Unsubscribe(UPCGComponent* Component, FDelegateHandle Handle);
	void Stage(UPCGComponent* Component, TSharedRef<const FIslandHeightfield> Samples, const FIslandTerrainSettings& Settings);
	void Invalidate(const UPCGComponent* Component);
	int32 GetGenerateC5CallCount() const { return GenerateC5CallCount; }
	void IncrementGenerateC5CallCount() { ++GenerateC5CallCount; }
	int32 GetReuseCount() const { return ReuseCount; }
	void IncrementReuseCount() { ++ReuseCount; }
	void ResetCounters() { GenerateC5CallCount = 0; ReuseCount = 0; }
private:
	friend struct FIslandPIEBridge;
	struct FEntry
	{
		TWeakObjectPtr<UWorld> World;
		TSharedPtr<const FIslandTerrainDataProvider> Provider, Pending;
		FIslandTerrainEvent Events;
	};
	FIslandTerrainRegistry();
	~FIslandTerrainRegistry();
	FEntry& Track(UPCGComponent* Component);
	void Generated(UPCGComponent* Component);
	void Discard(UPCGComponent* Component);
	void Cleaned(UPCGComponent* Component) { Invalidate(Component); }
	void WorldCleanup(UWorld* World, bool, bool);
	void PruneStale();
	void Unbind(UPCGComponent* Component);
	TMap<FObjectKey, TSharedPtr<FEntry>> Entries;
	int64 Revision = 0;
	int32 GenerateC5CallCount = 0, ReuseCount = 0;
};
