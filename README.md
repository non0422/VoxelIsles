[English](README.md) · [简体中文](README.zh-CN.md)

# VoxelIsles
**Unreal Engine 5.8.4  /  Technical Art  /  C++ · PCG · Slate · HLSL**

One heightfield drives a block-built coastline, the waterline and three layers of vegetation and rock. Change the island in the editor and the placement rules follow the new ground.

![HaiDao · Forest](Docs/Media/forest.png)

**[↓ Win64 Shipping](https://github.com/non0422/VoxelIsles/releases/tag/v1.0.0)**  ·  [Technical breakdown](Docs/Design.md)  ·  [Measurements](Docs/Performance.md)  ·  [Credits & rights](THIRD_PARTY_NOTICES.md)

| Island silhouette | Rock placement |
|---|---|
| ![Island](Docs/Media/island.png) | ![Rocks](Docs/Media/rocks.png) |
| **Shipping · beach** | **Shipping · inland** |
| ![Coast](Docs/Media/coast.png) | ![Trees](Docs/Media/inland.png) |

## What to inspect

- **[C5](Source/Voxellsles/Terrain/IslandHeightfield.cpp)** — Five noise bands shape the island. Merging compatible horizontal faces keeps the stepped profile at 100,900 terrain triangles across 161 chunks.
- **[PCG](Source/Voxellsles/WorldDecoration)** — 952 trees, 432 rocks and 11,637 ground-cover instances in the measured scene. Roots block placement while canopies alter the local environment.
- **[Ocean V10](Content/VoxelIsles/Ocean/Materials)** — Single Layer Water with three scrolling normal layers. A depth mask confines moving foam to the waterline so submerged sand stays readable.
- **[Toolkit](Source/Voxellsles/Toolkit.cpp)** — Preview a draft without collision, override individual fields and rebuild stale layers. The first full generation took 888 ms; the next five had a median of 494 ms.

## Run or edit

1. **Windows x64** · Download the release ZIP, verify SHA256SUMS.txt, extract everything and start `Voxellsles.exe`. Use a DX12 / SM6 GPU. The executable opens HaiDao; the authoring panel is editor-only.
2. **UE 5.8.4** · Clone the repository. Install Visual Studio 2022 with Game development with C++ and a Windows SDK. Generate project files from `Voxellsles.uproject`, build `VoxellslesEditor` (Development Editor / Win64), then open the project. Keep the plugins listed in the descriptor enabled.
3. **`/Game/HaiDao/Map/HaiDao`** · Run `VoxelIsles.Toolkit` in the editor console. On a cold load choose **Generate All** before PIE. Try a terrain seed override, then **Update** with Auto Update off. Wait for ground cover to finish before comparing views.

The project and executable intentionally retain the original spelling `Voxellsles`. See the performance notes for known cook warnings and memory limits.
