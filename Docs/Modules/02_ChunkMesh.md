[English](02_ChunkMesh.md) | [简体中文](02_ChunkMesh.zh-CN.md)

[← Docs Home](../README.md) · [01](01_TerrainGeneration.md) · [02](02_ChunkMesh.md) · [03](03_TerrainDataAPI.md) · [04](04_PCGIntegration.md) · [05](05_OceanSystem.md)

# 02 · Chunk Mesh

![Voxel chunk close-up](../Showcase/Screenshots/ChunkMesh/103_ChunkMesh.png)

*Close-up of the generated surface. The stepped silhouette is the voxel column structure; grass, dirt, and sand bands come from two material sections.*

## 1. Overview

The chunk mesh system turns the integer heightfield into renderable voxel geometry using **hidden-face extraction**: a face is emitted only when the neighbouring voxel is empty. The mesher consumes the output of C5 surface extraction:

- Each land column stores a contiguous vertical run of solid voxels `[Kmin, A)`.
- `Kmin` is derived from the column height and its lowest 4-neighbour height.
- Block type is **Sand** for blocks at or below the beach threshold, otherwise **GrassDirt**.
- Underwater columns (`A <= 0`) produce no voxels.
- The heightfield itself remains available for queries after meshing.

This representation avoids storing a full 3D voxel grid: only the visible surface shell and the blocks needed to close side faces are generated.

The island covers a 512 × 512-block grid at 100 cm per block, split into 32-block chunks on a potential 16 × 16 chunk grid. The 512 m island does not fill the full 16 × 16 grid; only chunks intersecting land receive geometry — **161** non-empty chunks for the default island. Each chunk owns:

- one `ProceduralMeshComponent`,
- a vertex/index buffer for the visible quads,
- material sections for GrassDirt and Sand,
- optional collision,
- a bounds/origin used for placement and release.

## 2. Implementation

For every solid voxel, the mesher checks the six axis-aligned neighbours:

- If the neighbour is solid, the shared face is skipped.
- If the neighbour is empty (or outside the terrain), the face is emitted.
- Faces on chunk borders query the neighbouring column data, so chunk seams do not produce internal walls.

Only the outer shell is tessellated. The extraction rule from the heightfield also removes most buried columns up front:

```
A    = max(0, H)
M    = min(max(0, H_neighbour))
Kmin = max(0, min(A - 1, M))
```

A column emits at least one surface block but stops at the lowest neighbouring surface, so the sides of a column are only as tall as the exposed step.

`BuildIslandChunks(...)` performs:

1. Iterate non-empty columns and group them by chunk coordinate.
2. Emit visible quads into per-chunk vertex/index arrays.
3. Split indices into the GrassDirt and Sand material sections.
4. Create the `ProceduralMeshComponent`, upload the sections, and apply the shared material instances.
5. Optionally build collision (`bGenerateCollision`, default true).
6. Register the component in `UIslandManagedChunkList` for lifecycle management.

In preview mode (`bPreviewMode`), the system skips chunking and builds a single heightmap surface mesh: one component, no collision. Preview mode is intended for fast iteration on the island shape; it does not represent the final hidden-face geometry and is not used for gameplay collision.

## 3. Key Features

**Hidden-face culling.** Skipping solid-to-solid faces and tessellating only the outer shell keeps the default island at **347,358 quads / 694,716 triangles** instead of a full cube per voxel.

**Shared materials.** The two material instances (`MI_Block_GrassDirt`, `MI_Block_Sand`) are shared across all chunks; the mesher does not create a material per chunk.

**Chunk ownership and release.** `UIslandManagedChunkList` owns the generated components. `Release`:

- clears mesh sections,
- clears collision,
- destroys the component,
- removes the entry from the list.

This explicit teardown was added because the earlier lifecycle leaked mesh/collision resources. The fix reduced working set from **7,862 MB to 4,677 MB** in the VOX-004 reproduction.

Chunks are regenerated when the terrain signature changes or when the PCG graph is regenerated. The registry publishes a new snapshot only after generation succeeds; a failed regeneration leaves the previous snapshot intact.

## 4. Validation

The figures come from the project's acceptance runs on one machine. They are not a platform benchmark.

| Metric | Value |
|---|---:|
| Block size | 100 cm |
| Chunk size | 32 blocks (32 m) |
| Grid size | 512 × 512 blocks |
| Potential chunk grid | 16 × 16 |
| Non-empty chunks (default island) | 161 |
| Quads | 347,358 |
| Triangles | 694,716 |
| Heightfield | ≈0.17 s |
| Extraction + mesh build | ≈0.18 s |
| First full generation | ≈2.98 s |
| Warm generation | ≈1.86 s |
| PIE frame rate (test scene) | 60 FPS at 1860 × 1228 |
| Preview triangles | 131,072 |
| Preview components | 1 |
| Preview collision | none |

## 5. Limitations

- Chunks are built synchronously during PCG generation; there is no background streaming or async build.
- The mesher targets the surface shell only. Caves, overhangs, and fully underground volumes are not represented by the C5 heightfield.
- Collision is per-chunk and can be disabled; there is no LOD/collision simplification.
- The public repository does not include the 12-triangle imported cube variant; it uses the project-generated cube and the chunk mesh path.
- The chunk count depends on island shape; 161 is the measured count for the default seed, not a fixed cap.

## 6. References

| File | Role |
|---|---|
| `Source/Voxellsles/Terrain/IslandChunkMesh.cpp/.h` | Chunk building, hidden-face extraction, preview mesh, managed list |
| `Source/Voxellsles/Terrain/IslandHeightfield.cpp` | Surface extraction and block typing |
| `Source/Voxellsles/Terrain/PCGIslandGenerator.cpp` | Calls the mesher and publishes the result |
| `Content/VoxelIsles/Core/Meshes/SM_Block_Cube.uasset` | Cube mesh used by the material/debug workflow |
| `Content/VoxelIsles/Materials/MI_Block_GrassDirt.uasset` | Shared grass/dirt material |
| `Content/VoxelIsles/Materials/MI_Block_Sand.uasset` | Shared sand material |
