[English](03_TerrainDataAPI.md) | [简体中文](03_TerrainDataAPI.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [模块 01](01_TerrainGeneration.zh-CN.md) · [02](02_ChunkMesh.zh-CN.md) · [03](03_TerrainDataAPI.zh-CN.md) · [04](04_PCGIntegration.zh-CN.md) · [05](05_OceanSystem.zh-CN.md)

# 03 · 地形数据 API

## 1. 概述

地形数据层是生成过程与所有地形消费者之间的契约。它拥有不可变的高度场快照、版本计数器、脏状态，以及供 C++、蓝图、PCG 和海洋 Actor 使用的查询函数。

### 1.1 模块边界

| 单元 | 职责 | 可见性 |
|---|---|---|
| `FIslandTerrainDataProvider` | 只读快照 + 查询函数 | C++ 内部 |
| `FIslandTerrainRegistry` | 暂存/发布快照、脏状态、订阅者 | C++ 内部 |
| `AIslandOceanActor` | 面向蓝图的水体查询与事件 | 公开蓝图 API |
| `UPCGTerrainQuerySettings` | 读取注册表的 PCG 节点 | 公开 PCG 节点 |
| `IslandBootstrap.cpp` | 控制台命令与地图设置 | 仅编辑器（`WITH_EDITOR`） |
| `BP_VoxelOcean` | 蓝图子类/包装器 | 项目内容 |

注册表从不依赖海洋 Actor 或 PCG 查询节点。依赖关系向内指向：消费者查询注册表；注册表不知道谁在监听。

### 1.2 快照模型

一个快照包含：

- `FIslandHeightfield`，
- 其 `FIslandTerrainSettings`，
- 生成它的确切 `FIslandTerrainSignature`，
- 单调递增的**版本号**，
- 海岸距离场（惰性计算）。

快照不可变。查询绝不修改高度场，也不触发生成。

### 1.3 脏状态

| 状态 | 含义 |
|---|---|
| `Clean` | 当前图参数与已发布快照匹配 |
| `Dirty` | 参数不同；快照已过期 |
| `Unknown` | 无快照、多个启用的生成器节点、图无法解析，或清理之后 |

PIE 生成自己的快照；它不复用编辑器的快照。

`Cleanup` 使快照失效。清理后，查询返回 `false`/`0`，而不是看似合理的过期值。

## 2. 核心实现

### 2.1 提供者查询表面

`FIslandTerrainDataProvider` 暴露：

| 函数 | 单位 / 结果 |
|---|---|
| `GetVersion()` | 已发布快照版本 |
| `GetHeightfield()` / `GetSharedHeightfield()` | 高度数据 |
| `GetSettings()` | 生成设置 |
| `WorldToGrid()` / `GridToWorld()` | 坐标转换 |
| `GetTerrainBounds()` | 世界空间边界 |
| `IsLand()` | 陆地掩码测试 |
| `GetHeightAtLocation()` | 最近网格高度，cm |
| `GetSlopeAtLocation()` | 升/降比（rise/run） |
| `GetNormalAtLocation()` | 表面法线 |
| `GetTerrainType()` | 0 = 草/土，1 = 沙 |
| `GetDistanceToCoast()` | **网格单元**，惰性 EDT |
| `GetSeaLevelCm()` / `GetSeaLevelWorldZ()` | 海平面 |
| `GetBeachHeightThreshold()` | 沙/草阈值 |
| `GetIslandSeed()` | 种子 |
| `GetGridSize()` | 网格尺寸 |
| `GetGridMinWorld()` | 网格的世界原点 |
| `GetBlockSizeCm()` | 体素尺寸 |
| `IsInsideGrid()` | 边界检查 |

**坐标语义：**

- 高度以 `int16` 厘米存储。
- `GetHeightAtLocation` 使用最近网格采样；它不做双线性插值。
- 坡度为相邻采样之间的 `rise / run`。
- 海岸距离以单元为单位；乘以 `BlockSizeCm` 得到厘米。
- 越界查询返回 `false` 和无效的数值输出，而不是钳制到边缘。

### 2.2 生成 → 发布

```
PCGVolume generation
    → C5IslandGenerator builds heightfield
    → Registry.Stage(pending snapshot)
    → PCG OnPCGGraphGenerated
    → Registry.Generated publishes snapshot, ++version, broadcasts
    → ocean repositions / PCG query reads new data
```

`Stage` 仅记录一个待发布快照。失败或被取消的生成不得发布；先前的快照保持为当前快照。版本号仅在成功发布时递增。

### 2.3 线程与生命周期

- 生成和发布在游戏线程上的 PCG 执行期间发生。
- 查询是同步的，且在主线程。
- 共享高度场在发布后不可变，因此读取者无需加锁。
- 新一次生成会在注册表边界原子地替换快照。
- `Cleanup` 使快照失效并广播失效；现有消费者必须处理无效状态。

## 3. 主要功能

### 3.1 PCG 查询节点

`UPCGTerrainQuerySettings` 是一个只读 PCG 节点。

输入：

- `TerrainSourceComponent` **或** `TerrainSourceVolume`（互斥），
- `OceanSource`，
- 旧版 `TargetVolumeName`（必须保持为 `None`）。

输出：

`Height`, `Slope`, `Normal`, `TerrainType`, `DistanceToCoast`, `IsLand`, `TerrainVersion`, `TerrainValid`, `WaterValid`, `WaterLevelWorldZ`, `WaterDepth`, `IsPointSubmerged`, `IsTerrainSurfaceSubmerged`。

执行规则：

- 在主线程运行。
- 读取当前已发布的快照。
- 绝不调用 `GenerateC5`。
- 数据缺失/无效时，有效性标志为 false，数值输出回退为 0/NaN。

### 3.2 蓝图 / 海洋访问

`AIslandOceanActor` 是运行时水体/地形查询的唯一公开蓝图入口。它包装提供者并暴露：

- `GetTerrainSourceComponent` / `SetTerrainSourceComponent`
- `GetTerrainState`（版本 + 状态）
- `GetTerrainFrame`
- `QueryTerrain`
- `GetWaterLevelWorldZ` / `SetWaterLevelWorldZ`
- `QueryWater`
- `GetWaterDepthAtXY`
- `IsWorldPositionSubmerged`
- `IsTerrainSurfaceSubmergedAtXY`
- `IsOceanValid`
- `GetOceanBounds`

事件：

- `OnTerrainDataPublished`
- `OnTerrainDataChanged`
- `OnTerrainDataInvalidated`
- `OnWaterLevelChanged`
- `OnOceanChanged`

失败语义保持一致：false 或 `NaN`，绝不伪造成功。该 Actor 没有逐帧 tick；它通过注册表事件重新定位。

### 3.3 API 边界上的水体

水体是相对于地形网格定义的，而不是绝对的世界常量。水体公式由 [05 · 海洋系统](05_OceanSystem.zh-CN.md) 负责；本文档仅说明这些结果值如何对外暴露。

- `WaterLevelOffsetCm` 是**偏移量**，不是绝对 Z。
- `RenderOffsetCm` 仅移动渲染表面；它不改变逻辑水体查询。
- `MaxDepthCm` 仅影响材质着色。
- 在 `HaiDao` 中，海平面为 **−120 cm**，海洋实例偏移为 **168 cm**，因此逻辑水位 Z = **48 cm**。
- 一个点可以位于水面之上，而其下方地形表面被淹没；这些是相互独立的输出。

## 4. 测试与验证

- 输出仅反映已发布的快照；任何查询都不会触发生成，也不会返回待发布快照的数据。
- 当对应数据缺失或无效时，`TerrainValid` 与 `WaterValid` 为 false，数值输出随后回退为 `0`/`NaN`。
- 越界查询返回 `false` 和无效的数值输出，而不是钳制到边缘。
- `Cleanup` 之后，查询返回 `false`/`0`，而不是看似合理的过期值。
- 蓝图与海洋查询在失败时返回 `false` 或 `NaN`，绝不伪造成功。
- `Clean → Dirty → Clean` 转换已在 VOX-006/VOX-009 期间的编辑器和 PIE 中验证。
- [04 · PCG 集成](04_PCGIntegration.zh-CN.md) 记录了该查询节点的真实三点结果。

共享的验证流程与证据见 [验证总览](../Testing/ValidationOverview.zh-CN.md)。

## 5. 已知限制

- 查询不会触发生成；调用方必须确保快照存在。
- 编辑器重启后，运行 `VoxelIsles.VOX006.Prepare` 或重新生成 PCG 体积。
- `TerrainSource` 是 `EditInstanceOnly`；它不是类默认属性。
- 多个启用的生成器节点会产生 `Dirty = Unknown`。
- `SetTerrainSourceComponent` 会清除先前的源，需要重新同步。
- 该 API 仅限主线程；它并非为工作线程地形采样而设计。
- 没有持久化层；快照是运行时/编辑器会话状态。

## 6. 参考

| 文件 | 职责 |
|---|---|
| `Source/Voxellsles/Terrain/IslandTerrainData.cpp/.h` | 提供者、注册表、签名、脏状态 |
| `Source/Voxellsles/Terrain/PCGTerrainQuery.cpp/.h` | PCG 查询节点 |
| `Source/Voxellsles/Terrain/Ocean/IslandOceanActor.cpp/.h` | 面向蓝图的包装器 |
| `Docs/Interfaces/`（私有工作项目） | 原始接口笔记；不包含在公共仓库中 |

- [04 · PCG 集成](04_PCGIntegration.zh-CN.md)
- [05 · 海洋系统](05_OceanSystem.zh-CN.md)
- [验证总览](../Testing/ValidationOverview.zh-CN.md)
