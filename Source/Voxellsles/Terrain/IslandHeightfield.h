// Copyright VoxelIsles. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Block type used to classify surface cubes. */
enum class EIslandBlockType : uint8
{
	GrassDirt = 0,
	Sand = 1
};

/** A single surface cube extracted from the island heightfield (grid coords, K = vertical layer). */
struct FVoxelCube
{
	int32 X = 0;
	int32 Y = 0;
	int32 K = 0;
	EIslandBlockType Type = EIslandBlockType::GrassDirt;
};

/**
 * Tunable generation parameters for the C5 island heightfield.
 * All defaults reproduce the exact reference island (seed 24680): every new
 * parameter multiplies/adds by its identity value (1.0) or matches the previous
 * hard-coded constant (TerrainSmoothness = 1.5), so the default heightfield is
 * bit-identical to V1.0.
 */
struct VOXELLSLES_API FC5GenerationParams
{
	int32 HeightCap = 96;         // final clamp ceiling (meters)
	float HeightScale = 1.0f;     // overall land height multiplier (does NOT change the XY outline)
	float NoiseScale = 1.0f;      // scales all noise wavelengths (terrain undulation scale)
	float MountainStrength = 1.0f;// scales the central mountain ridge
	float HillStrength = 1.0f;    // scales foothills + hills
	float LowlandHeight = 1.0f;   // scales the lowland base height
	float TerrainSmoothness = 1.5f;// Gaussian blur sigma (higher = smoother)
	float CoastRoughness = 1.0f;  // scales the noise that perturbs the coastline
	float IslandFalloff = 1.0f;   // scales the map-edge falloff (island shrink near borders)
};

/**
 * 2D integer heightfield for the C5 voxel island.
 * H[y, x] stores the top-face height (in meters) of the column at grid (x, y).
 * Negative heights are sea floor and are preserved but never produce surface cubes.
 */
class VOXELLSLES_API FIslandHeightfield
{
public:
	FIslandHeightfield() = default;

	void SetSize(int32 InN);
	int32 GetSize() const { return N; }
	bool IsValid() const { return N > 0 && Heights.Num() == N * N; }

	/** Raw height (int16, meters). Returns 0 for out-of-bounds. */
	int16 GetHeight(int32 X, int32 Y) const;
	void SetHeight(int32 X, int32 Y, int16 InHeight);

	/**
	 * Surface cube extraction per DESIGN.md §6 (equivalent to C5 mesh()).
	 * For each column: A = max(0, H); skip if A<=0; M = min of 4 neighbours' max(0,H) (out-of-range = 0);
	 * Kmin = max(0, min(A-1, M)); emit cubes for k in [Kmin, A).
	 * A cube is Sand when its top face (k+1) <= BeachHeight, otherwise GrassDirt.
	 */
	void ExtractSurface(TArray<FVoxelCube>& OutCubes, int32 BeachHeight = 3) const;

	// --- Statistics (for A1 acceptance) ---
	int32 CountLandColumns() const;                       // columns with H > 0
	void CountBlocks(int32 BeachHeight, int32& OutTotal, int32& OutGrass, int32& OutSand) const;
	int32 GetMaxHeight() const;
	int32 GetMinHeight() const;
	int32 CountConnectedLandComponents() const;           // 4-connected components of columns with H > 0

	/** Load raw little-endian int16, row-major H[y*N+x] (temporary A1 fixed-reference path). */
	bool LoadRawInt16(const FString& FilePath, int32 InN);

	/** Dynamic C5 heightfield generation (implemented in a later step). */
	bool GenerateC5(int32 Seed, int32 InN, const FC5GenerationParams& Params);

	TArray<int16> Heights; // row-major: Heights[y * N + x] == H[y, x]

private:
	int32 N = 0;
};
