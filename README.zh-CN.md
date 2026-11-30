[English](README.md) | [简体中文](README.zh-CN.md)

[← 项目主页](README.zh-CN.md) · [文档导航](Docs/README.zh-CN.md) · [第三方声明](THIRD_PARTY_NOTICES.zh-CN.md)

<div align="center">

# VoxelIsles

**一个基于 Unreal Engine 5.8 构建的程序化体素海岛地形系统**

C++ · PCG · 程序化地形 · 隐藏面区块网格 · 运行时地形查询

</div>

![VoxelIsles 海岛总览](Docs/Showcase/Screenshots/Overview/101_IslandOverview.png)

> 这是一个 UE 5.8 技术美术 / 玩法系统项目的作品集快照。仓库包含自主研发的 C++ 系统、PCG 图表、地形资产以及验证证据。第三方水体资产**不**包含在内；参见 [资产与致谢](#资产与致谢)。

## 项目概述

VoxelIsles 是一座程序化体素海岛，其核心是一个确定性的 C5 高度场。一个 PCG 体积（PCG volume）会根据种子生成一座 512 × 512 m 的海岛，仅提取可见的体素表面，将结果切分为可流式加载的区块，并通过一套小型运行时 API 发布一份不可变的地形快照。此后，玩法系统即可查询高度、坡度、表面类型、海岸距离、水位、水深和淹没状态，而无需接触生成器。

本项目是一次针对**程序化内容生成**与**运行时数据访问**之间边界的技术深潜：

- 生成器是一个 PCG 节点，而不是一个单体 Actor。
- 地形只发布一次，作为带版本号的快照，而不是每次查询都重新计算。
- 区块网格使用隐藏面提取和共享材质。
- 海洋 Actor 与 PCG 查询节点消费同一份地形注册表。
- 每个里程碑都在真实的 UE 编辑器中通过日志、截图和回归报告进行了验证。

**中文简介：** 这是一个基于 Unreal Engine 5.8 的程序化体素海岛项目，核心包括 C5 地形生成、隐藏面区块网格、地形数据 API、PCG 查询节点和海洋系统。仓库只包含自主开发内容；第三方水体材质未上传，因此工程不能开箱即用地完整复现所有画面。

## 项目特性

| 功能 | 状态 | 说明 |
|---|---|---|
| C5 程序化海岛生成器 | ✅ 已验证 | 512 × 512 m，1 m 方块，种子 24680 |
| 确定性重建 | ✅ 已验证 | 相同签名 → 相同已发布地形 |
| 隐藏面体素提取 | ✅ 已验证 | 161 个区块，347,358 个四边形，694,716 个三角形 |
| 区块化运行时网格 | ✅ 已验证 | 32 方块区块，碰撞，共享材质 |
| 地形数据注册表 + 快照 API | ✅ 已验证 | 带版本号，Dirty/Clean/Unknown 生命周期 |
| PCG 地形查询节点 | ✅ 已验证 | 13 个输出，含有效性与水体状态 |
| 蓝图可访问的海洋 Actor | ✅ 已验证 | 水位、水深、淹没状态查询 |
| 海洋参数系统 | ✅ 证据可用 | 9 个参数；着色器为第三方依赖 |
| 蓝图查询回归 | ✅ 已验证 | 26 行结果集（VOX-009） |
| 完整工程再分发 | ⚠️ 不适用 | 水体材质因授权原因被排除 |

## 技术栈

| 层级 | 技术 |
|---|---|
| 引擎 | Unreal Engine 5.8 |
| 语言 | C++（运行时模块 `Voxellsles`） |
| 生成 | PCG 框架 + 自定义 `C5IslandGenerator` 节点 |
| 网格化 | `ProceduralMeshComponent`，隐藏面提取 |
| 数据 | 不可变地形快照、注册表、惰性海岸 EDT |
| 海洋 | 自定义 `AIslandOceanActor` + 引擎平面网格 |
| 编辑器工具 | PCG 图表编辑器、控制台命令、MCP 辅助验证 |
| 目标平台 | Windows、DX12、SM6 |

## 视觉展示

<p align="center">
  <img src="Docs/Showcase/Screenshots/Terrain/102_TerrainGeneration.png" width="49%" alt="PCG 地形生成设置" />
  <img src="Docs/Showcase/Screenshots/ChunkMesh/103_ChunkMesh.png" width="49%" alt="体素区块网格特写" />
</p>
<p align="center">
  <img src="Docs/Showcase/Screenshots/PCG/104_PCGGraph.png" width="49%" alt="VOX-006 PCG 查询图表" />
  <img src="Docs/Showcase/Screenshots/PCG/105_PCGQueryResults.png" width="49%" alt="三点 PCG 查询结果" />
</p>

海洋截图保留在文档集中，用于展示 Actor/参数工作流，但水体着色器本身**不**属于本仓库：

<p align="center">
  <img src="Docs/Showcase/Screenshots/Ocean/106_OceanSystem.png" width="70%" alt="海洋 Actor 与水体参数" />
</p>

所有截图均截取自真实的 UE 5.8 编辑器会话。完整截图集与截取说明见 [Docs/Showcase](Docs/Showcase/README.zh-CN.md)。

## 系统架构

```mermaid
flowchart LR
    A[PCGVolume1<br/>PCG_Island] --> B[C5IslandGenerator]
    B --> C[Heightfield<br/>+ surface extraction]
    C --> D[Hidden-face chunk meshes]
    C --> E[FIslandTerrainRegistry]
    E --> F[Terrain Query<br/>PCG node]
    E --> G[AIslandOceanActor]
    F --> H[Height / Slope / Normal<br/>Water / Validity attributes]
    G --> I[Water level / depth<br/>submersion queries]
```

地形注册表是生成端与消费端之间的契约：

1. `C5IslandGenerator` 构建一个高度场，并暂存一份待发布快照。
2. PCG 生成回调发布该快照，并递增版本号。
3. `Terrain Query` 读取当前快照；它从不触发生成。
4. `AIslandOceanActor` 订阅注册表，并重新定位其水面。
5. 生成失败或被取消时不会发布；此时查询会报告无效数据，而不是看似合理的默认值。

完整拆解见 [SystemArchitecture.md](Docs/Architecture/SystemArchitecture.zh-CN.md)。

## 技术模块

| 模块 | 涵盖内容 | 文档 |
|---|---|---|
| **01 · 地形生成** | C5 算法、种子/噪声、海岛塑形、高度控制 | [01_TerrainGeneration.md](Docs/Modules/01_TerrainGeneration.zh-CN.md) |
| **02 · 区块网格** | 体素表面提取、隐藏面剔除、区块切分 | [02_ChunkMesh.md](Docs/Modules/02_ChunkMesh.zh-CN.md) |
| **03 · 地形数据 API** | 注册表、快照、查询、坐标/水体语义 | [03_TerrainDataAPI.md](Docs/Modules/03_TerrainDataAPI.zh-CN.md) |
| **04 · PCG 集成** | VOX-006 图表、Terrain Query 输出、三点验证 | [04_PCGIntegration.md](Docs/Modules/04_PCGIntegration.zh-CN.md) |
| **05 · 海洋系统** | 海洋 Actor、水位数学、参数、地形交互 | [05_OceanSystem.md](Docs/Modules/05_OceanSystem.zh-CN.md) |

## 资产与致谢

### 自主研发

- `Source/Voxellsles/` 中的 C++ 源码
- `PCG_Island`、`PCG_TerrainQueryTest`、`PCG_VOX006_Query`
- `SM_Block_Cube`、`M_Block_Master`、`MI_Block_GrassDirt`、`MI_Block_Sand`、`M_Preview`
- `T_Grass_Top`、`T_Grass_Side`、`T_Dirt`、`T_Sand` — 在 C++ 中以 64 × 64 程序化生成
- `HaiDao` 关卡及自定义海洋逻辑
- 所有验证截图与报告

### 第三方 / 外部资源

- **Unreal Engine 5.8** 内容，由关卡引用（天空球、天空材质、云材质、基础平面）。引擎文件不再分发。
- **Unreal-Mineprep `v0.7-pre1`** — 本地验证期间使用的一款第三方水体材质。23 个上游资产及派生出的 `MI_HaiDao_Water` **不**包含在本仓库中。该水体着色器不被声称为自主研发成果。
- 海洋截图展示的是本地评估用材质。它们记录的是 Actor/参数系统，而非被再分发的着色器。

提交哈希、修改说明及未解决的授权细节见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.zh-CN.md)。

