[English](05_OceanSystem.md) | [简体中文](05_OceanSystem.zh-CN.md)

[← Docs Home](../README.md) · [01](01_TerrainGeneration.md) · [02](02_ChunkMesh.md) · [03](03_TerrainDataAPI.md) · [04](04_PCGIntegration.md) · [05](05_OceanSystem.md)

# 05 · Ocean System

The ocean system is a custom C++ actor that positions a large water plane at the terrain's water level and exposes water queries to Blueprint and PCG. It is deliberately separate from the terrain generator: the ocean reads the published terrain snapshot and never generates terrain.

> **Dependency notice:** during development the water **material/shader** was a locally evaluated third-party Unreal-Mineprep asset. It is **not** included in this repository and is not claimed as self-developed work. The screenshot that showed it has been removed from the public showcase because the upstream redistribution terms are unresolved. Only the C++ actor, parameter plumbing, water math, and query API are part of VoxelIsles.

> **Setup note:** To restore the surface locally, follow the **[Ocean Material Setup Guide](../Guides/OceanMaterialSetup.md)** ([简体中文版](../Guides/OceanMaterialSetup.zh-CN.md)). It covers downloading and installing Mineprep v0.7-pre1, creating your own material instance for `WaterMaterial`, and the fallback when Mineprep is not installed. The guide grants no redistribution rights.

## 1. Overview

The map contains several water-related objects. They are not interchangeable:

| Object | Type | Role |
|---|---|---|
| `VOX006 Ocean Surface` / `VOX006Ocean` | `AIslandOceanActor` (C++) | **Primary ocean system**: plane placement, water level, parameters, queries, events |
| `BP_VoxelOcean_C_1` | `BP_VoxelOcean` (Blueprint) | Project Blueprint actor placed separately in the level; a wrapper/demo, not the C++ water-math implementation |
| `Legacy Ocean (hidden rollback)` | `StaticMeshActor` | Hidden rollback object retained from an earlier ocean approach |
| `WaterZone_0` | Engine Water plugin actor | Engine water-volume actor retained in the map; unrelated to the custom ocean surface queries |

Only `AIslandOceanActor` owns the `FOceanParameters`, water-level math, and Blueprint query API described below. `BP_VoxelOcean` should not be presented as the source of the water simulation; its internals were not re-audited for this public snapshot.

## 2. Implementation

**Surface composition.** `AIslandOceanActor` owns one `StaticMeshComponent` named `OceanSurface`:

- mesh: `/Engine/BasicShapes/Plane`
- material: a dynamic material instance created from the assignable `WaterMaterial` property (the original local validation used `MI_HaiDao_Water`; the public release does not hard-code it)
- scale: driven by `PlaneExtentCm` (default 1,000,000 cm)
- visibility: `bVisible`
- no per-frame tick; repositioning happens on terrain/ocean events

`MI_HaiDao_Water` is excluded from the public repository, and the public source no longer hard-codes its path. `WaterMaterial` is an `EditAnywhere` property; until a project-owned material is assigned, the actor reports `IsOceanValid() == false` and hides the surface. The actor logic, water math, and query API remain intact.

**Water-level math.** This module owns the water-level formulas; other modules link here.

```
TerrainSeaLevelWorldZ = GridMinWorld.Z + Settings.SeaLevel
WaterLevelWorldZ      = TerrainSeaLevelWorldZ + WaterLevelOffsetCm
RenderSurfaceZ        = WaterLevelWorldZ + RenderOffsetCm
WaterDepthCm          = max(0, WaterLevelWorldZ − TerrainSurfaceWorldZ)
```

Key points:

- `WaterLevelOffsetCm` is an **offset**, not an absolute world Z.
- `RenderOffsetCm` shifts only the rendered surface; logical queries use `WaterLevelWorldZ`.
- `MaxDepthCm` is a material shading parameter; it does not clamp the logical depth returned by queries.
- In `HaiDao`: sea level = **−120 cm**, offset = **168 cm** → logical water Z = **48 cm**.
- The ocean surface is not a physics volume; submersion is computed analytically.

The default `FOceanParameters::WaterLevelOffsetCm` is 48 cm. That default is not the same as the `HaiDao` instance value of 168 cm; the instance overrides it to compensate for the level's −120 cm sea level.

**Terrain binding.** `TerrainSource` is an `APCGVolume*` marked `EditInstanceOnly`. The actor resolves the registry snapshot from that volume and repositions the surface on publish/change events.

