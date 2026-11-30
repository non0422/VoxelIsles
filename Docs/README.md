[English](README.md) | [简体中文](README.zh-CN.md)

[← Project Home](../README.md)

# VoxelIsles Documentation

This directory contains the technical documentation for the public VoxelIsles portfolio snapshot. It is written for reviewers who want to understand how the system works, not just see the final screenshots.

## Reading Order

1. **[System Architecture](Architecture/SystemArchitecture.md)** — module boundaries and the terrain data flow.
2. **[01 · Terrain Generation](Modules/01_TerrainGeneration.md)** — the C5 heightfield and its parameters.
3. **[02 · Chunk Mesh](Modules/02_ChunkMesh.md)** — hidden-face extraction and chunk construction.
4. **[03 · Terrain Data API](Modules/03_TerrainDataAPI.md)** — registry, snapshots, and query semantics.
5. **[04 · PCG Integration](Modules/04_PCGIntegration.md)** — the VOX-006 PCG graph and the three real query points.
6. **[05 · Ocean System](Modules/05_OceanSystem.md)** — ocean actor, water-level math, and external material dependency.
7. **[Validation Overview](Testing/ValidationOverview.md)** — what was verified, how, and what remains open.
8. **[Showcase](Showcase/README.md)** — screenshot set and capture notes.
9. **[Ocean Material Setup Guide](Guides/OceanMaterialSetup.md)** — local Mineprep setup, material-instance recovery, and license limits.

## 简体中文文档

- **[项目主页（简体中文）](../README.zh-CN.md)** — 完整中文项目介绍。
- **[中文文档导航](README.zh-CN.md)** — 中文阅读顺序与模块地图。
- **[系统架构](Architecture/SystemArchitecture.zh-CN.md)** · **[01 · 地形生成](Modules/01_TerrainGeneration.zh-CN.md)** · **[02 · 区块网格](Modules/02_ChunkMesh.zh-CN.md)** · **[03 · 地形数据 API](Modules/03_TerrainDataAPI.zh-CN.md)** · **[04 · PCG 集成](Modules/04_PCGIntegration.zh-CN.md)** · **[05 · 海洋系统](Modules/05_OceanSystem.zh-CN.md)**
- **[验证总览](Testing/ValidationOverview.zh-CN.md)** · **[展示说明](Showcase/README.zh-CN.md)** · **[第三方声明](../THIRD_PARTY_NOTICES.zh-CN.md)**
- **[海洋材质配置指南（简体中文）](Guides/OceanMaterialSetup.zh-CN.md)** — 获取 Unreal-Mineprep v0.7-pre1、以 `existing` 模式安装、创建自己的水材质实例并指定给 `AIslandOceanActor`；包含不安装 Mineprep 时的替代方案和版权限制。

## Module Map

| Module | Primary files | Runtime role |
|---|---|---|
| Terrain generation | `IslandHeightfield.*`, `PCGIslandGenerator.*` | Builds the C5 heightfield from a PCG node |
| Chunk mesh | `IslandChunkMesh.*` | Extracts visible voxels into chunk meshes |
| Terrain data | `IslandTerrainData.*` | Publishes immutable snapshots and answers queries |
| PCG query | `PCGTerrainQuery.*` | Exposes terrain attributes as PCG outputs |
| Ocean | `Ocean/IslandOceanActor.*` | Places and queries the water surface |
| Editor/bootstrap | `IslandBootstrap.cpp`, `Terrain/Tests/*` | Console commands, map setup, validation harnesses |

## Scope Note

This is a curated portfolio repository. The third-party Mineprep water material and its derivative instance are excluded for licensing reasons. The public release also removes the hard-coded material path; `WaterMaterial` is an editable property, and the ocean surface stays hidden until a material is assigned. Terrain generation, chunk meshes, the data API, and the PCG query node remain functional and reviewable.

No `LICENSE` is included. The documentation describes the implementation; it does not grant reuse rights.
