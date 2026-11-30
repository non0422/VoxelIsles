[English](README.md) | [简体中文](README.zh-CN.md)

[← Docs Home](../README.md) · [Screenshots](Screenshots/)

# Showcase

This folder contains the four screenshots used by the public README and module documents. All images were captured from a real Unreal Engine 5.8 editor session; none were generated or synthesised. Two earlier captures that showed a locally evaluated Mineprep-derived water material were removed because the upstream redistribution terms are unresolved.

## Screenshot Set

| Preview | File | What it shows |
|---|---|---|
| Generation | [Terrain/102_TerrainGeneration.png](Screenshots/Terrain/102_TerrainGeneration.png) | `PCG_Island` graph with `C5IslandGenerator` and the island-shape parameter panel |
| Mesh | [ChunkMesh/103_ChunkMesh.png](Screenshots/ChunkMesh/103_ChunkMesh.png) | Close-up of stepped voxel terrain and the grass/dirt/sand surface bands |
| PCG graph | [PCG/104_PCGGraph.png](Screenshots/PCG/104_PCGGraph.png) | `PCG VOX006 Query`: Create Points → Terrain Query → Output |
| Query results | [PCG/105_PCGQueryResults.png](Screenshots/PCG/105_PCGQueryResults.png) | Output Log with three test points and `VOX006 PCG PASS` |

## Capture Notes

- 103 is a full editor-window capture at 2578 × 1458.
- 102 is a 2560 × 1000 crop of the `PCG_Island` graph window. The crop removes a local fixed-heightfield path from the Details panel; no graph nodes were altered.
- 104 is a 1474 × 1026 window capture of the PCG graph asset editor. The graph is shown exactly as authored; the `Input` node is present but unconnected.
- 105 is a 2000 × 364 crop of the Output Log panel, taken from a full editor capture. The crop removes the viewport and any third-party water visuals while keeping all three query rows and the `VOX006 PCG PASS` line. It was produced by running `VoxelIsles.VOX006.QueryGraph` and filtering the Output Log by `LogVOX006Graph`.
- Red PCG volume bounds are visible in some viewport screenshots. They are editor debug visuals, not scene geometry.
- The editor UI is Chinese-localised. Asset and node names remain in English.

## Third-Party Visual Dependency

Earlier overview and ocean captures showed a water material derived from Unreal-Mineprep, whose redistribution terms are unresolved. Those images are **not** part of the public showcase. All four remaining screenshots are free of that material. The ocean C++ module and its parameter/query documentation are retained; see [05 · Ocean System](../Modules/05_OceanSystem.md) and [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md).
