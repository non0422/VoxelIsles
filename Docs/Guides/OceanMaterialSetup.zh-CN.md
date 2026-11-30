[English](OceanMaterialSetup.md) | [简体中文](OceanMaterialSetup.zh-CN.md)

[← 文档首页](../README.zh-CN.md) · [海洋系统](../Modules/05_OceanSystem.zh-CN.md) · [第三方声明](../../THIRD_PARTY_NOTICES.zh-CN.md)

# VoxelIsles 海洋材质配置指南（简体中文）

本指南说明如何在本地安装 **Unreal-Mineprep v0.7-pre1**、创建自己的水材质实例，并将其指定给 VoxelIsles 的 `AIslandOceanActor`。

> **重要：** Mineprep 是第三方资源，**不包含**在 VoxelIsles 公开仓库中。本指南只说明本地获取与配置流程，不代表获得任何再分发权。请勿把 Mineprep 资源或其派生材质重新上传到 VoxelIsles 或其它公开仓库。

---

## A. 资源来源

| 项目 | 信息 |
|---|---|
| 官方仓库 | [piggestpig/Unreal-Mineprep](https://github.com/piggestpig/Unreal-Mineprep) |
| 固定版本 | `v0.7-pre1`（GitHub 标记为 **pre-release**，不是正式稳定版） |
| 发布页面 | [v0.7-pre1 Release](https://github.com/piggestpig/Unreal-Mineprep/releases/tag/v0.7-pre1) |
| 固定 Commit | [`58b68f2439e39179808930b703d40b58fa050478`](https://github.com/piggestpig/Unreal-Mineprep/tree/58b68f2439e39179808930b703d40b58fa050478) |
| 官方简体中文 README | [README.md @ 58b68f2](https://github.com/piggestpig/Unreal-Mineprep/blob/58b68f2439e39179808930b703d40b58fa050478/README.md) |
| 固定版本安装脚本 | [Mineprep_installer.py @ 58b68f2](https://github.com/piggestpig/Unreal-Mineprep/blob/58b68f2439e39179808930b703d40b58fa050478/Mineprep_installer.py) |
| 引擎兼容性 | Unreal Engine **5.8**；官方兼容表将 `0.7-pre1` 标为 UE 5.8、Windows |
| 安装方式 | 官方 Python 安装器（无需 Blender） |

说明：

- `v0.7-pre1` 是官方为 UE 5.8 提供的预发布版本。实验性功能（`--experimental`）仅保证 Windows。
- 官方 README 提供简体中文、繁体中文和英文版本；本指南以固定 Commit 的简体中文 README 和安装脚本为准。
- 本指南**不**使用 `main` 分支的最新安装脚本冒充 `v0.7-pre1`。

---

## B. 下载步骤

### B.1 下载固定版本（推荐，与本指南一致）

1. 打开发布页面：[`v0.7-pre1`](https://github.com/piggestpig/Unreal-Mineprep/releases/tag/v0.7-pre1)。
2. 确认页面标题为 `v0.7-pre1`，并带有 **Pre-release** 标记。
3. 展开页面底部的 **Assets**。
4. 该 Release **没有上传独立的安装器或资源包**，只提供 GitHub 自动生成的源码压缩包。点击 **Source code (zip)**。
   - 直接下载地址：`https://github.com/piggestpig/Unreal-Mineprep/archive/refs/tags/v0.7-pre1.zip`
5. 将 ZIP 解压到**纯英文、无空格**的路径，例如：
   `D:\Tools\Unreal-Mineprep-0.7-pre1`
6. 打开解压目录，确认根目录至少包含：
   - `Mineprep_installer.py`
   - `Mineprep/`
   - `MC_Startup/`
   - `README.md`
7. 确认 Python 可用（官方安装器需要 Python 3）：
   ```powershell
   python --version
   ```
   如果 `python` 不在 PATH 中，请先安装 Python，或使用 `py -3` 代替下文命令中的 `python`。

### B.2 固定版本与最新快照的区别

| 下载方式 | 内容 | 是否适合本指南 |
|---|---|---|
| Release 页 → `v0.7-pre1` → Source code (zip) | 固定标签对应的源码，可复现 | **是**（推荐） |
| 仓库首页 → 绿色 **Code** → **Download ZIP** | `main` 分支当前快照，可能已更新 | 否；版本与脚本可能不同于本指南 |
| Release 页 → Source code (tar.gz) | 同一固定标签的 tar 包 | 可以，但下文按 ZIP 解压路径说明 |

> 固定版本下载的关键是 **标签 `v0.7-pre1` 对应的 Commit `58b68f2…`**，而不是“最新 main”。如果你使用最新快照，安装器参数和资源目录可能已经变化，本指南的命令不保证仍然适用。

---

## C. 安装步骤

### C.1 安装前准备

1. **关闭 Unreal Editor**，避免文件被占用。
2. **备份工程，或使用独立副本。** 官方安装器**没有自动备份**逻辑；它会直接修改目标工程的配置并写入资源。
3. 确认目标目录是**工程根目录**，即目录中直接包含 `.uproject` 文件。安装器会检查这一点，缺少 `.uproject` 会拒绝安装。
4. 不要把安装器包放到会被移动、重命名或清理的临时目录；安装完成后也不要立即删除它（官方提示资源可能仍被引用）。**运行安装器期间不要移动、重命名或删除其源文件目录**，脚本会把自身所在目录作为 `PACKAGE_ROOT`。

### C.2 进入安装器目录

在 PowerShell 中：

```powershell
cd D:\Tools\Unreal-Mineprep-0.7-pre1
python Mineprep_installer.py -h
```

`-h` 应显示 `new` / `existing` 两个子命令以及 `--lite`、`--experimental`、`--dry-run` 等参数。

### C.3 先执行 dry-run（不写入任何文件）

`existing` 模式的目标参数是**工程目录**，不是 `.uproject` 文件路径：

```powershell
python Mineprep_installer.py existing "D:\Path\To\YourProject" --dry-run
```

将 `D:\Path\To\YourProject` 替换为你的工程根目录，例如包含 `Voxellsles.uproject` 的目录。

`--dry-run` 只打印计划复制的文件与体积，然后退出，**不会**复制资源或修改配置。建议先检查输出中的目标路径是否正确。

### C.4 正式安装（完整版）

```powershell
python Mineprep_installer.py existing "D:\Path\To\YourProject"
```

**不添加 `--lite` 即为完整版。** 安装器会：

- 复制 `MC_Startup/Plugins/Mineprep` 到 `<工程>/Plugins/Mineprep`；
- 复制 `Mineprep/` 到 `<工程>/Content/Mineprep`；
- 写入/修改工程配置（包括 `Config/DefaultEngine.ini` 中的渲染、Substrate、WaterAdvanced、DLSS 等设置），并写入 Mineprep 的插件配置；
- 不会在 `existing` 模式下修改 `.uproject` 文件，也不会创建新工程。

### C.5 精简版与实验性功能

| 参数 | 作用 |
|---|---|
| 省略 `--lite` | **完整版**（本指南默认） |
| `--lite 1` | 精简版：跳过源码、运动匹配、音效等较少使用的资源 |
| `--lite 2` | 核心版：只保留核心素材、插件贴图、Render 及名称含 `core` 的目录 |
| `--experimental DIGITS` | 实验性功能，默认**关闭**；`1` C++ 模块，`2` 材质参数面板，`3` VR3D 渲染，可连写如 `12` |
| `--crossplatform` | 同时复制 Windows / Mac / Linux 平台文件；省略则只复制当前系统 |
| `--gbuffer 0\|1` | Substrate GBuffer：`1` Adaptive（默认），`0` 有限 Blendable（兼容性/性能优先） |

> 只想恢复水材质时，通常不需要 `--experimental`。实验性功能会引入额外模块和配置，可能影响工程稳定性。

### C.6 安装后检查

1. 打开工程，确认 `Plugins/Mineprep` 与 `Content/Mineprep` 已出现。
2. 如果编辑器提示启用插件或重启，按提示操作。
3. 检查 `Config/DefaultEngine.ini` 是否被安装器修改；如工程使用版本控制，先审查 diff 再提交。
4. 确认 `Content/Mineprep/材质/水/M_Water` 存在（Content Browser 路径为 `/Game/Mineprep/材质/水/M_Water`）。

> **未验证说明：** 本文档编写时**没有**在 VoxelIsles 仓库中实际执行安装器。以上命令与流程已对照固定 Commit 的 `Mineprep_installer.py` 及其 `-h` 输出核对；实际安装结果、UE 版本导入行为和编辑器提示请以本机环境为准。

---

## D. 在 UE 中恢复水材质

公开仓库中的 `MI_HaiDao_Water` 已被排除，且公开源码不再硬编码该路径。你需要**自行创建**一个材质实例。

### D.1 找到父材质

1. 在 Content Browser 中打开 `Content/Mineprep/材质/水/`。
2. 确认父材质为 `M_Water`。
3. 完整对象路径：`/Game/Mineprep/材质/水/M_Water`。

### D.2 创建项目自己的 Material Instance

1. 右键 `M_Water` → **Create Material Instance**（创建材质实例）。
2. 命名为 `MI_VoxelIsles_Water`（或你喜欢的名字）。
3. 建议保存到项目自己的目录，例如：
   `/Game/VoxelIsles/Materials/MI_VoxelIsles_Water`
   不要保存回 `Content/Mineprep/`，以免与第三方原始资源混合。
4. 打开实例，按需调整水色、波浪、焦散、浊度等参数。具体参数名以 `M_Water` 实际暴露的为准；`AIslandOceanActor` 会通过动态材质实例设置它期望的参数，未暴露的参数不会生效。

### D.3 指定给海洋 Actor

1. 在 `HaiDao` 地图中选中 `VOX006 Ocean Surface`（内部名 `VOX006Ocean`）。
2. 在 Details 面板找到 **Island Ocean → Water Material**。
3. 指定刚创建的 `MI_VoxelIsles_Water`。
4. 如有必要，点击 **Sync Ocean To Terrain**，或重新选择 Actor 触发同步。

### D.4 检查是否生效

- `IsOceanValid` 应为 `true`；没有有效材质实例时它为 `false`，水面保持隐藏。
- 水面应出现在地形水位处。`HaiDao` 地图的海平面为 `-120 cm`，`Water Level Offset Cm = 168`，因此水面世界 Z 为 **48 cm**。
- 如果水面仍不显示：
  1. 确认地形快照已发布：在控制台运行 `VoxelIsles.VOX006.Prepare`，或选中 `PCGVolume1` 点击 **Generate**。
  2. 确认 `TerrainSource` 指向 `PCGVolume1`。
  3. 确认材质实例的父材质是 `M_Water`，且材质编译无错误。
- 运行 `VoxelIsles.VOX006.QueryGraph` 可检查 `WaterValid`、`WaterLevelWorldZ` 等查询输出。

### D.5 不会自动恢复的内容

公开仓库**不包含**原来的 `MI_HaiDao_Water`，因此：

- 原来的实例参数、纹理修改和本地调参**不会**随 Mineprep 安装自动恢复；
- 你需要重新创建实例并重新调整；
- 本文档不声称“安装后即可完全复现原截图中的水面效果”。

---

## E. 不安装 Mineprep 的替代方案

Mineprep 只提供**水面视觉材质**。以下功能不依赖 Mineprep Shader：

- `AIslandOceanActor` 的水位计算、`WaterLevelWorldZ`、`WaterDepth`；
- 水下/水面查询：`IsWorldPositionSubmerged`、`IsTerrainSurfaceSubmergedAtXY`、`QueryWater`；
- 地形生成、Chunk Mesh、Terrain Data API、PCG Terrain Query。

你可以：

1. 使用自己开发的水材质；
2. 使用其它合法获得、与 UE 5.8 兼容的水材质；
3. 暂时不指定 `WaterMaterial`。

未指定 `WaterMaterial` 时：

- `IsOceanValid` 返回 `false`；
- 水面网格保持隐藏；
- 地形、区块、查询和 PCG 功能仍然可用。

如果使用自己的材质，请确保它是可创建动态材质实例（Material Instance Dynamic）的材质，并暴露你希望由 `FOceanParameters` 驱动的参数。

---

## F. 版权与限制

- **Mineprep 完整版没有统一的独立 LICENSE。** 官方 README 明确说明：完整版没有统一独立许可证；Lite 版本使用 GPLv3，但 **Lite 的 GPLv3 不代表完整版也采用 GPLv3**。
- 下载、安装和本地使用必须遵守上游仓库条款以及其包含的第三方资源条款（包括 Epic / Minecraft 相关条款）。
- **不得**把 Mineprep 资源、其派生材质（包括 `MI_HaiDao_Water` 或你新建的 `M_Water` 实例）重新上传到 VoxelIsles 或其它公开仓库。
- 本指南只提供本地配置说明，**不构成**任何再分发授权，也不代表 VoxelIsles 项目对 Mineprep 拥有任何权利。
- 公开仓库中的截图如包含第三方水材质，仅用于说明本地验证结果，相关权利归上游/原作者所有。

---

## 相关链接

- [VoxelIsles 仓库](https://github.com/non0422/VoxelIsles)
- [VoxelIsles 海洋系统模块文档](../Modules/05_OceanSystem.zh-CN.md)
- [VoxelIsles 第三方声明](../../THIRD_PARTY_NOTICES.zh-CN.md)
- [Mineprep v0.7-pre1 发布页](https://github.com/piggestpig/Unreal-Mineprep/releases/tag/v0.7-pre1)
- [Mineprep 固定 Commit 的简体中文 README](https://github.com/piggestpig/Unreal-Mineprep/blob/58b68f2439e39179808930b703d40b58fa050478/README.md)