**本工程未包含 `LICENSE` 文件。** 代码与自主研发资产公开可见，仅供作品集评审，但未授予任何复用或再分发许可。未来修订版本可能会添加许可证。

## 测试与验证

| 里程碑 | 结果 | 证据 |
|---|---|---|
| C5 与参考实现一致性 | PASS（在可接受容差内） | 平均绝对误差 5.648 m，RMS 8.262 m，最大 38 m |
| 确定性 / 256 m 生成 | PASS | VOX 验收报告 |
| 11 个地形参数 | 11/11 PASS | VOX-003 |
| 15 个参数覆盖 | 15/15 PASS | VOX-004 |
| 内存泄漏修复 | PASS | 工作集 7,862 → 4,677 MB |
| 注册表 + Dirty/Version 生命周期 | PASS | VOX-006、VOX-009 |
| 蓝图查询接口 | PASS | 26 行结果（VOX-009） |
| PCG 三点查询 | PASS | VOX-009/010 + 最新截图 |
| 海洋绑定与水体 Z 值 | PASS | 来源 `PCGVolume_1`，Z = 48 cm |
| 清理回归 | 未验证（UNKNOWN） | VOX-010 A4 之后未重新运行 |

三个展示用查询点：

| 点 | 世界坐标 | 地形有效 | 水体有效 | 水体 Z | 深度 | 点被淹没 | 表面被淹没 |
|---|---|---:|---:|---:|---:|---:|
| 0 | (−25550, −25550, 47) | 1 | 1 | 48 | 1768 | 1 | 1 |
| 1 | (−25550, −25550, 49) | 1 | 1 | 48 | 1768 | 0 | 1 |
| 2 | (−25700, −25550, 47) | 0 | 0 | 0 | 0 | 0 | 0 |

