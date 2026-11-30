[English](THIRD_PARTY_NOTICES.md) | [简体中文](THIRD_PARTY_NOTICES.zh-CN.md)

[← 项目主页](README.zh-CN.md) · [文档导航](Docs/README.zh-CN.md)

# 第三方声明

- **最后更新：** 2026-11-30
- **仓库：** VoxelIsles
- **项目许可证：** 未授予（见 §1）

本文件记录了影响本项目的各项外部依赖与资产，包括那些被有意**不**在本仓库中分发的内容。

---

## 1. 项目授权状态

本仓库不包含任何 `LICENSE` 文件。

本仓库中的 C++ 源码、PCG 图表、材质、纹理、关卡和文档公开可见，仅供作品集评审。**未授予任何复制、修改、再分发或在其他项目中使用它们的许可。** 未来修订版本可能会选定项目许可证；在此之前，请勿假定拥有开源权利。

---

## 2. Unreal Engine 5.8

- **产品：** Unreal Engine 5.8（使用 5.8.4 测试）
- **供应商：** Epic Games
- **许可证：** Unreal Engine EULA
- **再分发：** 本仓库不包含任何引擎二进制文件或引擎内容包。

关卡引用了以下引擎提供的资产（它们**未**被复制到 `Content/` 中）：

| 引擎资产 | 用途 |
|---|---|
| `/Engine/EngineSky/SM_SkySphere` | 天空穹顶 |
| `/Engine/EngineSky/M_SimpleSkyDome` | 天空材质 |
| `/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst` | 云材质 |
| `/Engine/BasicShapes/Plane` | 海洋表面网格 |
| PCG 插件默认资产（例如 `PCG_Cube`） | 调试/输出网格 |
| Water 插件（`/Script/Water`） | 保留在关卡中的 `WaterZone_0` |

使用这些引用需要有效的 Unreal Engine 安装，并接受 Epic Games EULA。

### 已启用的引擎插件

`Voxellsles.uproject` 启用了：

- `ProceduralMeshComponent`
- `ModelingToolsEditorMode`（编辑器）
- `ModelContextProtocol`（编辑器自动化）
- `AllToolsets`（编辑器自动化）
- `PCGGeometryScriptInterop`
- `PCGToolset`（编辑器自动化）
- `PythonScriptPlugin`（编辑器）

这些均为引擎插件；它们各自的许可证受 Unreal Engine EULA 约束。MCP/Python 插件属于开发工具，运行时地形系统并不依赖它们，尽管它们已在工程文件中启用。

---

## 3. Unreal-Mineprep（水体材质）— 未包含

### 3.1 上游标识

| 字段 | 值 |
|---|---|
| 项目 | Unreal-Mineprep |
| 仓库 | `piggestpig/Unreal-Mineprep` |
| 版本 | `v0.7-pre1` |
| Commit | `58b68f2439e39179808930b703d40b58fa050478` |
| 平台 | Windows / Unreal Engine 5.8 |
| 本地归档 | 不属于本仓库 |

### 3.2 本地评估的内容

该第三方包在海洋表面的本地技术验证期间被使用。私有工作工程中保留的资产集包含 23 项资产：

- 水体材质 `M_Water`
- `MFAttr_Water`
- 10 个材质函数（`MF_Caustic`、`MF_FlipBook`、`MF_Motion_Normals`、`MF_NLerp`、`MF_Normals_Rotation_WS`、`MF_NormalStrength_WS`、`MF_RealDepth`、`MF_SamplePos2x2`、`MF_Wave_3B_Normals`、`MF_Wind_Gusts_Normals`）
- 模板（Stencil）渲染目标
- 8 张纹理（`T_Caustic_FlipBook`、`T_Generic_N`、`T_Perlin_Mask`、`T_WaterNormal01_N`、`T_Water_LF_N`、`T_Water_N`、`T_Wavelets_N`、`T_WindGust_Mask`）
- 材质函数表与全局参数数据表

本地修改包括：

- 水体材质参数调整
- 对五张法线纹理使用最近邻过滤，并设置 LOD 偏置 3
- 一个派生材质实例 `MI_HaiDao_Water`

### 3.3 排除原因

`REPORT-MP-001.md` 记录显示，上游仓库**没有单一的统一许可证**。作者允许免费使用该插件，但该包捆绑了第三方条款（Epic / Minecraft 相关）。**Lite** 版本采用 GPLv3，且**不**构成此处所用完整版水体材质的有效依据。

未找到确认可再分发完整资产集的书面许可。因此：

- 23 个 Mineprep 资产**未**包含在内。
- `MI_HaiDao_Water` 及其实例**未**包含在内。
- 水体着色器**不**作为自主研发成果呈现。
- 本仓库不授予对 Mineprep 资产的任何权利。

### 3.4 截图

展示 Mineprep 派生水材质的早期总览与海洋截图已因上游再分发条款未明确而从公开展示中**移除**。当前截图集不包含任何 Mineprep 派生视觉内容。其余截图——地形生成、区块网格、PCG 图表、查询日志——均不包含该水材质。海洋 C++ 模块文档仍然保留。只有在取得明确许可或改用原创水材质后，才可新增海洋截图。

### 3.5 中文摘要

- **来源：** `piggestpig/Unreal-Mineprep`，版本 `v0.7-pre1`，固定 Commit `58b68f2439e39179808930b703d40b58fa050478`，官方标注支持 UE 5.8（Windows）。
- **授权状态：** 完整版**没有统一的独立 LICENSE**；Lite 版本使用 GPLv3，但 **Lite 的 GPLv3 不代表完整版也采用 GPLv3**。使用需遵守上游及随包第三方资源条款。
- **本仓库：** 23 个 Mineprep 资产、`MI_HaiDao_Water` 及其派生实例均**未包含**，也不得重新上传。水材质不属于 VoxelIsles 自主研发成果。
- **本地配置：** 下载、安装、创建材质实例并指定给海洋 Actor 的步骤见 **[海洋材质配置指南（简体中文）](Docs/Guides/OceanMaterialSetup.zh-CN.md)**。该指南仅说明本地使用，不构成再分发授权。

---

## 4. 因来源不明而被排除的模型

`SM_Block_Cube_12T.FBX` 及其导入后的 `.uasset` 变体已从本仓库排除。它们源自用户提供的 12 三角形 FBX，其轴心被手动重新居中。未找到任何许可证或来源记录，因此不予发布。公开工程改用由 C++ 生成的 `SM_Block_Cube`。

---

## 5. C5 参考数据

C5 实现是依据随工程提供的本地 Python/NumPy 参考高度场（`c5_height_24680.npy`，种子 24680）进行验证的。该参考数据**不**包含在本仓库中。C++ 实现为原创代码；除 Unreal Engine 外未链接任何第三方运行时库。

若 C5 参考本身源自某个外部教程或数据集，则在发布时可得源材料中并未记录其署名信息。此事项被标记为待解决的署名项，而非断言其为原创。

---

## 6. 汇总

| 依赖 | 是否包含？ | 许可证状态 |
|---|---|---|
| Unreal Engine 5.8 | 否（仅引用） | Epic EULA |
| 引擎插件 | 否（在 uproject 中启用） | Epic EULA / 插件条款 |
| Unreal-Mineprep `v0.7-pre1` | **否** | **未解决；不可再分发** |
| `MI_HaiDao_Water` 派生实例 | **否** | **未解决** |
| `SM_Block_Cube_12T` | **否** | 来源不明 |
| C5 参考数据 | 否 | 工程本地；外部来源未记录 |
| 工程源码/资产 | 是 | 未授予许可证（保留所有权利） |
