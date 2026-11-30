[English](SystemArchitecture.md) | [简体中文](SystemArchitecture.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [系统架构](SystemArchitecture.zh-CN.md) · [测试与验证](../Testing/ValidationOverview.zh-CN.md)

# 系统架构

VoxelIsles 围绕一条规则组织：**地形只生成一次，并以不可变快照的形式发布；其他一切只读取它。** 这样可以避免生成、网格化、查询与渲染各自重复实现 C5 算法，或彼此漂移失步。

## 1. 概述

模块地图展示了从生成到使用方的流程；层表将各区域映射到其文件与职责。

```mermaid
flowchart TB
    subgraph Generation
        A[PCGVolume1<br/>PCG_Island] --> B[C5IslandGenerator]
        B --> C[FIslandHeightfield]
        C --> D[Surface extraction]
    end

    subgraph Mesh
        D --> E[IslandChunkMesh]
        E --> F[ProceduralMeshComponent chunks]
    end

    subgraph Data
        C --> G[FIslandTerrainRegistry]
        G --> H[FIslandTerrainDataProvider<br/>immutable snapshot]
    end

    subgraph Consumers
        H --> I[Terrain Query PCG node]
        H --> J[AIslandOceanActor]
        H --> K[Blueprint API]
    end

    I --> L[Height / Slope / Water / Validity]
    J --> M[Water level / depth / submersion]
```

| 层 | 文件 | 职责 |
|---|---|---|
| 生成 | `IslandHeightfield.*`, `PCGIslandGenerator.*` | C5 噪声、岛屿塑形、高度场、体素提取 |
| 网格化 | `IslandChunkMesh.*` | 隐藏面分块、材质、碰撞、预览网格 |
| 数据 | `IslandTerrainData.*` | 签名、设置、注册表、提供者、脏状态 |
| PCG 查询 | `PCGTerrainQuery.*` | 只读属性采样 |
| 海洋 | `Ocean/IslandOceanActor.*`, `IslandOcean.*` | 表面放置、水体数学、查询 |
| 引导/测试 | `IslandBootstrap.cpp`, `Terrain/Tests/*` | 控制台命令、地图设置、验证测试装置 |

## 2. 核心实现

### 生成 → 发布时序

```mermaid
sequenceDiagram
    participant PCG as PCG Graph
    participant Gen as C5IslandGenerator
    participant Reg as Terrain Registry
    participant Mesh as Chunk Mesher
    participant Ocean as Ocean Actor
    participant Query as Terrain Query

    PCG->>Gen: Execute generation
    Gen->>Gen: Build C5 heightfield
    Gen->>Mesh: Extract surface + build chunks
    Gen->>Reg: Stage pending snapshot
    PCG->>Reg: OnPCGGraphGenerated
    Reg->>Reg: Validate + publish, version++
    Reg-->>Ocean: OnTerrainDataPublished
    Reg-->>Query: Current snapshot available
    Ocean->>Ocean: Reposition surface
    Query->>Query: Sample attributes
```

失败或被取消的生成不会进入发布阶段。之前的快照保持为当前快照。`Cleanup` 会使快照失效，此后查询返回无效数据。

### 注册表契约

#### 状态

| 状态 | 含义 |
|---|---|
| `Clean` | 图参数与已发布的快照一致 |
| `Dirty` | 参数已改变；快照已过期 |
| `Unknown` | 无快照、存在多个生成器、图无法解析，或已清理 |

#### 版本管理

- 版本号仅在成功发布时递增。
- 使用方可以在重新生成前后比较 `TerrainVersion`。
- 查询永远不会递增版本号。
- PIE 会生成自己的快照；它不与编辑器共享快照。

#### 失败模型

不存在静默的边界钳制。越界、缺少快照或未绑定海洋源会产生：

- `TerrainValid = false`、`WaterValid = false`，
- 数值输出为 0/NaN，
- 浸没标志为 false。

这是刻意设计的：游戏系统必须能够区分“海平面为 0”与“没有数据”。

### 地形查询路径

`UPCGTerrainQuerySettings` 读取提供者，并把属性写入点云：

```
Create Points → Terrain Query → Output
```

`Input` 节点存在于图中，但未连接。该节点在主线程运行且为只读；它从不调用生成器。

查询暴露 13 个属性，包括高度、坡度、法线、地形类型、海岸距离、版本、地形/水体有效性、水位、深度，以及两个浸没标志。参见 [04 · PCG 集成](../Modules/04_PCGIntegration.zh-CN.md)。

### 海洋路径

`AIslandOceanActor`：

1. 解析 `TerrainSource`（`APCGVolume*`）。
2. 读取已发布的快照与海平面。
3. 计算 `WaterLevelWorldZ = TerrainSeaLevelWorldZ + WaterLevelOffsetCm`。
4. 定位/缩放 `OceanSurface` 平面。
5. 以解析方式回答深度/浸没查询。
6. 在注册表事件发生时重新定位；没有逐帧 tick。

水体材质是外部的。C++ actor 负责放置与查询，不负责着色。

### 设计决策

| 决策 | 原因 | 代价 |
|---|---|---|
| 采用 PCG 节点而非独立 actor | 原生的图重新生成与脏状态跟踪 | 受 PCG 执行生命周期约束 |
| 不可变快照 | 安全共享，无需每次查询重新计算 | 完整高度场常驻内存 |
| 隐藏面提取 | 相比完整立方体大幅减少三角形 | 网格器与接缝处理更复杂 |
| 32 块分块 | 平衡绘制调用与重建粒度 | 默认岛屿产生 161 个组件 |
| 主线程查询 | 简单且确定 | 不适合繁重的工作线程采样 |
| 解析式水体查询 | 无物理体积或重叠开销 | 若 `RenderOffsetCm` 使用不当，水体着色器与逻辑可能产生偏差 |

## 3. 主要功能

### 坐标与单位

| 量 | 约定 |
|---|---|
| 高度 | 厘米，在高度场中为 `int16` |
| 网格单元 | 默认 100 cm |
| 分块 | 32 × 32 块 |
| 海岸距离 | 网格单元 |
| 水位 | 世界 Z 坐标，单位 cm |
| 水深 | cm，在 0 处钳制 |
| 坡度 | 上升量/水平距离（rise/run） |
| 地形类型 | 0 草地/泥土，1 沙地 |

这些约定在 API 文档中反复出现，因为混用厘米、米和网格单元是最常见的集成错误。

### 生命周期与所有权

- 注册表拥有已发布的快照。
- 高度场在发布后不可变；读取方不加锁。
- 分块由 `UIslandManagedChunkList` 拥有；`Release` 在销毁前清除 section/碰撞。
- 海洋 actor 拥有一个网格组件和一个动态材质实例；同步时复用它们。
- 查询节点不拥有任何地形数据；它从提供者采样。
- 编辑器控制台命令仅在 `WITH_EDITOR` 下可用；运行时并不依赖它们。

## 4. 测试与验证

上述契约——注册表状态、版本语义、失败模型、查询路径与海洋路径——已由 VOX-009 验证。参见 [验证概览](../Testing/ValidationOverview.zh-CN.md)。

## 5. 已知限制

- 地形管线受 PCG 执行生命周期约束。
- 完整高度场常驻内存。
- 查询仅在主线程运行，不适合繁重的工作线程采样。
- 水体着色是外部的；C++ actor 负责放置与查询，不负责着色。
- 不存在静默钳制：使用方必须检查 `TerrainValid` / `WaterValid`，而不能把 0/NaN 当作真实数据。
- 隐藏面提取把接缝处理复杂度转移到网格器中。
- 公开场景并非完整的视觉还原：关卡引用了被排除的水体材质，导入模型也未包含在内。地形生成、分块网格化、注册表与 PCG 查询仍可审查并可构建。

### 公共仓库边界

本仓库包含自研代码与内容。以下内容被刻意置于边界之外：

- Mineprep 水体资产与 `MI_HaiDao_Water`，
- 导入的 `SM_Block_Cube_12T` 模型，
- 引擎二进制/内容，
- 内部测试证据与本地路径。

## 6. 参考

- [地形生成](../Modules/01_TerrainGeneration.zh-CN.md)
- [分块网格](../Modules/02_ChunkMesh.zh-CN.md)
- [地形数据 API](../Modules/03_TerrainDataAPI.zh-CN.md)
- [PCG 集成](../Modules/04_PCGIntegration.zh-CN.md)
- [海洋系统](../Modules/05_OceanSystem.zh-CN.md)
- [验证概览](../Testing/ValidationOverview.zh-CN.md)
