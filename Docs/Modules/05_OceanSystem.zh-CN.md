[English](05_OceanSystem.md) | [简体中文](05_OceanSystem.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [模块 01](01_TerrainGeneration.zh-CN.md) · [02](02_ChunkMesh.zh-CN.md) · [03](03_TerrainDataAPI.zh-CN.md) · [04](04_PCGIntegration.zh-CN.md) · [05](05_OceanSystem.zh-CN.md)

# 05 · 海洋系统

海洋系统是一个自定义 C++ Actor，它将一个大型水面放置在地形的水位处，并向蓝图和 PCG 暴露水体查询。它有意与地形生成器分离：海洋读取已发布的地形快照，绝不生成地形。

![海洋 Actor 与水体参数](../Showcase/Screenshots/Ocean/106_OceanSystem.png)

*已选中 `VOX006 Ocean Surface`。Details 面板显示 Water 区域，其中 `Water Level Offset Cm = 168`、水色以及材质实例引用。*

> **依赖说明：** 本截图中显示的水体**材质/着色器**是本地评估的第三方 Unreal-Mineprep 资源。它**不**包含在本仓库中，也不被声称为自主研发成果。只有 C++ Actor、参数管路、水体数学和查询 API 属于 VoxelIsles 的一部分。

> **中文说明：** 截图中的水面 Shader 来自本地评估的第三方 Unreal-Mineprep 资源，**不包含**在本仓库中，也不属于 VoxelIsles 自主研发内容。若需在本地恢复水面显示，请阅读 **[海洋材质配置指南（简体中文）](../Guides/OceanMaterialSetup.zh-CN.md)**：其中说明 Mineprep v0.7-pre1 的下载/安装、如何创建自己的材质实例并指定给 `WaterMaterial`，以及不安装 Mineprep 时的替代方案。该指南不授予任何再分发权。

## 1. Actor 角色

地图中包含若干与水体相关的对象。它们不可互换：

| 对象 | 类型 | 角色 |
|---|---|---|
| `VOX006 Ocean Surface` / `VOX006Ocean` | `AIslandOceanActor`（C++） | **主海洋系统**：平面放置、水位、参数、查询、事件 |
| `BP_VoxelOcean_C_1` | `BP_VoxelOcean`（蓝图） | 项目中单独放置在关卡里的蓝图 Actor；一个包装器/演示，而非 C++ 水体数学实现 |
| `Legacy Ocean (hidden rollback)` | `StaticMeshActor` | 从早期海洋方案保留下来的隐藏回滚对象 |
| `WaterZone_0` | 引擎 Water 插件 Actor | 保留在地图中的引擎水体体积 Actor；与自定义海洋表面查询无关 |

只有 `AIslandOceanActor` 拥有下文描述的 `FOceanParameters`、水位数学和蓝图查询 API。`BP_VoxelOcean` 不应被呈现为水体模拟的来源；其内部实现未针对此公开快照重新审计。

## 2. 表面组成

`AIslandOceanActor` 拥有一个名为 `OceanSurface` 的 `StaticMeshComponent`：

- 网格：`/Engine/BasicShapes/Plane`
- 材质：由可指定的 `WaterMaterial` 属性创建的动态材质实例（最初的本地验证使用 `MI_HaiDao_Water`；公开发行版不硬编码它）
- 缩放：由 `PlaneExtentCm` 驱动（默认 1,000,000 cm）
- 可见性：`bVisible`
- 无逐帧 tick；重新定位在地形/海洋事件时发生

`MI_HaiDao_Water` 已从公共仓库中排除，公共源码也不再硬编码其路径。`WaterMaterial` 是一个 `EditAnywhere` 属性；在指定项目自有材质之前，Actor 报告 `IsOceanValid() == false` 并隐藏表面。Actor 逻辑、水体数学和查询 API 保持完整。

## 3. 水位数学

```
TerrainSeaLevelWorldZ = GridMinWorld.Z + Settings.SeaLevel
WaterLevelWorldZ      = TerrainSeaLevelWorldZ + WaterLevelOffsetCm
RenderSurfaceZ        = WaterLevelWorldZ + RenderOffsetCm
WaterDepthCm          = max(0, WaterLevelWorldZ − TerrainSurfaceWorldZ)
```

要点：

- `WaterLevelOffsetCm` 是**偏移量**，不是绝对世界 Z。
- `RenderOffsetCm` 仅移动渲染表面；逻辑查询使用 `WaterLevelWorldZ`。
- `MaxDepthCm` 是材质着色参数；它不会钳制查询返回的逻辑深度。
- 在 `HaiDao` 中：海平面 = **−120 cm**，偏移 = **168 cm** → 逻辑水位 Z = **48 cm**。
- 海洋表面不是物理体积；淹没是解析计算的。

`FOceanParameters::WaterLevelOffsetCm` 的默认值为 48 cm。该默认值与 `HaiDao` 实例的 168 cm 不同；实例覆盖它，以补偿关卡 −120 cm 的海平面。

## 4. 参数

`FOceanParameters`：

| 参数 | 默认值 | 作用 |
|---|---:|---|
| `WaterLevelOffsetCm` | 48 | 相对于地形海平面的偏移 |
| `RenderOffsetCm` | 0 | 仅视觉的 Z 偏移 |
| `PlaneExtentCm` | 1,000,000 | 表面范围 |
| `bVisible` | true | 表面可见性 |
| `WaterColor` | (0.018, 0.17, 0.29, 1) | 基础颜色 |
| `WaveStrength` | 0.55 | 波浪幅度 |
| `WaveSize` | 300 | 波浪尺度 |
| `FlowSpeed` | 0.1 | 流动动画速度 |
| `MaxDepthCm` | 160 | 着色深度范围 |
| `CausticIntensity` | 3 | 焦散强度 |
| `CausticSize` | 50 | 焦散尺度 |
| `Turbidity` | 0.25 | 水体清澈度 |
| `bOverrideRoughness` | false | 启用粗糙度覆盖 |
| `Roughness` | 0 | 启用时的粗糙度值 |

最后九项是材质参数。它们被应用到动态材质实例；C++ 层本身不实现水体着色。

## 5. 蓝图 API

### 函数

- `GetTerrainSourceComponent` / `SetTerrainSourceComponent`
- `SetOceanParameters`
- `SyncOceanToTerrain`
- `IsOceanValid`
- `GetOceanBounds`
- `GetWaterLevelWorldZ` / `SetWaterLevelWorldZ`
- `QueryWater`
- `GetWaterDepthAtXY`
- `IsWorldPositionSubmerged`
- `IsTerrainSurfaceSubmergedAtXY`
- `GetTerrainState`（版本 + `EIslandOceanTerrainState`）
- `GetTerrainFrame`
- `QueryTerrain`

### 事件

- `OnTerrainDataPublished`
- `OnTerrainDataChanged`
- `OnTerrainDataInvalidated`
- `OnWaterLevelChanged`
- `OnOceanChanged`

失败语义：false 或 `NaN`，绝不伪造成功。越界 XY、无快照或未绑定地形源都会产生无效结果。

## 6. 地形绑定

`TerrainSource` 是一个标记为 `EditInstanceOnly` 的 `APCGVolume*`。Actor 从该体积解析注册表快照，并在发布/变更事件时重新定位表面。

已验证绑定（VOX-009/010 及展示会话）：

```
source = PCGVolume_1
waterZ = 48.00
valid  = 1
legacyHidden = 1
```

`SyncOceanToTerrain` 是幂等的，并复用现有的 Actor、网格和材质实例；它不会在每次更新时生成新表面。

## 7. 材质 A/B 证据

VOX-008 通过 A/B 捕获检验了九个材质参数。九个参数均产生了可测量的变化：

| 参数 | 平均像素差异 | 变化像素 |
|---|---:|---:|
| `WaterColor` | 12.87 | 59.9% |
| `Roughness` | 36.17 | 82.6% |
| `WaveStrength` | 4.92 | 18.1% |
| `WaveSize` | 3.56 | 8.7% |
| `FlowSpeed` | 3.29 | 6.7% |
| `MaxDepthCm` | 3.18 | 6.1% |
| `CausticIntensity` | 3.34 | 7.8% |
| `CausticSize` | 3.64 | 8.9% |
| `Turbidity` | 3.41 | 7.7% |

这验证的是参数管路，而非着色器的作者身份。该着色器仍是第三方依赖。

同一次运行的性能快照：1 个 Actor / 1 个网格 / 1 个材质实例，`GenerateC5` 增量为 0，工作集 5.260 GiB，私有内存 7.764 GiB，GPU 6.16 ms，纹理 1,360 MB。每进程专用 VRAM 无法测量。

## 8. 相关文件

| 文件 | 职责 |
|---|---|
| `Source/Voxellsles/Terrain/Ocean/IslandOceanActor.cpp/.h` | Actor 实现、参数、查询、事件 |
| `Source/Voxellsles/Terrain/IslandOcean.cpp/.h` | 生成/同步/清理的控制台包装器 |
| `Content/VoxelIsles/Ocean/BP_VoxelOcean.uasset` | 蓝图包装器/演示 Actor |
| `Content/HaiDao/Map/HaiDao.umap` | 已放置的海洋实例和关卡设置 |
| `Content/Mineprep/`（已排除） | 第三方材质/纹理源 |
| `Content/HaiDao/MI_HaiDao_Water.uasset`（已排除） | 派生材质实例 |

## 9. 限制

- 公共仓库不包含水体材质；在将材质指定给 `WaterMaterial` 之前，海洋保持隐藏。
- 水体着色器是第三方资源；不要将其归因于 VoxelIsles。
- `TerrainSource` 仅限实例，必须为每个已放置的 Actor 指定。
- 允许重复的海洋 Actor；没有单例强制。
- Actor 不进行 tick；它依赖注册表/海洋事件。
- 若使用不当，`RenderOffsetCm` 会使可视表面与逻辑水体查询不一致。
- 粗糙度覆盖依赖中文材质参数名 `粗糙度`。
- 遗留海洋 Actor 和 `WaterZone_0` 仍保留在地图中。
- VOX-010 之后未重新验证清理/卸载行为。
