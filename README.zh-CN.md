[English](README.md) · [简体中文](README.zh-CN.md)

# VoxelIsles

**Unreal Engine 5.8.4 · C++ · PCG · HLSL · Slate**

用于创作体素岛屿与生态环境的模块化工具集。在 Slate 面板中塑造地形、设定水位，PCG 依据同一份高度场布置树木、岩石与地被。

**[↓ 下载 Win64 成品](https://github.com/non0422/VoxelIsles/releases/tag/v1.0.0)**  ·  [技术拆解](Docs/Design.zh-CN.md)  ·  [性能实测](Docs/Performance.zh-CN.md)

## 实机效果 · HaiDao

![HaiDao · Forest](Docs/Media/forest.png)

| 编辑器 · 岛形 | 编辑器 · 岩石分布 |
|---|---|
| ![Island](Docs/Media/island.png) | ![Rocks](Docs/Media/rocks.png) |
| **成品 · 海岸** | **成品 · 林下地表** |
| ![Coast](Docs/Media/coast.png) | ![Inland](Docs/Media/inland.png) |

## 核心功能

| 模块 | 创作控制 | 输出 |
|---|---|---|
| Terrain | 种子、高度、噪声尺度 | 带碰撞的阶梯式分块网格 |
| Ocean | 水位、波浪、清澈度 | 单层水体、岸边泡沫与水下效果 |
| Forest + Rock | 资源组合、密度、缩放 | 群落、散生实例与占用数据 |
| Ground Cover | 草丛、花卉与装饰物 | 适应地表条件的实例化网格 |

## VoxelIsles Toolkit

先以无碰撞草稿预览岛形，再逐项覆盖参数，仅更新失效层。生成期间的手动与自动请求合并处理，便于连续调参。

| Overview | Terrain |
|---|---|
| ![Overview](Docs/Media/overview.png) | ![Terrain](Docs/Media/terrain.png) |

## 系统架构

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

C++ 将地形采样数据与可见网格分开发布。每层生态读取上游放置记录，发布自身结果后再推进下一层。

## 技术亮点

- **[Chunk mesh](Source/Voxellsles/Terrain/IslandChunkMesh.cpp)** · 合并可平铺顶面，保留阶梯侧壁。双材质分块等两节就绪后只提交一次碰撞。
- **[PCG](Source/Voxellsles/WorldDecoration/Common/WDSpatial.h)** · 空间哈希缩小近邻检查范围，根部排斥与树冠影响分别约束地被分布。
- **[HLSL](Docs/Evidence/nodes.hlsl)** · 按深度限制动态泡沫，保留焦散与水下沙地细节。

## 性能成果

| 场景 | 结果 |
|---|---|
| [Chaos](Docs/Evidence/geometry.txt) | 每次重建碰撞烹制 299 → 161 次（−46%）；164,864 条射线零错误 |
| [Generate All](Docs/Evidence/generation.csv) | 首次 888 ms · 随后五次中位数 494 ms |
| [Win64 Shipping](Docs/Evidence/results.txt) | 平均 113.78 FPS · 1% Low 81.78 FPS |

Shipping：RTX 4060 Laptop，1280 × 720，后台窗口出生点视角。 [测量方法与限制](Docs/Performance.zh-CN.md)

## 快速开始

1. **Windows x64** · 下载 Release 中的成品 ZIP，按 SHA256SUMS.txt 校验，完整解压并运行 `Voxellsles.exe`。使用支持 DX12 / SM6 的显卡。成品进入 HaiDao；创作面板仅在编辑器中提供。
2. **UE 5.8.4** · 克隆仓库。安装 Visual Studio 2022 的“使用 C++ 的游戏开发”工作负载及 Windows SDK。右键 `Voxellsles.uproject` 生成工程文件，以 Development Editor / Win64 构建 `VoxellslesEditor`，再打开工程。保留描述文件列出的插件。
3. **`/Game/HaiDao/Map/HaiDao`** · 在编辑器控制台执行 `VoxelIsles.Toolkit`。冷启动先用 **Generate All**，再进入 PIE。关闭自动更新后可覆盖地形种子并点击 **Update**，待地被生成完毕后对比。

## 文档导航

- [Design](Docs/Design.zh-CN.md) — 地形算法、生态放置、着色器与编辑流程
- [Performance](Docs/Performance.zh-CN.md) — 跟踪对照、帧数据与已知问题
- [资源来源与授权](THIRD_PARTY_NOTICES.zh-CN.md) — 依赖、许可与资产来源
