[English](README.md) | [简体中文](README.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [截图目录](Screenshots/)

# 展示

本文件夹包含公开 README 与各模块文档所使用的四张截图。所有图像均截取自真实的 Unreal Engine 5.8 编辑器会话；没有一张是生成或合成的。另有两张早期截图展示了本地评估的 Mineprep 派生素材，因上游再分发条款尚未明确而移除。

## 截图集

| 预览 | 文件 | 展示内容 |
|---|---|---|
| 生成 | [Terrain/102_TerrainGeneration.png](Screenshots/Terrain/102_TerrainGeneration.png) | `PCG_Island` 图表，含 `C5IslandGenerator` 与海岛形状参数面板 |
| 网格 | [ChunkMesh/103_ChunkMesh.png](Screenshots/ChunkMesh/103_ChunkMesh.png) | 阶梯状体素地形以及草/土/沙表面条带的特写 |
| PCG 图表 | [PCG/104_PCGGraph.png](Screenshots/PCG/104_PCGGraph.png) | `PCG VOX006 Query`：Create Points → Terrain Query → Output |
| 查询结果 | [PCG/105_PCGQueryResults.png](Screenshots/PCG/105_PCGQueryResults.png) | Output Log，含三个测试点与 `VOX006 PCG PASS` |

## 截取说明

- 103 为完整编辑器窗口截图，尺寸 2578 × 1458。
- 102 是 `PCG_Island` 图表窗口的 2560 × 1000 裁剪图。该裁剪移除了 Details 面板中一条本地固定高度场路径；未改动任何图表节点。
- 104 是 PCG 图表资产编辑器的 1474 × 1026 窗口截图。图表按创作原样展示；`Input` 节点存在但未连接。
- 105 是从完整编辑器截图中裁出的 Output Log 面板，尺寸 2000 × 364。裁剪移除了视口及任何第三方水体画面，同时保留三行查询结果与 `VOX006 PCG PASS`。该图通过运行 `VoxelIsles.VOX006.QueryGraph` 并在 Output Log 中按 `LogVOX006Graph` 过滤生成。
- 部分视口截图中可见红色的 PCG 体积边界。它们是编辑器调试可视元素，而非场景几何体。
- 编辑器 UI 为中文界面。资产名与节点名保持英文。

## 第三方视觉依赖

早期总览与海洋截图展示了由 Unreal-Mineprep 派生的水体材质，其再分发条款尚未明确。这些图像**不**属于当前公开展示。其余四张截图均不包含该材质。海洋 C++ 模块及其参数/查询文档仍然保留；参见 [05 · 海洋系统](../Modules/05_OceanSystem.zh-CN.md) 与 [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.zh-CN.md)。
