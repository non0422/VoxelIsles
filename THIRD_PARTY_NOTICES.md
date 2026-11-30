[English](THIRD_PARTY_NOTICES.md) | [简体中文](THIRD_PARTY_NOTICES.zh-CN.md)

[← Project Home](README.md) · [Docs](Docs/README.md)

# Third-Party Notices

- **Last updated:** 2026-11-30
- **Repository:** VoxelIsles
- **Project license:** none granted (see §1)

This file records external dependencies and assets that influenced the project, including content that is deliberately **not** distributed in this repository.

---

## 1. Project Licensing Status

No `LICENSE` file is included with this repository.

The C++ source, PCG graphs, materials, textures, level, and documentation in this repository are publicly visible for portfolio review. **No permission is granted to copy, modify, redistribute, or use them in another project.** A project license may be chosen in a future revision; until then, do not assume open-source rights.

---

## 2. Unreal Engine 5.8

- **Product:** Unreal Engine 5.8 (tested with 5.8.4)
- **Vendor:** Epic Games
- **License:** Unreal Engine EULA
- **Redistribution:** No engine binaries or engine content packages are included in this repository.

The level references the following engine-provided assets (they are **not** copied into `Content/`):

| Engine asset | Use |
|---|---|
| `/Engine/EngineSky/SM_SkySphere` | Sky dome |
| `/Engine/EngineSky/M_SimpleSkyDome` | Sky material |
| `/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst` | Cloud material |
| `/Engine/BasicShapes/Plane` | Ocean surface mesh |
| PCG plugin default assets (e.g. `PCG_Cube`) | Debug/output meshes |
| Water plugin (`/Script/Water`) | `WaterZone_0` retained in the level |

Using these references requires a valid Unreal Engine installation and acceptance of the Epic Games EULA.

### Enabled engine plugins

`Voxellsles.uproject` enables:

- `ProceduralMeshComponent`
- `ModelingToolsEditorMode` (editor)
- `ModelContextProtocol` (editor automation)
- `AllToolsets` (editor automation)
- `PCGGeometryScriptInterop`
- `PCGToolset` (editor automation)
- `PythonScriptPlugin` (editor)

These are engine plugins; their own licenses are governed by the Unreal Engine EULA. The MCP/Python plugins are development tooling and are not required by the runtime terrain systems, although they are enabled in the project file.

---

## 3. Unreal-Mineprep (water material) — NOT INCLUDED

### 3.1 Upstream identity

| Field | Value |
|---|---|
| Project | Unreal-Mineprep |
| Repository | `piggestpig/Unreal-Mineprep` |
| Version | `v0.7-pre1` |
| Commit | `58b68f2439e39179808930b703d40b58fa050478` |
| Platform | Windows / Unreal Engine 5.8 |
| Local archive | Not part of this repository |

### 3.2 What was evaluated locally

The third-party package was used during local technical validation of the ocean surface. The retained set in the private working project comprised 23 assets:

- Water material `M_Water`
- `MFAttr_Water`
- 10 material functions (`MF_Caustic`, `MF_FlipBook`, `MF_Motion_Normals`, `MF_NLerp`, `MF_Normals_Rotation_WS`, `MF_NormalStrength_WS`, `MF_RealDepth`, `MF_SamplePos2x2`, `MF_Wave_3B_Normals`, `MF_Wind_Gusts_Normals`)
- Stencil render target
- 8 textures (`T_Caustic_FlipBook`, `T_Generic_N`, `T_Perlin_Mask`, `T_WaterNormal01_N`, `T_Water_LF_N`, `T_Water_N`, `T_Wavelets_N`, `T_WindGust_Mask`)
- Material function table and global parameter data table

Local modifications included:

- Water material parameter adjustments
- Nearest-neighbour filtering and LOD bias 3 on five normal textures
- A derived material instance, `MI_HaiDao_Water`

### 3.3 Why it is excluded

`REPORT-MP-001.md` records that the upstream repository has **no single unified license**. The author permits free use of the plugin, but the package bundles third-party terms (Epic / Minecraft-related). The **Lite** edition is GPLv3 and is **not** a valid basis for the full-version water material used here.

No written permission confirming redistribution of the full asset set was found. Therefore:

- The 23 Mineprep assets are **not** included.
- `MI_HaiDao_Water` and its instances are **not** included.
- The water shader is **not** presented as self-developed work.
- The repository does not grant any right to the Mineprep assets.

### 3.4 Screenshots

The overview and ocean screenshots that showed the Mineprep-derived water material have been **removed** from the public showcase because the upstream redistribution terms are unresolved. No Mineprep-derived visual is displayed in the current screenshot set. The remaining screenshots — terrain generation, chunk mesh, PCG graph, and query log — do not include the water material. The C++ ocean module documentation remains. A new ocean screenshot may be added only after permission is confirmed or an original water material is in use.

### 3.5 中文摘要

- **来源：** `piggestpig/Unreal-Mineprep`，版本 `v0.7-pre1`，固定 Commit `58b68f2439e39179808930b703d40b58fa050478`，官方标注支持 UE 5.8（Windows）。
- **授权状态：** 完整版**没有统一的独立 LICENSE**；Lite 版本使用 GPLv3，但 **Lite 的 GPLv3 不代表完整版也采用 GPLv3**。使用需遵守上游及随包第三方资源条款。
- **本仓库：** 23 个 Mineprep 资产、`MI_HaiDao_Water` 及其派生实例均**未包含**，也不得重新上传。水材质不属于 VoxelIsles 自主研发成果。
- **本地配置：** 下载、安装、创建材质实例并指定给海洋 Actor 的步骤见 **[海洋材质配置指南（简体中文）](Docs/Guides/OceanMaterialSetup.zh-CN.md)**。该指南仅说明本地使用，不构成再分发授权。

---

## 4. Excluded Model with Undocumented Provenance

`SM_Block_Cube_12T.FBX` and its imported `.uasset` variant are excluded from this repository. They originated from a user-supplied 12-triangle FBX with a manually recentered pivot. No license or source record was found, so they are not published. The public project uses the C++-generated `SM_Block_Cube` instead.

---

## 5. C5 Reference Data

The C5 implementation was validated against a local Python/NumPy reference heightfield (`c5_height_24680.npy`, seed 24680) supplied with the project. That reference data is **not** included in this repository. The C++ implementation is original code; no third-party runtime library beyond Unreal Engine is linked.

If the C5 reference itself derives from an external tutorial or dataset, its attribution is not documented in the source material available at release time. This is flagged as an open attribution item rather than asserted as original.

---

## 6. Summary

| Dependency | Included? | License status |
|---|---|---|
| Unreal Engine 5.8 | No (referenced) | Epic EULA |
| Engine plugins | No (enabled in uproject) | Epic EULA / plugin terms |
| Unreal-Mineprep `v0.7-pre1` | **No** | **Unresolved; not redistributable** |
| `MI_HaiDao_Water` derivative | **No** | **Unresolved** |
| `SM_Block_Cube_12T` | **No** | Unknown provenance |
| C5 reference data | No | Project-local; external provenance undocumented |
| Project source/assets | Yes | No license granted (all rights reserved) |