点 1 演示了水面之上的点与仍在水下的地形之间的区别。点 2 走的是无效采样路径。本次运行以 `VOX006 PCG PASS` 结束。

完整矩阵与注意事项见 [ValidationOverview.md](Docs/Testing/ValidationOverview.zh-CN.md)。

## 环境要求与安装

### 环境要求

- **Unreal Engine 5.8**（本项目使用 5.8.4 构建并测试）
- **Visual Studio 2022**，安装“使用 C++ 的游戏开发”工作负载
- Windows 10/11，支持 DX12 的 GPU
- 按当前发布状态，本仓库不需要 Git LFS

### 构建

1. 克隆仓库。
2. 右键 `Voxellsles.uproject` → **Generate Visual Studio project files**。
3. 以 **Development Editor** 配置构建 `VoxellslesEditor` 目标。
4. 打开 `Voxellsles.uproject`，加载 `/Game/HaiDao/Map/HaiDao`。

### 首次运行

1. 若图表尚未运行，选中 `PCGVolume1` 并点击 **Generate**。
2. 或者在控制台运行 `VoxelIsles.VOX006.Prepare`，以重新生成并发布地形快照。
3. 只有在快照发布之后（版本 ≥ 1），地形查询才有效。
4. 运行 `VoxelIsles.VOX006.QueryGraph` 执行三点验证；在 Output Log 中按 `LogVOX006Graph` 过滤。

> **缺少水体材质：** 公开仓库排除了 `Content/Mineprep/` 和 `MI_HaiDao_Water`。当 `WaterMaterial` 未设置时，海洋 Actor 会隐藏自身（`IsOceanValid` 要求存在材质实例）。在 Actor 的 Details 面板中指定一个工程自有的水体材质即可恢复水面。地形生成、区块网格、注册表和 PCG 查询节点在没有该材质的情况下仍可正常使用。逐步的本地配置说明见 [海洋材质配置指南（简体中文）](Docs/Guides/OceanMaterialSetup.zh-CN.md)。

## 已知限制

- 公开仓库是一个**精选的作品集切片**，并非完全自包含的游戏构建。
- 第三方水体材质被排除；在指定材质之前，海洋表面保持隐藏。
- `AIslandOceanActor::TerrainSource` 为 `EditInstanceOnly`；必须为每个已放置的 Actor 单独指定。
- 编辑器重启后，必须先重新生成或准备地形，查询才会重新有效。
- 地形查询在主线程执行且为只读；它们从不触发生成。
- 允许存在重复的海洋 Actor；没有单例保护。
- `DistanceToCoast` 以网格单元而非厘米为单位。
- 粗糙度覆盖依赖本地水体材质中的中文材质参数名 `粗糙度`。
- 旧版海洋 Actor 仍以隐藏的回滚对象形式保留在关卡中。
- 自 VOX-010 之后，清理/卸载行为尚未重新验证。
- 使用现有工具无法测量单进程专用 VRAM。
- 没有 CI 流水线；验证基于命令/日志/截图。

## 文档导航

| 文档 | 用途 |
|---|---|
| [Docs/README.zh-CN.md](Docs/README.zh-CN.md) | 文档索引与阅读顺序 |
| [01 · 地形生成](Docs/Modules/01_TerrainGeneration.zh-CN.md) | C5 算法与参数 |
| [02 · 区块网格](Docs/Modules/02_ChunkMesh.zh-CN.md) | 表面提取与区块构建 |
| [03 · 地形数据 API](Docs/Modules/03_TerrainDataAPI.zh-CN.md) | 注册表、快照、查询语义 |
| [04 · PCG 集成](Docs/Modules/04_PCGIntegration.zh-CN.md) | VOX-006 图表与真实查询结果 |
| [05 · 海洋系统](Docs/Modules/05_OceanSystem.zh-CN.md) | 海洋 Actor、水体数学、依赖 |
| [系统架构](Docs/Architecture/SystemArchitecture.zh-CN.md) | 端到端数据流与模块边界 |
| [验证总览](Docs/Testing/ValidationOverview.zh-CN.md) | 测试矩阵、证据与待办事项 |
| [展示](Docs/Showcase/README.zh-CN.md) | 截图集与截取说明 |
| [第三方声明](THIRD_PARTY_NOTICES.zh-CN.md) | 外部依赖与授权注意事项 |

### 简体中文文档

- [海洋材质配置指南（简体中文）](Docs/Guides/OceanMaterialSetup.zh-CN.md) — 获取 Unreal-Mineprep v0.7-pre1、安装到现有工程、创建材质实例并指定给海洋 Actor；同时说明不安装 Mineprep 的替代方案与授权限制。

---

*VoxelIsles — 使用 Unreal Engine 5.8 构建。本仓库是技术作品集快照，并非商业发行版。*
