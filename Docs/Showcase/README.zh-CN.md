[English](README.md) | [简体中文](README.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [截图目录](Screenshots/)

# 展示

本文件夹包含公开 README 与各模块文档所使用的六张截图。所有图像均截取自真实的 Unreal Engine 5.8 编辑器会话；没有一张是生成或合成的。

## 截图集

| 预览 | 文件 | 展示内容 |
|---|---|---|
| 海岛 | [Overview/101_IslandOverview.png](Screenshots/Overview/101_IslandOverview.png) | 完整编辑器界面，从高处四分之三视角展示海岛与水面，大纲视图中有 13 个 Actor |
| 生成 | [Terrain/102_TerrainGeneration.png](Screenshots/Terrain/102_TerrainGeneration.png) | `PCG_Island` 图表，含 `C5IslandGenerator` 与海岛形状参数面板 |
| 网格 | [ChunkMesh/103_ChunkMesh.png](Screenshots/ChunkMesh/103_ChunkMesh.png) | 阶梯状体素地形以及草/土/沙表面条带的特写 |
| PCG 图表 | [PCG/104_PCGGraph.png](Screenshots/PCG/104_PCGGraph.png) | `PCG VOX006 Query`：Create Points → Terrain Query → Output |
| 查询结果 | [PCG/105_PCGQueryResults.png](Screenshots/PCG/105_PCGQueryResults.png) | Output Log，含三个测试点与 `VOX006 PCG PASS` |
| 海洋 | [Ocean/106_OceanSystem.png](Screenshots/Ocean/106_OceanSystem.png) | `VOX006 Ocean Surface` Actor、水体参数以及本地评估用材质 |

## 截取说明

- 101、103、105、106 为完整编辑器窗口截图，尺寸为 2578 × 1458 或 2560 × 1440。
- 102 是 `PCG_Island` 图表窗口的 2560 × 1000 裁剪图。该裁剪移除了 Details 面板中一条本地固定高度场路径；未改动任何图表节点。
- 104 是 PCG 图表资产编辑器的 1474 × 1026 窗口截图。图表按创作原样展示；`Input` 节点存在但未连接。
- 105 通过运行 `VoxelIsles.VOX006.QueryGraph` 并在 Output Log 中按 `LogVOX006Graph` 过滤生成。
- 部分视口截图中可见红色的 PCG 体积边界。它们是编辑器调试可视元素，而非场景几何体。
- 编辑器 UI 为中文界面。资产名与节点名保持英文。

## 第三方视觉依赖

海洋截图（以及总览图中可见的水面）截取自一次使用了 Mineprep 派生素材的本地会话。该材质及其资产**不**包含在本仓库中。这些图像记录的是 Actor/参数工作流，而非被再分发的着色器。参见 [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.zh-CN.md)。
