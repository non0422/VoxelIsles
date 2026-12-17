[English](README.md) · [简体中文](README.zh-CN.md)

# VoxelIsles

**Unreal Engine 5.8.4 · C++ · PCG · HLSL · Slate**

A modular toolkit for authoring voxel islands and their ecosystems. Shape the terrain in Slate, set the waterline, then let PCG place trees, rocks and ground cover against the same heightfield.

**[↓ Download Win64](https://github.com/non0422/VoxelIsles/releases/tag/v1.0.0)**  ·  [Technical design](Docs/Design.md)  ·  [Performance](Docs/Performance.md)

## HaiDao in UE5

![HaiDao · Forest](Docs/Media/forest.png)

| Editor · island silhouette | Editor · rock distribution |
|---|---|
| ![Island](Docs/Media/island.png) | ![Rocks](Docs/Media/rocks.png) |
| **Shipping · shoreline** | **Shipping · forest floor** |
| ![Coast](Docs/Media/coast.png) | ![Inland](Docs/Media/inland.png) |

## Core features

| Module | Artist controls | Output |
|---|---|---|
| Terrain | Seed, height, noise scale | Stepped chunks with collision |
| Ocean | Water level, waves, clarity | Single Layer Water, shoreline foam and underwater shading |
| Forest + Rock | Species mix, density, scale | Clusters, scattered instances and occupancy data |
| Ground Cover | Grass, flowers and decoration | Surface-aware instanced meshes |

## VoxelIsles Toolkit

Preview the island without collision, override individual parameters, then update only stale layers. Manual and automatic requests share a queue so edits made during generation can be combined.

| Overview | Terrain |
|---|---|
| ![Overview](Docs/Media/overview.png) | ![Terrain](Docs/Media/terrain.png) |

## System architecture

```mermaid
flowchart LR
 T[Slate Toolkit] --> G[PCG Island]
 G --> H[C5 heightfield]
 H --> M[Chunk mesh + Chaos]
 H --> Q[Terrain queries]
 Q --> O[Ocean level]
 Q --> F[Forest]
 O --> F
 F --> R[Rock]
 R --> C[Ground cover]
 F --> I[ISM]
 R --> I
 C --> I
 O --> W[Water MID]
```

C++ publishes terrain samples independently of the visible mesh. Each ecology layer consumes upstream placement records and publishes its own before the next layer runs.

## Technical highlights

- **[Chunk mesh](Source/Voxellsles/Terrain/IslandChunkMesh.cpp)** · Merge tileable tops while preserving stepped walls. Submit collision once both material sections are ready.
- **[PCG](Source/Voxellsles/WorldDecoration/Common/WDSpatial.h)** · A spatial hash limits neighbour checks; roots exclude candidates while canopy influence shapes ground cover.
- **[HLSL](Docs/Evidence/nodes.hlsl)** · Gate moving foam by depth to keep sand visible without removing caustics.

## Measured results

| Capture | Result |
|---|---|
| [Chaos](Docs/Evidence/geometry.txt) | 299 → 161 collision cooks per rebuild (−46%); 164,864 rays, zero errors |
| [Generate All](Docs/Evidence/generation.csv) | 888 ms first run · 494 ms median over the next five |
| [Win64 Shipping](Docs/Evidence/results.txt) | 113.78 FPS average · 81.78 FPS 1% low |

Shipping: RTX 4060 Laptop, 1280 × 720, spawn view in a background window. [Method and limits](Docs/Performance.md)

## Quick start

1. **Windows x64** · Download the release ZIP, verify SHA256SUMS.txt, extract everything and start `Voxellsles.exe`. Use a DX12 / SM6 GPU. The executable opens HaiDao; the authoring panel is editor-only.
2. **UE 5.8.4** · Clone the repository. Install Visual Studio 2022 with Game development with C++ and a Windows SDK. Generate project files from `Voxellsles.uproject`, build `VoxellslesEditor` (Development Editor / Win64), then open the project. Keep the plugins listed in the descriptor enabled.
3. **`/Game/HaiDao/Map/HaiDao`** · Run `VoxelIsles.Toolkit` in the editor console. On a cold load choose **Generate All** before PIE. Try a terrain seed override, then **Update** with Auto Update off. Wait for ground cover to finish before comparing views.

## Documentation

- [Design](Docs/Design.md) — Terrain, placement, shader and editor workflows
- [Performance](Docs/Performance.md) — Trace comparisons, frame data and known issues
- [Credits and rights](THIRD_PARTY_NOTICES.md) — Dependencies, licences and asset provenance
