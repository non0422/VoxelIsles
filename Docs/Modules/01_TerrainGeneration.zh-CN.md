[English](01_TerrainGeneration.md) | [简体中文](01_TerrainGeneration.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [模块 01](01_TerrainGeneration.zh-CN.md) · [02](02_ChunkMesh.zh-CN.md) · [03](03_TerrainDataAPI.zh-CN.md) · [04](04_PCGIntegration.zh-CN.md) · [05](05_OceanSystem.zh-CN.md)

# 01 · 地形生成

地形生成器从单一随机种子生成一个确定性的 512 × 512 m 体素岛屿。它以自定义 PCG 节点（`C5IslandGenerator`）实现，底层由 `FIslandHeightfield` 和 `FC5GenerationParams` 支撑；它不依赖引擎的 Landscape 系统。

![地形生成设置](../Showcase/Screenshots/Terrain/102_TerrainGeneration.png)

*`PCG_Island` 图在真实 UE 5.8 编辑器中的样子。`C5IslandGenerator` 暴露种子、噪声、高度、形状和网格化参数；右侧面板显示用于默认生成的岛屿形状数值。*

## 1. 设计目标

- **确定性：** 相同的 `FIslandTerrainSignature` 始终产生相同的高度场。
- **参数化：** 岛屿形状、高度、海岸粗糙度和沙滩阈值由美术控制。
- **PCG 原生：** 生成在 PCG 图内运行，因此参与常规的 PCG 重新生成和脏标记跟踪。
- **基于快照：** 生成只发布一次不可变的高度场；消费者绝不重新运行 C5。
- **体素就绪：** 高度场直接转换为整数表面列，用于隐藏面网格化。

## 2. 坐标模型

| 概念 | 值 |
|---|---|
| 网格尺寸 | 512 × 512 单元格（默认） |
| 单元格尺寸 | 100 cm（1 m） |
| 世界范围 | 51,200 × 51,200 cm（512 × 512 m） |
| 高度存储 | `int16` 厘米 |
| 高度范围 | 取整前裁剪至 [−16 m, 96 m] |
| 默认海平面 | 0 m（相对于体积） |
| 默认沙滩阈值 | 3 m |

生成器产生一个整数高度网格。高度 `H` 表示地形表面位于相对于网格原点的 `H` 厘米处。负值表示水下柱；它们保留在高度场中，但不产生实体体素。

## 3. C5 算法

C5 参考实现是一个分层值噪声岛屿。C++ 版本沿用相同结构，但使用不同的 RNG/插值后端。

### 3.1 基础噪声

1. 在波长 **160、80、40、20 和 10 m** 处采样**五个值噪声八度**。
2. 每个八度使用三次插值（参考实现中为 `map_coordinates(order=3)`）、边界反射，并钳制到 [−1, 1]。
3. 在应用岛屿轮廓之前，施加**两次域扭曲噪声**（160 m 和 80 m，共四次独立噪声调用）以扭曲采样坐标。

### 3.2 岛屿轮廓

4. 从岛屿中心构建**径向衰减轮廓**。
5. 添加**角度扰动**，使海岸线不呈圆形。
6. 应用**海湾切割**和**边缘衰减**以形成内湾，并让岛屿远离网格边界。
7. 仅保留**最大的 4 连通陆地区域**；小的分离岛屿被移除。
8. 在陆地掩码上计算 **2D 欧几里得距离变换**；结果即查询所用的海岸距离场（以网格单元存储）。

### 3.3 起伏

9. 在海湾旋转后的 `u/v` 空间中，叠加：
   - 山脊噪声（ridge noise），
   - 山麓噪声（foothill noise），
   - 两个丘陵分量，
   - 低地噪声。
10. 将起伏乘以岛屿掩码和面向美术的强度参数。
11. 应用一次**高斯平滑**，`sigma = 1.5`（截断 4，半径 6）。
12. 裁剪到 `[−16 m, HeightCap]`，然后用 `rint` 取整并以 `int16` 存储。

## 4. 参数

`FC5GenerationParams` / `UPCGIslandGeneratorSettings` 暴露：

| 参数 | 默认值 | 作用 |
|---|---:|---|
| `IslandSeed` | 24680 | 选择确定性的噪声场 |
| `HeightCap` | 96 m | 存储前的上限钳制 |
| `HeightScale` | 1.0 | 乘以起伏高度 |
| `NoiseScale` | 1.0 | 缩放基础噪声波长（0.25–4.0） |
| `MountainStrength` | 1.0 | 山脊/山地贡献 |
| `HillStrength` | 1.0 | 丘陵贡献 |
| `LowlandHeight` | 1.0 | 低地基底贡献 |
| `TerrainSmoothness` | 1.5 | 高斯平滑 sigma |
| `CoastRoughness` | 1.0 | 海岸线角度扰动 |
| `IslandFalloff` | 1.0 | 径向衰减强度 |
| `BeachHeightThreshold` | 3 m | 沙/草边界 |
| `SeaLevel` | 0 m | 水体查询的参考水位 |
| `BlockSizeCm` | 100 cm | 体素边长 |
| `ChunkSizeBlocks` | 32 | 区块宽度（以块计） |
| `bUseHiddenFaceChunks` | true | 隐藏面提取 vs. 预览表面 |
| `bPreviewMode` | false | 单表面预览网格 |
| `bGenerateCollision` | true | 运行时区块的碰撞 |

PCG 节点还接受固定高度场（`bUseFixedHeightfield`、`FixedHeightfieldPath`、`FixedHeightfieldSize`），用于与参考数据进行可复现的对比。

## 5. 参考一致性

动态 C++ 生成器曾针对种子 24680 与本地 NumPy/SciPy 参考实现进行对比：

| 指标 | 值 |
|---|---:|
| 网格 | 512 × 512 |
| 高度采样数 | 262,144 |
| 陆地列数 | 134,483 |
| 陆地表面立方体数 | 135,175 |
| 草立方体数 | 122,253 |
| 沙立方体数 | 12,922 |
| 连通陆地区域数 | 1 |
| 最大高度 | 85 m |
| 最小高度 | −16 m |
| 平均绝对差 | 5.648 m |
| RMS 差 | 8.262 m |
| 最大绝对差 | 38 m |

C++ 实现使用 **SplitMix64 + Catmull-Rom** 插值，而参考实现使用 **NumPy PCG64 + SciPy 三次样条**。因此两者输出并非逐位一致。该差异已于 2026-11-27 评审并接受；项目不声称逐字节一致。

在 C++ 实现内部仍保证确定性：相同签名始终产生相同输出。

## 6. 从高度场到体素

生成器不输出高度图网格。它将每一列转换为一组实体体素：

```
A    = max(0, H)
M    = min(max(0, H_neighbour)) for the four neighbours   (out of range = 0)
Kmin = max(0, min(A - 1, M))
emit k in [Kmin, A)
```

- `A <= 0` 的列不输出任何体素（没有水下底面）。
- 该规则保证每个陆地列至少有一个表面体素，并在最低邻列处停止，从而在网格化前移除大部分内部面。
- 当 `k + 1 <= BeachHeightThreshold` 时块类型为 **Sand**，否则为 **GrassDirt**。
- 输出的总点数 = `Σ max(1, A − M)`。

随后提取的体素被拆分为区块；参见 [02 · 区块网格](02_ChunkMesh.zh-CN.md)。

## 7. 发布输出

对于默认的 512 m 岛屿，生成会产出：

| 指标 | 值 |
|---|---:|
| 区块 | 161 |
| 四边形 | 347,358 |
| 三角形 | 694,716 |
| 高度场生成 | ≈0.17 s |
| 表面提取 | ≈0.18 s |
| 首次完整生成 | ≈2.98 s |
| 预热完整生成 | ≈1.86 s |

这些是项目验收运行在单台机器上的测量结果；它们并非通用基准。

生成完成后，节点将高度场、设置、版本和海岸距离数据写入 `FIslandTerrainRegistry`。发布（Publishing）正是让数据对 PCG 查询节点和海洋 Actor 可见的步骤。

## 8. 相关文件

| 文件 | 职责 |
|---|---|
| `Source/Voxellsles/Terrain/IslandHeightfield.cpp/.h` | 高度场存储、C5 生成、表面提取 |
| `Source/Voxellsles/Terrain/PCGIslandGenerator.cpp/.h` | `C5IslandGenerator` PCG 节点 |
| `Source/Voxellsles/Terrain/IslandTerrainData.cpp/.h` | 设置、签名、注册表 |
| `Content/VoxelIsles/PCG/PCG_Island.uasset` | 主生成图 |

## 9. 限制

- C++ 与参考实现结构等价，但数值并不完全相同。
- 生成器在 CPU 侧运行，并在 PCG 执行期间于主线程上运行。
- 负值水下柱会被存储但不参与网格化；不存在水下地形表面。
- 固定高度场路径用于验证，而非外部数据的运行时流式加载。
- 非常大的网格尺寸会线性增加生成和提取时间；项目仅验证了 256 m 和 512 m 配置。
