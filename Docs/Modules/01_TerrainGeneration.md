[English](01_TerrainGeneration.md) | [简体中文](01_TerrainGeneration.zh-CN.md)

[← Docs Home](../README.md) · [01](01_TerrainGeneration.md) · [02](02_ChunkMesh.md) · [03](03_TerrainDataAPI.md) · [04](04_PCGIntegration.md) · [05](05_OceanSystem.md)

# 01 · Terrain Generation

The terrain generator produces a deterministic 512 × 512 m voxel island from a single seed. It is implemented as a custom PCG node (`C5IslandGenerator`) backed by `FIslandHeightfield` and `FC5GenerationParams`; it does not depend on the engine's landscape system.

![Terrain generation settings](../Showcase/Screenshots/Terrain/102_TerrainGeneration.png)

*The `PCG_Island` graph in the real UE 5.8 editor. `C5IslandGenerator` exposes seed, noise, height, shape, and meshing parameters; the right panel shows the island-shape values used for the default generation.*

## 1. Design Goals

- **Deterministic:** the same `FIslandTerrainSignature` always produces the same heightfield.
- **Parameterised:** island shape, height, coast roughness, and beach threshold are artist-controlled.
- **PCG-native:** generation runs inside the PCG graph, so it participates in normal PCG regeneration and dirty tracking.
- **Snapshot-based:** generation publishes an immutable heightfield once; consumers never re-run C5.
- **Voxel-ready:** the heightfield is converted directly into integer surface columns for hidden-face meshing.

## 2. Coordinate Model

| Concept | Value |
|---|---|
| Grid size | 512 × 512 cells (default) |
| Cell size | 100 cm (1 m) |
| World extent | 51,200 × 51,200 cm (512 × 512 m) |
| Height storage | `int16` centimetres |
| Height range | clipped to [−16 m, 96 m] before rounding |
| Default sea level | 0 m (relative to the volume) |
| Default beach threshold | 3 m |

The generator produces a grid of integer heights. A height of `H` means the terrain surface is at `H` centimetres relative to the grid origin. Negative values are underwater columns; they are kept in the heightfield but produce no solid voxels.

## 3. C5 Algorithm

The C5 reference implementation is a layered value-noise island. The C++ version follows the same structure with a different RNG/interpolation backend.

### 3.1 Base noise

1. Sample **five value-noise octaves** at wavelengths **160, 80, 40, 20, and 10 m**.
2. Each octave uses cubic interpolation (`map_coordinates(order=3)` in the reference), reflection at the borders, and clamping to [−1, 1].
3. Apply **two domain-warp noises** at 160 m and 80 m (four independent noise calls) to distort the sample coordinates before the island profile is applied.

### 3.2 Island profile

4. Build a **radial falloff profile** from the island centre.
5. Add **angular perturbation** so the coastline is not circular.
6. Apply **bay cuts** and **edge falloff** to create inlets and keep the island away from the grid border.
7. Keep only the **largest 4-connected land component**; small detached islands are removed.
8. Compute a **2D Euclidean distance transform** over the land mask; the result is the coast-distance field used by queries (stored in grid cells).

### 3.3 Relief

9. In a bay-rotated `u/v` space, add:
   - ridge noise,
   - foothill noise,
   - two hill components,
   - lowland noise.
10. Multiply the relief by the island mask and the artist-facing strength parameters.
11. Apply a **Gaussian smoothing** pass with `sigma = 1.5` (truncate 4, radius 6).
12. Clip to `[−16 m, HeightCap]`, then round with `rint` and store as `int16`.

## 4. Parameters

`FC5GenerationParams` / `UPCGIslandGeneratorSettings` expose:

