[English](README.md) | [简体中文](README.zh-CN.md)

[← 项目主页](../README.zh-CN.md)

# VoxelIsles 文档

本目录包含公开 VoxelIsles 作品集快照的技术文档。它面向希望理解系统如何运作、而不仅仅是查看最终截图的评审者。

## 阅读顺序

1. **[系统架构](Architecture/SystemArchitecture.zh-CN.md)** — 模块边界与地形数据流。
2. **[01 · 地形生成](Modules/01_TerrainGeneration.zh-CN.md)** — C5 高度场及其参数。
3. **[02 · 区块网格](Modules/02_ChunkMesh.zh-CN.md)** — 隐藏面提取与区块构建。
4. **[03 · 地形数据 API](Modules/03_TerrainDataAPI.zh-CN.md)** — 注册表、快照与查询语义。
5. **[04 · PCG 集成](Modules/04_PCGIntegration.zh-CN.md)** — VOX-006 PCG 图表与三个真实查询点。
6. **[05 · 海洋系统](Modules/05_OceanSystem.zh-CN.md)** — 海洋 Actor、水位数学与外部材质依赖。
7. **[验证总览](Testing/ValidationOverview.zh-CN.md)** — 验证了什么、如何验证，以及有哪些待办事项。
8. **[展示](Showcase/README.zh-CN.md)** — 截图集与截取说明。
9. **[海洋材质配置指南（简体中文）](Guides/OceanMaterialSetup.zh-CN.md)** — 本地 Mineprep 配置、材质实例恢复与授权限制。

## 中文指南

- **[海洋材质配置指南（简体中文）](Guides/OceanMaterialSetup.zh-CN.md)** — 说明如何获取 Unreal-Mineprep v0.7-pre1、以 `existing` 模式安装、创建自己的水材质实例并指定给 `AIslandOceanActor`；包含不安装 Mineprep 时的替代方案和版权限制。

## 模块地图

| 模块 | 主要文件 | 运行时角色 |
|---|---|---|
| 地形生成 | `IslandHeightfield.*`、`PCGIslandGenerator.*` | 从 PCG 节点构建 C5 高度场 |
| 区块网格 | `IslandChunkMesh.*` | 将可见体素提取为区块网格 |
| 地形数据 | `IslandTerrainData.*` | 发布不可变快照并响应查询 |
| PCG 查询 | `PCGTerrainQuery.*` | 将地形属性暴露为 PCG 输出 |
| 海洋 | `Ocean/IslandOceanActor.*` | 放置并查询水面 |
| 编辑器/引导 | `IslandBootstrap.cpp`、`Terrain/Tests/*` | 控制台命令、地图设置、验证工具 |

## 范围说明

这是一个精选的作品集仓库。第三方 Mineprep 水体材质及其派生实例因授权原因被排除。公开发布版还移除了硬编码的材质路径；`WaterMaterial` 是一个可编辑属性，在指定材质之前海洋表面保持隐藏。地形生成、区块网格、数据 API 和 PCG 查询节点仍可正常运作并可供评审。

未包含 `LICENSE`。本文档描述的是实现本身；它不授予任何复用权利。
