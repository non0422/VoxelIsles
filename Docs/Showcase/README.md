[English](README.md) | [简体中文](README.zh-CN.md)

[← Docs Home](../README.md) · [Screenshots](Screenshots/)

# Showcase

This folder contains the six screenshots used by the public README and module documents. All images were captured from a real Unreal Engine 5.8 editor session; none were generated or synthesised.

## Screenshot Set

| Preview | File | What it shows |
|---|---|---|
| Island | [Overview/101_IslandOverview.png](Screenshots/Overview/101_IslandOverview.png) | Full editor, island and water from a high three-quarter view, outliner with 13 actors |
| Generation | [Terrain/102_TerrainGeneration.png](Screenshots/Terrain/102_TerrainGeneration.png) | `PCG_Island` graph with `C5IslandGenerator` and the island-shape parameter panel |
| Mesh | [ChunkMesh/103_ChunkMesh.png](Screenshots/ChunkMesh/103_ChunkMesh.png) | Close-up of stepped voxel terrain and the grass/dirt/sand surface bands |
| PCG graph | [PCG/104_PCGGraph.png](Screenshots/PCG/104_PCGGraph.png) | `PCG VOX006 Query`: Create Points → Terrain Query → Output |
| Query results | [PCG/105_PCGQueryResults.png](Screenshots/PCG/105_PCGQueryResults.png) | Output Log with three test points and `VOX006 PCG PASS` |
| Ocean | [Ocean/106_OceanSystem.png](Screenshots/Ocean/106_OceanSystem.png) | `VOX006 Ocean Surface` actor, water parameters, and the local evaluation material |

## Capture Notes

- 101, 103, 105, 106 are full editor-window captures at 2578 × 1458 or 2560 × 1440.
- 102 is a 2560 × 1000 crop of the `PCG_Island` graph window. The crop removes a local fixed-heightfield path from the Details panel; no graph nodes were altered.
- 104 is a 1474 × 1026 window capture of the PCG graph asset editor. The graph is shown exactly as authored; the `Input` node is present but unconnected.
- 105 was produced by running `VoxelIsles.VOX006.QueryGraph` and filtering the Output Log by `LogVOX006Graph`.
- Red PCG volume bounds are visible in some viewport screenshots. They are editor debug visuals, not scene geometry.
- The editor UI is Chinese-localised. Asset and node names remain in English.

## Third-Party Visual Dependency

The ocean screenshots (and the water visible in the overview) were captured in a local session that used a Mineprep-derived water material. That material and its assets are **not** included in this repository. The images document the actor/parameter workflow, not a redistributed shader. See [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md).
