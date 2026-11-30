[English](OceanMaterialSetup.md) | [简体中文](OceanMaterialSetup.zh-CN.md)

[← Docs Home](../README.md) · [Ocean System](../Modules/05_OceanSystem.md) · [Third-Party Notices](../../THIRD_PARTY_NOTICES.md)

# VoxelIsles Ocean Material Setup Guide (English)

This guide explains how to install **Unreal-Mineprep v0.7-pre1** locally, create your own water material instance, and assign it to the VoxelIsles `AIslandOceanActor`.

> **Important:** Mineprep is a third-party asset and is **not included** in the public VoxelIsles repository. This guide only describes the local acquisition and setup process; it does not grant any redistribution rights. Do not re-upload Mineprep assets or materials derived from them to VoxelIsles or any other public repository.

---

## A. Asset Source

| Item | Information |
|---|---|
| Official repository | [piggestpig/Unreal-Mineprep](https://github.com/piggestpig/Unreal-Mineprep) |
| Pinned version | `v0.7-pre1` (marked on GitHub as a **pre-release**, not a stable release) |
| Release page | [v0.7-pre1 Release](https://github.com/piggestpig/Unreal-Mineprep/releases/tag/v0.7-pre1) |
| Pinned commit | [`58b68f2439e39179808930b703d40b58fa050478`](https://github.com/piggestpig/Unreal-Mineprep/tree/58b68f2439e39179808930b703d40b58fa050478) |
| Official Simplified Chinese README | [README.md @ 58b68f2](https://github.com/piggestpig/Unreal-Mineprep/blob/58b68f2439e39179808930b703d40b58fa050478/README.md) |
| Pinned-version installer script | [Mineprep_installer.py @ 58b68f2](https://github.com/piggestpig/Unreal-Mineprep/blob/58b68f2439e39179808930b703d40b58fa050478/Mineprep_installer.py) |
| Engine compatibility | Unreal Engine **5.8**; the official compatibility table lists `0.7-pre1` as UE 5.8, Windows |
| Installation method | Official Python installer (no Blender required) |

Notes:

- `v0.7-pre1` is the official pre-release version for UE 5.8. The experimental features (`--experimental`) are only guaranteed on Windows.
- The official README provides Simplified Chinese, Traditional Chinese, and English versions; this guide is based on the Simplified Chinese README and installer script at the pinned commit.
- This guide does **not** use the latest installer script from the `main` branch as a stand-in for `v0.7-pre1`.

---

## B. Download Steps

### B.1 Download the pinned version (recommended, matches this guide)

1. Open the release page: [`v0.7-pre1`](https://github.com/piggestpig/Unreal-Mineprep/releases/tag/v0.7-pre1).
2. Confirm the page title is `v0.7-pre1` and that it carries the **Pre-release** label.
3. Expand **Assets** at the bottom of the page.
4. This release **does not upload a standalone installer or asset package**; it only provides the source code archives that GitHub generates automatically. Click **Source code (zip)**.
   - Direct download URL: `https://github.com/piggestpig/Unreal-Mineprep/archive/refs/tags/v0.7-pre1.zip`
5. Extract the ZIP to a path with **English-only characters and no spaces**, for example:
   `D:\Tools\Unreal-Mineprep-0.7-pre1`
6. Open the extracted directory and confirm that the root contains at least:
   - `Mineprep_installer.py`
   - `Mineprep/`
   - `MC_Startup/`
   - `README.md`
7. Confirm that Python is available (the official installer requires Python 3):
   ```powershell
   python --version
   ```
   If `python` is not on your PATH, install Python first, or use `py -3` in place of `python` in the commands below.

### B.2 Difference between the pinned version and the latest snapshot

| Download method | Contents | Suitable for this guide |
|---|---|---|
| Release page → `v0.7-pre1` → Source code (zip) | Source code for the pinned tag, reproducible | **Yes** (recommended) |
| Repository home → green **Code** → **Download ZIP** | Current snapshot of the `main` branch, possibly updated | No; the version and scripts may differ from this guide |
| Release page → Source code (tar.gz) | tar archive of the same pinned tag | Yes, but the steps below assume a ZIP extraction path |

> The key to downloading the pinned version is the **commit `58b68f2…` corresponding to tag `v0.7-pre1`**, not "the latest main". If you use the latest snapshot, the installer arguments and asset directories may have changed, and the commands in this guide are not guaranteed to still apply.

---

## C. Installation Steps

### C.1 Preparation before installation

1. **Close Unreal Editor** to avoid files being locked.
2. **Back up your project, or use a separate copy.** The official installer **has no automatic backup** logic; it directly modifies the target project's configuration and writes assets.
3. Confirm that the target directory is a **project root directory**, i.e. one that directly contains a `.uproject` file. The installer checks this and will refuse to install if the `.uproject` is missing.
4. Do not place the installer package in a temporary directory that may be moved, renamed, or cleaned up; also do not delete it immediately after installation (the official notes say assets may still reference it). **Do not move, rename, or delete the installer's source directory while the installer is running** — the script uses its own directory as `PACKAGE_ROOT`.

### C.2 Enter the installer directory

In PowerShell:

```powershell
cd D:\Tools\Unreal-Mineprep-0.7-pre1
python Mineprep_installer.py -h
```

`-h` should show the `new` / `existing` subcommands along with options such as `--lite`, `--experimental`, and `--dry-run`.

### C.3 Run a dry-run first (writes no files)

The target argument for `existing` mode is a **project directory**, not a `.uproject` file path:

```powershell
python Mineprep_installer.py existing "D:\Path\To\YourProject" --dry-run
```

Replace `D:\Path\To\YourProject` with your project root directory, for example the directory containing `Voxellsles.uproject`.

`--dry-run` only prints the files and sizes it plans to copy, then exits; it **does not** copy assets or modify configuration. It is recommended to check first that the target paths in the output are correct.

### C.4 Actual installation (full version)

```powershell
python Mineprep_installer.py existing "D:\Path\To\YourProject"
```

**Omitting `--lite` means the full version.** The installer will:

- copy `MC_Startup/Plugins/Mineprep` to `<Project>/Plugins/Mineprep`;
- copy `Mineprep/` to `<Project>/Content/Mineprep`;
- write/modify the project configuration (including rendering, Substrate, WaterAdvanced, DLSS, and other settings in `Config/DefaultEngine.ini`), and write Mineprep's plugin configuration;
- not modify the `.uproject` file in `existing` mode, and not create a new project.

### C.5 Lite version and experimental features

| Option | Effect |
|---|---|
| Omit `--lite` | **Full version** (the default in this guide) |
| `--lite 1` | Lite version: skips source code, motion matching, sound effects, and other less-used assets |
| `--lite 2` | Core version: keeps only core assets, plugin textures, Render, and directories whose names contain `core` |
| `--experimental DIGITS` | Experimental features, **off** by default; `1` C++ modules, `2` material parameter panel, `3` VR3D rendering; digits can be combined as in `12` |
| `--crossplatform` | Also copy Windows / Mac / Linux platform files; if omitted, only the current system is copied |
| `--gbuffer 0\|1` | Substrate GBuffer: `1` Adaptive (default), `0` limited Blendable (compatibility/performance first) |

> If you only want to restore the water material, you usually do not need `--experimental`. Experimental features introduce additional modules and configuration that may affect project stability.

### C.6 Post-installation checks

1. Open the project and confirm that `Plugins/Mineprep` and `Content/Mineprep` are present.
2. If the editor prompts you to enable a plugin or restart, follow the prompt.
3. Check whether `Config/DefaultEngine.ini` was modified by the installer; if the project uses version control, review the diff before committing.
4. Confirm that `Content/Mineprep/材质/水/M_Water` exists (the Content Browser path is `/Game/Mineprep/材质/水/M_Water`).

> **Not verified:** At the time of writing, this document **did not** actually run the installer in the VoxelIsles repository (this task only permits documentation changes). The above commands and workflow were checked against `Mineprep_installer.py` at the pinned commit and its `-h` output; the actual installation results, UE version import behavior, and editor prompts depend on your local environment.

---

## D. Restoring the water material in UE

`MI_HaiDao_Water` has been excluded from the public repository, and the public source code no longer hardcodes that path. You need to **create** a material instance yourself.

### D.1 Find the parent material

1. In the Content Browser, open `Content/Mineprep/材质/水/`.
2. Confirm that the parent material is `M_Water`.
3. Full object path: `/Game/Mineprep/材质/水/M_Water`.

### D.2 Create your project's own Material Instance

1. Right-click `M_Water` → **Create Material Instance**.
2. Name it `MI_VoxelIsles_Water` (or any name you prefer).
3. It is recommended to save it in your project's own directory, for example:
   `/Game/VoxelIsles/Materials/MI_VoxelIsles_Water`
   Do not save it back into `Content/Mineprep/`, to avoid mixing it with the third-party original assets.
4. Open the instance and adjust parameters such as water color, waves, caustics, and turbidity as needed. The exact parameter names are those actually exposed by `M_Water`; `AIslandOceanActor` sets the parameters it expects through a dynamic material instance, and parameters that are not exposed will have no effect.

### D.3 Assign it to the ocean actor

1. In the `HaiDao` map, select `VOX006 Ocean Surface` (internal name `VOX006Ocean`).
2. In the Details panel, find **Island Ocean → Water Material**.
3. Assign the `MI_VoxelIsles_Water` you just created.
4. If necessary, click **Sync Ocean To Terrain**, or re-select the actor to trigger synchronization.

### D.4 Check whether it takes effect

- `IsOceanValid` should be `true`; when there is no valid material instance it is `false`, and the water surface stays hidden.
- The water surface should appear at the terrain's water level. The `HaiDao` map's sea level is `-120 cm` and `Water Level Offset Cm = 168`, so the water surface's world Z is **48 cm**.
- If the water surface still does not appear:
  1. Confirm that the terrain snapshot has been published: run `VoxelIsles.VOX006.Prepare` in the console, or select `PCGVolume1` and click **Generate**.
  2. Confirm that `TerrainSource` points to `PCGVolume1`.
  3. Confirm that the material instance's parent material is `M_Water` and that the material compiles without errors.
- Running `VoxelIsles.VOX006.QueryGraph` lets you check query outputs such as `WaterValid` and `WaterLevelWorldZ`.

### D.5 What is not automatically restored

The public repository **does not include** the original `MI_HaiDao_Water`, therefore:

- the original instance parameters, texture modifications, and local tuning are **not** automatically restored by installing Mineprep;
- you need to recreate the instance and adjust it again;
- this document does not claim that "installing it will fully reproduce the water surface effect in the original screenshots".

---

## E. Alternatives to installing Mineprep

Mineprep only provides the **visual water surface material**. The following features do not depend on the Mineprep shaders:

- `AIslandOceanActor`'s water level calculation, `WaterLevelWorldZ`, `WaterDepth`;
- underwater/water surface queries: `IsWorldPositionSubmerged`, `IsTerrainSurfaceSubmergedAtXY`, `QueryWater`;
- terrain generation, Chunk Mesh, Terrain Data API, PCG Terrain Query.

You can:

1. use a water material you developed yourself;
2. use another water material that you obtained legally and that is compatible with UE 5.8;
3. temporarily not assign `WaterMaterial`.

When no `WaterMaterial` is assigned:

- `IsOceanValid` returns `false`;
- the water surface mesh stays hidden;
- terrain, chunks, queries, and PCG features remain available.

If you use your own material, make sure it is a material from which dynamic material instances (Material Instance Dynamic) can be created, and that it exposes the parameters you want to be driven by `FOceanParameters`.

---

## F. Copyright and restrictions

- **The Mineprep full version has no unified standalone LICENSE.** The official README explicitly states that the full version has no unified standalone license; the Lite version uses GPLv3, but **the GPLv3 of Lite does not mean the full version also uses GPLv3**.
- Downloading, installing, and locally using it must comply with the upstream repository's terms as well as the terms of the third-party assets it contains (including the Epic / Minecraft related terms).
- You must **not** re-upload Mineprep assets, materials derived from them (including `MI_HaiDao_Water` or the `M_Water` instance you create), to VoxelIsles or any other public repository.
- This guide only provides local configuration instructions; it **does not constitute** any redistribution authorization, nor does it imply that the VoxelIsles project has any rights over Mineprep.
- If screenshots in the public repository include third-party water materials, they are only used to illustrate local verification results; the relevant rights belong to the upstream/original authors.

---

## Related links

- [VoxelIsles repository](https://github.com/non0422/VoxelIsles)
- [VoxelIsles Ocean System module documentation](../Modules/05_OceanSystem.md)
- [VoxelIsles Third-Party Notices](../../THIRD_PARTY_NOTICES.md)
- [Mineprep v0.7-pre1 release page](https://github.com/piggestpig/Unreal-Mineprep/releases/tag/v0.7-pre1)
- [Mineprep Simplified Chinese README at the pinned commit](https://github.com/piggestpig/Unreal-Mineprep/blob/58b68f2439e39179808930b703d40b58fa050478/README.md)