| Parameter | Default | Effect |
|---|---:|---|
| `IslandSeed` | 24680 | Selects the deterministic noise field |
| `HeightCap` | 96 m | Upper clamp before storage |
| `HeightScale` | 1.0 | Multiplies relief height |
| `NoiseScale` | 1.0 | Scales base noise wavelengths (0.25–4.0) |
| `MountainStrength` | 1.0 | Ridge/mountain contribution |
| `HillStrength` | 1.0 | Hill contribution |
| `LowlandHeight` | 1.0 | Lowland base contribution |
| `TerrainSmoothness` | 1.5 | Gaussian smoothing sigma |
| `CoastRoughness` | 1.0 | Angular coastline perturbation |
| `IslandFalloff` | 1.0 | Radial falloff strength |
| `BeachHeightThreshold` | 3 m | Sand/grass boundary |
| `SeaLevel` | 0 m | Reference level for water queries |
| `BlockSizeCm` | 100 cm | Voxel edge length |
| `ChunkSizeBlocks` | 32 | Chunk width in blocks |
| `bUseHiddenFaceChunks` | true | Hidden-face extraction vs. preview surface |
| `bPreviewMode` | false | Single-surface preview mesh |
| `bGenerateCollision` | true | Collision for runtime chunks |

The PCG node also accepts a fixed heightfield (`bUseFixedHeightfield`, `FixedHeightfieldPath`, `FixedHeightfieldSize`) for reproducible comparisons against the reference data.

## 5. Reference Parity

The dynamic C++ generator was compared against the local NumPy/SciPy reference for seed 24680:

| Metric | Value |
|---|---:|
| Grid | 512 × 512 |
| Height samples | 262,144 |
| Land columns | 134,483 |
| Land surface cubes | 135,175 |
| Grass cubes | 122,253 |
| Sand cubes | 12,922 |
| Connected land components | 1 |
| Maximum height | 85 m |
| Minimum height | −16 m |
| Mean absolute difference | 5.648 m |
| RMS difference | 8.262 m |
| Maximum absolute difference | 38 m |

The C++ implementation uses **SplitMix64 + Catmull-Rom** interpolation, while the reference uses **NumPy PCG64 + SciPy cubic splines**. The outputs are therefore not bit-identical. The difference was reviewed and accepted on 2026-11-27; the project does not claim byte-for-byte parity.

Determinism is still guaranteed within the C++ implementation: the same signature always yields the same output.

## 6. From Heightfield to Voxels

The generator does not emit a heightmap mesh. It converts each column into a set of solid voxels:

```
A    = max(0, H)
M    = min(max(0, H_neighbour)) for the four neighbours   (out of range = 0)
Kmin = max(0, min(A - 1, M))
emit k in [Kmin, A)
```

- Columns with `A <= 0` emit nothing (no underwater floor).
- The rule keeps at least one surface voxel per land column and stops at the lowest neighbour, which removes most interior faces before meshing.
- Block type is **Sand** when `k + 1 <= BeachHeightThreshold`, otherwise **GrassDirt**.
- Total emitted points = `Σ max(1, A − M)`.

The extracted voxels are then split into chunks; see [02 · Chunk Mesh](02_ChunkMesh.md).

## 7. Published Output

For the default 512 m island, generation produces:

| Metric | Value |
|---|---:|
| Chunks | 161 |
| Quads | 347,358 |
| Triangles | 694,716 |
| Heightfield generation | ≈0.17 s |
| Surface extraction | ≈0.18 s |
| First full generation | ≈2.98 s |
| Warm full generation | ≈1.86 s |

These are single-machine measurements from the project's acceptance runs; they are not a general benchmark.

After generation, the node writes the heightfield, settings, version, and coast-distance data into `FIslandTerrainRegistry`. Publishing is what makes the data visible to the PCG query node and the ocean actor.

## 8. Related Files

| File | Role |
|---|---|
| `Source/Voxellsles/Terrain/IslandHeightfield.cpp/.h` | Heightfield storage, C5 generation, surface extraction |
| `Source/Voxellsles/Terrain/PCGIslandGenerator.cpp/.h` | `C5IslandGenerator` PCG node |
| `Source/Voxellsles/Terrain/IslandTerrainData.cpp/.h` | Settings, signature, registry |
| `Content/VoxelIsles/PCG/PCG_Island.uasset` | Main generation graph |

## 9. Limitations

- The C++ and reference implementations are structurally equivalent but not numerically identical.
- The generator is CPU-side and runs on the main thread during PCG execution.
- Negative underwater columns are stored but not meshed; there is no underwater terrain surface.
- The fixed-heightfield path is intended for validation, not for runtime streaming of external data.
- Very large grid sizes would increase generation and extraction time linearly; the project only validates 256 m and 512 m configurations.