Verified binding (VOX-009/010 and the showcase session):

```
source = PCGVolume_1
waterZ = 48.00
valid  = 1
legacyHidden = 1
```

`SyncOceanToTerrain` is idempotent and reuses the existing actor, mesh, and material instance; it does not spawn a new surface per update.

## 3. Key Features

`FOceanParameters`:

| Parameter | Default | Role |
|---|---:|---|
| `WaterLevelOffsetCm` | 48 | Offset from terrain sea level |
| `RenderOffsetCm` | 0 | Visual-only Z offset |
| `PlaneExtentCm` | 1,000,000 | Surface extent |
| `bVisible` | true | Surface visibility |
| `WaterColor` | (0.018, 0.17, 0.29, 1) | Base colour |
| `WaveStrength` | 0.55 | Wave amplitude |
| `WaveSize` | 300 | Wave scale |
| `FlowSpeed` | 0.1 | Flow animation speed |
| `MaxDepthCm` | 160 | Shading depth range |
| `CausticIntensity` | 3 | Caustic strength |
| `CausticSize` | 50 | Caustic scale |
| `Turbidity` | 0.25 | Water clarity |
| `bOverrideRoughness` | false | Enable roughness override |
| `Roughness` | 0 | Roughness value when enabled |

The last nine are material parameters. They are applied to the dynamic material instance; the C++ layer does not implement the water shading itself.

**Functions**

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
- `GetTerrainState` (version + `EIslandOceanTerrainState`)
- `GetTerrainFrame`
- `QueryTerrain`

**Events**

- `OnTerrainDataPublished`
- `OnTerrainDataChanged`
- `OnTerrainDataInvalidated`
- `OnWaterLevelChanged`
- `OnOceanChanged`

Failure semantics: false or `NaN`, never a fabricated success. Out-of-bounds XY, no snapshot, or an unbound terrain source produce invalid results.

## 4. Validation

VOX-008 exercised the nine material parameters with A/B captures. All nine were measurably effective. The strongest responses were `WaterColor` (mean pixel difference **12.87**, **59.9%** of pixels changed) and `Roughness` (mean **36.17**, **82.6%** changed). See the complete 9-row table in [Validation Overview §4.4](../Testing/ValidationOverview.md#44-ocean-parameters-vox-008).

This verifies the parameter plumbing, not the shader's authorship. The shader remains a third-party dependency.

Performance snapshot from the same run: 1 actor / 1 mesh / 1 material instance, `GenerateC5` delta 0, working set 5.260 GiB, private 7.764 GiB, GPU 6.16 ms, texture 1,360 MB. Per-process dedicated VRAM was not measurable.

## 5. Limitations

- The public repository does not include the water material; the ocean stays hidden until a material is assigned to `WaterMaterial`.
- The water shader is third-party; do not attribute it to VoxelIsles.
- The screenshot that showed the third-party material has been removed from the public showcase because the upstream redistribution terms are unresolved.
- `TerrainSource` is instance-only and must be assigned per placed actor.
- Duplicate ocean actors are allowed; there is no singleton enforcement.
- The actor does not tick; it depends on registry/ocean events.
- `RenderOffsetCm` can make the visual surface disagree with logical water queries if misused.
- Roughness override depends on the Chinese material parameter name `粗糙度`.
- The legacy ocean actor and `WaterZone_0` remain in the map.
- Cleanup/unload behaviour was not re-verified after VOX-010.

## 6. References

| File | Role |
|---|---|
| `Source/Voxellsles/Terrain/Ocean/IslandOceanActor.cpp/.h` | Actor implementation, parameters, queries, events |
| `Source/Voxellsles/Terrain/IslandOcean.cpp/.h` | Console wrappers for spawn/sync/cleanup |
| `Content/VoxelIsles/Ocean/BP_VoxelOcean.uasset` | Blueprint wrapper/demo actor |
| `Content/HaiDao/Map/HaiDao.umap` | Placed ocean instance and level setup |
| `Content/Mineprep/` (excluded) | Third-party material/texture source |
| `Content/HaiDao/MI_HaiDao_Water.uasset` (excluded) | Derived material instance |

Related docs:

- [Ocean Material Setup Guide](../Guides/OceanMaterialSetup.md) · [简体中文](../Guides/OceanMaterialSetup.zh-CN.md)
- [Validation Overview §4.4](../Testing/ValidationOverview.md#44-ocean-parameters-vox-008)
