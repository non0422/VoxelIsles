[English](04_PCGIntegration.md) | [简体中文](04_PCGIntegration.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [模块 01](01_TerrainGeneration.zh-CN.md) · [02](02_ChunkMesh.zh-CN.md) · [03](03_TerrainDataAPI.zh-CN.md) · [04](04_PCGIntegration.zh-CN.md) · [05](05_OceanSystem.zh-CN.md)

# 04 · PCG 集成

VOX-006 通过自定义的 **Terrain Query** 节点将地形数据注册表连接到 PCG 框架。该节点读取最新的已发布地形快照，并将地形、海岸和水体属性写入点云。查询与生成相互独立：`PCG_Island` 运行 `C5IslandGenerator` 并发布地形，而 `PCG_VOX006_Query` 仅读取已发布快照。查询图不包含生成器节点，无法创建地形；若不存在快照，它会报告无效数据。

![VOX-006 PCG 查询图](../Showcase/Screenshots/PCG/104_PCGGraph.png)

*`PCG VOX006 Query` 图的实际编写形态：Create Points → Terrain Query → Output。Input 节点存在但未连接。*

## 1. 概述

该图有意保持最小化：

```
[Input]            (present, unconnected)

[Create Points] → [Terrain Query] → [Output]
```

- **Input** 作为 PCG 输入节点存在，但**没有连接**进入链路。它不属于实际执行的路径。
- **Create Points** 提供采样位置。其数组在 Details 面板中配置为 7 个元素。
- **Terrain Query** 为每个点查询注册表。
- **Output** 输出带有附加属性的结果点云。

## 2. 核心实现

`UPCGTerrainQuerySettings` 是一个只读消费者。它绝不触发 C5 生成。

### 2.1 数据源

| 设置 | 规则 |
|---|---|
| `TerrainSourceComponent` | 首选；指向发布该快照的 PCG 体积/组件 |
| `TerrainSourceVolume` | 备选体积引用 |
| `OceanSource` | 用于水体属性的 `AIslandOceanActor` |
| `TargetVolumeName` | 旧版；必须保持为 `None`，否则节点报错 |

`TerrainSourceComponent` 和 `TerrainSourceVolume` 互斥。

### 2.2 有效性语义

两个独立的有效性标志防止消费者将缺失数据当作真实数据：

- **`TerrainValid`** — 点位于网格内，且已发布快照。
- **`WaterValid`** — 已绑定海洋源，且其水体数据有效。

当任一为 false 时：

- 数值输出回退为 0（或在适用处为 `NaN`），
- 淹没标志为 false，
- 不返回过期或边缘钳制值。

## 3. 主要功能

| 属性 | 含义 | 单位 |
|---|---|---|
| `Height` | 地形表面高度 | cm |
| `Slope` | 升/降比 | 比值 |
| `Normal` | 表面法线 | 向量 |
| `TerrainType` | 0 = 草/土，1 = 沙 | 枚举 |
| `DistanceToCoast` | 到海岸的距离 | **网格单元** |
| `IsLand` | 陆地掩码 | bool |
| `TerrainVersion` | 已发布快照版本 | int |
| `TerrainValid` | 地形采样有效 | bool |
| `WaterValid` | 水体采样有效 | bool |
| `WaterLevelWorldZ` | 逻辑水面 Z | cm |
| `WaterDepth` | 该点处水深 | cm |
| `IsPointSubmerged` | 点本身低于水面 | bool |
| `IsTerrainSurfaceSubmerged` | 地形表面低于水面 | bool |

尽管旧版引脚标签可能读作米，`Height` 的单位是厘米。`DistanceToCoast` 的单位是单元，而非厘米。

点淹没与表面淹没相互独立：水面以上的点仍可能位于被淹没的地形之上。有效点从同一快照取得全部属性；无效点返回零值和 false 标志，而非看似合理的高度。

## 4. 测试与验证

编辑器中使用的命令：

```
VoxelIsles.VOX006.QueryGraph /Game/HaiDao/Map/HaiDao.HaiDao:PersistentLevel.VOX006Ocean
```

全新编辑器会话，地形版本 1：

- **点 0** — Z 47，水位 48，深度 1768；该点和地形表面均被淹没。
- **点 1** — Z 49，水位 48，深度 1768；点未被淹没，地形表面被淹没。
- **点 2** — Z 47，位于有效采样区域之外；两个有效性标志均为 0，所有数值均为 0。

最后一行：`VOX006 PCG PASS`。

`Version=1` 反映刚准备好的编辑器会话。VOX-009 在反复重新生成后报告版本 11；版本取决于状态，而属性语义不变。

![三点查询结果](../Showcase/Screenshots/PCG/105_PCGQueryResults.png)

*执行 `VoxelIsles.VOX006.QueryGraph` 后真实编辑器的 Output Log：三个测试点以及 `VOX006 PCG PASS`。*

完整查询表见 [Validation Overview](../Testing/ValidationOverview.zh-CN.md)。

## 5. 已知限制

- 该节点在主线程运行且只读。
- 它无法生成地形或修复缺失的快照。
- 编辑器重启后，在查询前运行 `VoxelIsles.VOX006.Prepare`。
- 当前图中 `Input` 节点有意不连接；不要假设存在由输入驱动的点云路径。
- `TargetVolumeName` 是旧版；非 `None` 值会被视为错误。
- `DistanceToCoast` 以网格单元为单位，`Height` 以厘米为单位。
- 展示命令仅断言三个主要点；七个已配置数组条目并未在本文中全部独立验证。

## 6. 参考

| 文件 | 职责 |
|---|---|
| `Source/Voxellsles/Terrain/PCGTerrainQuery.cpp/.h` | Terrain Query 节点实现 |
| `Source/Voxellsles/Terrain/Tests/VOX006TerrainQueryGraph.cpp` | 执行三点验证的控制台命令 |
| `Content/VoxelIsles/Tests/VOX006/PCG_VOX006_Query.uasset` | 查询图 |
| `Content/VoxelIsles/PCG/PCG_Island.uasset` | 生成图 |
| `Content/VoxelIsles/Tests/VOX007/BP_VOX007Probe.uasset` | 用于 26 行回归的蓝图探针 |

相关文档：[Validation Overview](../Testing/ValidationOverview.zh-CN.md) · [地形生成](01_TerrainGeneration.zh-CN.md) · [地形数据 API](03_TerrainDataAPI.zh-CN.md) · [海洋系统](05_OceanSystem.zh-CN.md)
