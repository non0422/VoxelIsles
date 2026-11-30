[English](README.md) | [简体中文](README.zh-CN.md)

[← Project Home](README.md) · [Docs](Docs/README.md) · [Third-Party Notices](THIRD_PARTY_NOTICES.md)

<div align="center">

# VoxelIsles

**A Procedural Voxel Island Terrain System built with Unreal Engine 5.8**

C++ · PCG · Procedural Terrain · Hidden-Face Chunk Meshes · Runtime Terrain Queries

</div>

> A portfolio snapshot of a UE 5.8 technical-art / gameplay-systems project. The repository contains the self-developed C++ systems, PCG graphs, terrain assets, and validation evidence. Third-party water assets are **not** included; see [Assets & Credits](#assets--credits).

## Project Overview

VoxelIsles is a procedural voxel island built around a deterministic C5 heightfield. A PCG volume generates a 512 × 512 m island from a seed, extracts only the visible voxel surfaces, splits the result into streamable chunks, and publishes an immutable terrain snapshot through a small runtime API. Gameplay systems can then query height, slope, surface type, coast distance, water level, water depth, and submersion state without touching the generator.

The project was built as a technical deep-dive into the boundary between **procedural content generation** and **runtime data access**:

- The generator is a PCG node, not a monolithic actor.
- The terrain is published once as a versioned snapshot, not recomputed per query.
- Chunk meshes use hidden-face extraction and shared materials.
- The ocean actor and PCG query node consume the same terrain registry.
- Every milestone was verified in the real UE editor with logs, screenshots, and regression reports.

**中文简介：** 这是一个基于 Unreal Engine 5.8 的程序化体素海岛项目，核心包括 C5 地形生成、隐藏面区块网格、地形数据 API、PCG 查询节点和海洋系统。仓库只包含自主开发内容；第三方水体材质未上传，因此工程不能开箱即用地完整复现所有画面。

## Project Features

| Feature | Status | Notes |
|---|---|---|
| C5 procedural island generator | ✅ Verified | 512 × 512 m, 1 m blocks, seed 24680 |
| Deterministic regeneration | ✅ Verified | Same signature → same published terrain |
| Hidden-face voxel extraction | ✅ Verified | 161 chunks, 347,358 quads, 694,716 triangles |
| Chunked runtime meshes | ✅ Verified | 32-block chunks, collision, shared materials |
| Terrain data registry + snapshot API | ✅ Verified | Versioned, Dirty/Clean/Unknown lifecycle |
| PCG terrain query node | ✅ Verified | 13 outputs incl. validity and water state |
| Blueprint-accessible ocean actor | ✅ Verified | Water level, depth, submersion queries |
| Ocean parameter system | ✅ Evidence available | 9 parameters; shader is a third-party dependency |
| Blueprint query regression | ✅ Verified | 26-row result set (VOX-009) |
| Full project redistribution | ⚠️ Not applicable | Water material excluded for licensing reasons |

## Technical Stack

| Layer | Technology |
|---|---|
| Engine | Unreal Engine 5.8 |
| Language | C++ (Runtime module `Voxellsles`) |
| Generation | PCG framework + custom `C5IslandGenerator` node |
| Meshing | `ProceduralMeshComponent`, hidden-face extraction |
| Data | Immutable terrain snapshots, registry, lazy coast EDT |
| Ocean | Custom `AIslandOceanActor` + engine plane mesh |
| Editor tooling | PCG graph editor, console commands, MCP-assisted validation |
| Target | Windows, DX12, SM6 |

## Visual Showcase

<p align="center">
  <img src="Docs/Showcase/Screenshots/Terrain/102_TerrainGeneration.png" width="49%" alt="PCG terrain generation settings" />
  <img src="Docs/Showcase/Screenshots/ChunkMesh/103_ChunkMesh.png" width="49%" alt="Voxel chunk mesh close-up" />
</p>
<p align="center">
  <img src="Docs/Showcase/Screenshots/PCG/104_PCGGraph.png" width="49%" alt="VOX-006 PCG query graph" />
  <img src="Docs/Showcase/Screenshots/PCG/105_PCGQueryResults.png" width="49%" alt="Three-point PCG query results" />
</p>

Screenshots that showed the locally evaluated Mineprep-derived water material have been removed from the public showcase because its redistribution terms are unresolved. The C++ ocean module and its technical documentation remain; see [05 · Ocean System](Docs/Modules/05_OceanSystem.md) and the [Ocean Material Setup Guide](Docs/Guides/OceanMaterialSetup.md).

All remaining screenshots were captured from a real UE 5.8 editor session. See [Docs/Showcase](Docs/Showcase/README.md) for the current set and capture notes.

## System Architecture

```mermaid
flowchart LR
    A[PCGVolume1<br/>PCG_Island] --> B[C5IslandGenerator]
    B --> C[Heightfield<br/>+ surface extraction]
    C --> D[Hidden-face chunk meshes]
    C --> E[FIslandTerrainRegistry]
    E --> F[Terrain Query<br/>PCG node]
    E --> G[AIslandOceanActor]
    F --> H[Height / Slope / Normal<br/>Water / Validity attributes]
    G --> I[Water level / depth<br/>submersion queries]
```

The terrain registry is the contract between generation and consumption:

1. `C5IslandGenerator` builds a heightfield and stages a pending snapshot.
2. The PCG generation callback publishes the snapshot and increments the version.
3. `Terrain Query` reads the current snapshot; it never triggers generation.
4. `AIslandOceanActor` subscribes to the registry and repositions its surface.
5. Failed or cancelled generation does not publish; queries then report invalid data rather than plausible defaults.

Read the full breakdown in [SystemArchitecture.md](Docs/Architecture/SystemArchitecture.md).

## Technical Modules

| Module | What it covers | Document |
|---|---|---|
| **01 · Terrain Generation** | C5 algorithm, seed/noise, island shaping, height controls | [01_TerrainGeneration.md](Docs/Modules/01_TerrainGeneration.md) |
| **02 · Chunk Mesh** | Voxel surface extraction, hidden-face culling, chunk splitting | [02_ChunkMesh.md](Docs/Modules/02_ChunkMesh.md) |
| **03 · Terrain Data API** | Registry, snapshots, queries, coordinate/water semantics | [03_TerrainDataAPI.md](Docs/Modules/03_TerrainDataAPI.md) |
| **04 · PCG Integration** | VOX-006 graph, Terrain Query outputs, three-point validation | [04_PCGIntegration.md](Docs/Modules/04_PCGIntegration.md) |
| **05 · Ocean System** | Ocean actor, water-level math, parameters, terrain interaction | [05_OceanSystem.md](Docs/Modules/05_OceanSystem.md) |

## Assets & Credits

### Self-developed

- C++ source in `Source/Voxellsles/`
- `PCG_Island`, `PCG_TerrainQueryTest`, `PCG_VOX006_Query`
- `SM_Block_Cube`, `M_Block_Master`, `MI_Block_GrassDirt`, `MI_Block_Sand`, `M_Preview`
- `T_Grass_Top`, `T_Grass_Side`, `T_Dirt`, `T_Sand` — generated procedurally in C++ at 64 × 64
- `HaiDao` level and the custom ocean logic
- All verification screenshots and reports

### Third-party / external

- **Unreal Engine 5.8** content referenced by the level (sky sphere, sky material, cloud material, basic plane). Engine files are not redistributed.
- **Unreal-Mineprep `v0.7-pre1`** — a third-party water material used during local validation. The 23 upstream assets and the derived `MI_HaiDao_Water` are **not** included in this repository. The water shader is not claimed as self-developed work.
- The overview and ocean screenshots that showed the local evaluation material have been removed from the public showcase; the remaining images do not contain it.

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for commit hash, modification notes, and unresolved licensing details.

**No project `LICENSE` file is included.** The code and self-developed assets are publicly visible for portfolio review, but no permission is granted for reuse or redistribution. A license may be added in a future revision.

## Testing & Validation

| Milestone | Result | Evidence |
|---|---|---|
| C5 parity with reference implementation | PASS (accepted tolerance) | mean abs 5.648 m, RMS 8.262 m, max 38 m |
| Determinism / 256 m generation | PASS | VOX acceptance report |
| 11 terrain parameters | 11/11 PASS | VOX-003 |
| 15 parameter overrides | 15/15 PASS | VOX-004 |
| Memory-leak fix | PASS | working set 7,862 → 4,677 MB |
| Registry + Dirty/Version lifecycle | PASS | VOX-006, VOX-009 |
| Blueprint query surface | PASS | 26-row result (VOX-009) |
| PCG three-point query | PASS | VOX-009/010 + fresh capture |
| Ocean binding and water Z | PASS | source `PCGVolume_1`, Z = 48 cm |
| Cleanup regression | UNKNOWN | not rerun after VOX-010 A4 |

The three showcase query points:

| Point | World position | Terrain valid | Water valid | Water Z | Depth | Point submerged | Surface submerged |
|---|---|---|---:|---:|---:|---:|---:|
| 0 | (−25550, −25550, 47) | 1 | 1 | 48 | 1768 | 1 | 1 |
| 1 | (−25550, −25550, 49) | 1 | 1 | 48 | 1768 | 0 | 1 |
| 2 | (−25700, −25550, 47) | 0 | 0 | 0 | 0 | 0 | 0 |

Point 1 demonstrates the difference between a point above water and terrain that is still underwater. Point 2 exercises the invalid-sample path. The run ends with `VOX006 PCG PASS`.

See [ValidationOverview.md](Docs/Testing/ValidationOverview.md) for the full matrix and caveats.

## Requirements & Setup

### Requirements

- **Unreal Engine 5.8** (the project was built and tested with 5.8.4)
- **Visual Studio 2022** with “Game development with C++”
- Windows 10/11, DX12-capable GPU
- Git LFS is not required for this repository as published

### Build

1. Clone the repository.
2. Right-click `Voxellsles.uproject` → **Generate Visual Studio project files**.
3. Build the `VoxellslesEditor` target in **Development Editor**.
4. Open `Voxellsles.uproject` and load `/Game/HaiDao/Map/HaiDao`.

### First run

1. Select `PCGVolume1` and click **Generate** if the graph has not run.
2. Or run `VoxelIsles.VOX006.Prepare` in the console to regenerate and publish the terrain snapshot.
3. Terrain queries are valid only after a snapshot is published (version ≥ 1).
4. Run `VoxelIsles.VOX006.QueryGraph` to execute the three-point validation; filter the Output Log by `LogVOX006Graph`.

> **Missing water material:** the public repository excludes `Content/Mineprep/` and `MI_HaiDao_Water`. The ocean actor hides itself while its `WaterMaterial` is unset (`IsOceanValid` requires a material instance). Assign a project-owned water material in the actor's Details panel to restore the surface. Terrain generation, chunk meshes, the registry, and the PCG query node remain usable without it. For a step-by-step local setup, see the [Ocean Material Setup Guide](Docs/Guides/OceanMaterialSetup.md) ([简体中文版](Docs/Guides/OceanMaterialSetup.zh-CN.md)).

## Known Limitations

- The public repository is a **curated portfolio slice**, not a fully self-contained game build.
- The third-party water material is excluded; the ocean surface stays hidden until a material is assigned.
- `AIslandOceanActor::TerrainSource` is `EditInstanceOnly`; it must be assigned per placed actor.
- After an editor restart, terrain must be regenerated or prepared before queries become valid.
- Terrain queries are main-thread and read-only; they never trigger generation.
- Duplicate ocean actors are allowed; there is no singleton guard.
- `DistanceToCoast` is measured in grid cells, not centimetres.
- Roughness override depends on the Chinese material parameter name `粗糙度` in the local water material.
- The legacy ocean actor remains in the map as a hidden rollback object.
- Cleanup/unload behaviour has not been re-verified since VOX-010.
- Per-process dedicated VRAM could not be measured with the available tooling.
- There is no CI pipeline; validation is command/log/screenshot based.

## Documentation Navigation

| Document | Purpose |
|---|---|
| [Docs/README.md](Docs/README.md) | Documentation index and reading order |
| [01 · Terrain Generation](Docs/Modules/01_TerrainGeneration.md) | C5 algorithm and parameters |
| [02 · Chunk Mesh](Docs/Modules/02_ChunkMesh.md) | Surface extraction and chunk construction |
| [03 · Terrain Data API](Docs/Modules/03_TerrainDataAPI.md) | Registry, snapshots, query semantics |
| [04 · PCG Integration](Docs/Modules/04_PCGIntegration.md) | VOX-006 graph and real query results |
| [05 · Ocean System](Docs/Modules/05_OceanSystem.md) | Ocean actor, water math, dependencies |
| [System Architecture](Docs/Architecture/SystemArchitecture.md) | End-to-end data flow and module boundaries |
| [Validation Overview](Docs/Testing/ValidationOverview.md) | Test matrix, evidence, and open items |
| [Showcase](Docs/Showcase/README.md) | Screenshot set and capture notes |
| [Third-Party Notices](THIRD_PARTY_NOTICES.md) | External dependencies and licensing caveats |

### 简体中文文档

- [项目主页（简体中文）](README.zh-CN.md) — 完整中文项目介绍。
- [文档导航（简体中文）](Docs/README.zh-CN.md) — 中文阅读顺序与模块地图。
- [01 · 地形生成](Docs/Modules/01_TerrainGeneration.zh-CN.md) · [02 · 区块网格](Docs/Modules/02_ChunkMesh.zh-CN.md) · [03 · 地形数据 API](Docs/Modules/03_TerrainDataAPI.zh-CN.md) · [04 · PCG 集成](Docs/Modules/04_PCGIntegration.zh-CN.md) · [05 · 海洋系统](Docs/Modules/05_OceanSystem.zh-CN.md)
- [系统架构](Docs/Architecture/SystemArchitecture.zh-CN.md) · [验证总览](Docs/Testing/ValidationOverview.zh-CN.md) · [展示说明](Docs/Showcase/README.zh-CN.md) · [第三方声明](THIRD_PARTY_NOTICES.zh-CN.md)
- [海洋材质配置指南（简体中文）](Docs/Guides/OceanMaterialSetup.zh-CN.md) — 获取 Unreal-Mineprep v0.7-pre1、安装到现有工程、创建材质实例并指定给海洋 Actor；同时说明不安装 Mineprep 的替代方案与授权限制。

---

*VoxelIsles — built with Unreal Engine 5.8. This repository is a technical portfolio snapshot; it is not a commercial release.*
