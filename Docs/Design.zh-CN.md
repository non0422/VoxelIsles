[English](Design.md) · [简体中文](Design.zh-CN.md) · [VoxelIsles](../README.zh-CN.md)

# 从种子到海岸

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

箭头表示数据依赖。PCG 负责编排，原生地形注册表让高度查询与渲染网格分离。仅凭保存的实例数量无法判断空间索引是否有效。

## 01  减少几何提交

带种子的生成器采样五层三次插值的值噪声网格。域扭曲打破径向轮廓，海岸衰减与海湾共同决定柱体入海位置。独立网格计算可并行，随机数消费顺序固定。每格只记录柱顶，因此无法直接表达悬挑和洞穴。

```text
     height / material          exposed top rectangles
     4G  4G  4G  3S             +-----------+---+
     4G  4G  4G  3S       ->    |  grass    | S |
     3S  3S  3S  3S             +-----------+---+
                                |      sand     |
                                +---------------+
```

示意：等高、同材质且 UV 可平铺的顶面才能合并。剔除内部面，侧壁保留逐层台阶。双材质块若首节立即烹制碰撞，会额外处理一次不完整网格。首节先延迟烹制，设好其碰撞标志，再由第二节统一提交。逐行有序发布限制临时缓冲规模。

[Heightfield](../Source/Voxellsles/Terrain/IslandHeightfield.cpp) · [Mesh](../Source/Voxellsles/Terrain/IslandChunkMesh.cpp) · [Registry](../Source/Voxellsles/Terrain/IslandTerrainData.cpp) · [PCG query](../Source/Voxellsles/Terrain/PCGTerrainQuery.cpp)

## 02  有顺序的生态放置

![PCG · historical graph](Media/pcg.png)

_开发期地形图截图。现行图资产： [Island](../Content/VoxelIsles/PCG/PCG_Island.uasset) · [Forest / Rock / GroundCover](../Content/VoxelIsles/WorldDecoration)_

候选点 → 地形采样 → 干地支撑 → 局部占用 → 实例。共享的 5 米空间哈希缩小近邻搜索范围。中心和四个支撑点复用同一批次的水位，排除局部浸水的落点。

1. **[Forest](../Source/Voxellsles/WorldDecoration/PCGWDForestClusterTrees.cpp)** · 先定群落中心与组成，再填充群内树和散生树。树干排斥区与树冠影响分开记录。
2. **[Rock](../Source/Voxellsles/WorldDecoration/WDRockGeneratorActor.cpp)** · 大石先占位，石群与散石依次读取前序占用。
3. **[GroundCover](../Source/Voxellsles/WorldDecoration/PCGWDGroundCover.cpp)** · 装饰、花卉与草丛分别按坡度、沙地权重和障碍影响筛选。按网格与显示配置合批为 ISM，查询记录独立于可见性。

## 03  水体：分离深度与运动

![Single Layer Water](Media/water.png)

```mermaid
flowchart LR
 UV[Flow A B C] --> N[OceanNormalHLSL] --> S[Single Layer Water]
 D[OceanDepthCm] --> B[OceanBaseHLSL] --> S
 F[Foam mask] --> B
 D --> C[OceanCausticHLSL]
 AB[Caustic A + B] --> C --> L[ColorScaleBehindWater]
 L --> S
 A[Absorption + scattering] --> S
```

V10 自定义节点信号示意。高频法线随距离衰减，两次动态焦散采样调制水面后方颜色。关闭焦散后沙块蓝斑仍在，关闭泡沫后消失。因此基础色节点用 `smoothstep(0.5, 0.85, shore)` 在稳定深度项与动态泡沫之间过渡。水下后处理由海洋 Actor 单独更新。

![Sand A/B](Media/sand.png)

_同机位：左为原泡沫遮罩，右为按深度限制动态范围后。_

[HLSL](Evidence/nodes.hlsl) · [V10](../Content/VoxelIsles/Ocean/Materials/M_OceanWater_V10.uasset) · [Texture synthesis](../SourceAssets/Ocean/generate_textures.py) · [Actor](../Source/Voxellsles/Terrain/Ocean/IslandOceanActor.cpp)

## 04  避免每次编辑都全量重建

![Slate Toolkit](Media/toolkit.png)

覆盖键由模块和字段组成。草稿复用几何构建器并跳过碰撞。Update 仅推进失效依赖；任务执行中合并自动与手动请求。PIE 桥接先检查来源再重新绑定。冷启动时等待上游索引，避免多来源时误选 Actor。

[Slate](../Source/Voxellsles/Toolkit.cpp) · [Overrides](../Source/Voxellsles/IslandOverrides.inl) · [Draft](../Source/Voxellsles/IslandDraft.inl) · [PIE](../Source/Voxellsles/IslandPIEBridge.inl) · [Performance](Performance.zh-CN.md)
