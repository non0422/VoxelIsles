[English](03_TerrainDataAPI.md) | [简体中文](03_TerrainDataAPI.zh-CN.md)

[← Docs Home](../README.md) · [01](01_TerrainGeneration.md) · [02](02_ChunkMesh.md) · [03](03_TerrainDataAPI.md) · [04](04_PCGIntegration.md) · [05](05_OceanSystem.md)

# 03 · Terrain Data API

## 1. Overview

The terrain data layer is the contract between generation and everything that consumes the terrain. It owns the immutable heightfield snapshot, the version counter, the dirty state, and the query functions used by C++, Blueprint, PCG, and the ocean actor.

### 1.1 Module boundaries

| Unit | Responsibility | Visibility |
|---|---|---|
| `FIslandTerrainDataProvider` | Read-only snapshot + query functions | C++ internal |
| `FIslandTerrainRegistry` | Stage/publish snapshots, dirty state, subscribers | C++ internal |
| `AIslandOceanActor` | Blueprint-facing water queries and events | Public Blueprint API |
| `UPCGTerrainQuerySettings` | PCG node that reads the registry | Public PCG node |
| `IslandBootstrap.cpp` | Console commands and map setup | Editor-only (`WITH_EDITOR`) |
| `BP_VoxelOcean` | Blueprint subclass/wrapper | Project content |

The registry never depends on the ocean actor or the PCG query node. Dependencies point inward: consumers query the registry; the registry does not know who is listening.

### 1.2 Snapshot model

A snapshot contains:

- the `FIslandHeightfield`,
- its `FIslandTerrainSettings`,
- the exact `FIslandTerrainSignature` that produced it,
- a monotonically increasing **version**,
- the coast-distance field (computed lazily).

Snapshots are immutable. A query never mutates the heightfield or triggers generation.

### 1.3 Dirty state

| State | Meaning |
|---|---|
| `Clean` | Current graph parameters match the published snapshot |
| `Dirty` | Parameters differ; the snapshot is stale |
| `Unknown` | No snapshot, multiple enabled generator nodes, unparsable graph, or after cleanup |

PIE generates its own snapshot; it does not reuse the editor's.

`Cleanup` invalidates the snapshot. After cleanup, queries return `false`/`0` rather than a plausible stale value.

## 2. Implementation

### 2.1 Provider query surface

`FIslandTerrainDataProvider` exposes:

| Function | Unit / result |
|---|---|
| `GetVersion()` | Published snapshot version |
| `GetHeightfield()` / `GetSharedHeightfield()` | Height data |
| `GetSettings()` | Generation settings |
| `WorldToGrid()` / `GridToWorld()` | Coordinate conversion |
| `GetTerrainBounds()` | World-space bounds |
| `IsLand()` | Land mask test |
| `GetHeightAtLocation()` | Nearest-grid height, cm |
| `GetSlopeAtLocation()` | Rise/run |
| `GetNormalAtLocation()` | Surface normal |
| `GetTerrainType()` | 0 = grass/dirt, 1 = sand |
| `GetDistanceToCoast()` | **Grid cells**, lazy EDT |
| `GetSeaLevelCm()` / `GetSeaLevelWorldZ()` | Sea level |
| `GetBeachHeightThreshold()` | Sand/grass threshold |
| `GetIslandSeed()` | Seed |
| `GetGridSize()` | Grid dimensions |
| `GetGridMinWorld()` | World origin of grid |
| `GetBlockSizeCm()` | Voxel size |
| `IsInsideGrid()` | Bounds check |

**Coordinate semantics:**

- Heights are stored as `int16` centimetres.
- `GetHeightAtLocation` uses nearest-grid sampling; it does not bilinearly interpolate.
- Slope is `rise / run` between adjacent samples.
- Coast distance is in cells; multiply by `BlockSizeCm` for centimetres.
- Out-of-bounds queries return `false` and invalid numeric outputs rather than clamping to the edge.

### 2.2 Stage → publish

```
PCGVolume generation
    → C5IslandGenerator builds heightfield
    → Registry.Stage(pending snapshot)
    → PCG OnPCGGraphGenerated
    → Registry.Generated publishes snapshot, ++version, broadcasts
    → ocean repositions / PCG query reads new data
```

`Stage` only records a pending snapshot. A failed or cancelled generation must not publish; the previous snapshot remains current. The version increments only on a successful publish.

### 2.3 Threading and lifetime

- Generation and publishing happen during PCG execution on the game thread.
- Queries are synchronous and main-thread.
- The shared heightfield is immutable after publish, so readers do not need locks.
- A new generation replaces the snapshot atomically at the registry boundary.
- `Cleanup` invalidates the snapshot and broadcasts invalidation; existing consumers must handle the invalid state.

## 3. Key Features

### 3.1 PCG query node

`UPCGTerrainQuerySettings` is a read-only PCG node.

Inputs:

- `TerrainSourceComponent` **or** `TerrainSourceVolume` (mutually exclusive),
- `OceanSource`,
- legacy `TargetVolumeName` (must remain `None`).

Outputs:

`Height`, `Slope`, `Normal`, `TerrainType`, `DistanceToCoast`, `IsLand`, `TerrainVersion`, `TerrainValid`, `WaterValid`, `WaterLevelWorldZ`, `WaterDepth`, `IsPointSubmerged`, `IsTerrainSurfaceSubmerged`.

Execution rules:

- Runs on the main thread.
- Reads the current published snapshot.
- Never calls `GenerateC5`.
- On missing/invalid data, validity flags are false and numeric outputs fall back to 0/NaN.

### 3.2 Blueprint / ocean access

`AIslandOceanActor` is the only public Blueprint entry point for runtime water/terrain queries. It wraps the provider and exposes:

- `GetTerrainSourceComponent` / `SetTerrainSourceComponent`
- `GetTerrainState` (version + state)
- `GetTerrainFrame`
- `QueryTerrain`
- `GetWaterLevelWorldZ` / `SetWaterLevelWorldZ`
- `QueryWater`
- `GetWaterDepthAtXY`
- `IsWorldPositionSubmerged`
- `IsTerrainSurfaceSubmergedAtXY`
- `IsOceanValid`
- `GetOceanBounds`

Events:

- `OnTerrainDataPublished`
- `OnTerrainDataChanged`
- `OnTerrainDataInvalidated`
- `OnWaterLevelChanged`
- `OnOceanChanged`

Failure semantics are consistent: false or `NaN`, never a fabricated success. The actor has no per-frame tick; it repositions on registry events.

### 3.3 Water at the API boundary

Water is defined relative to the terrain grid, not as an absolute world constant. The water formulas are owned by [05 · Ocean System](05_OceanSystem.md); this API document covers only how the resulting values are exposed.

- `WaterLevelOffsetCm` is an **offset**, not an absolute Z.
- `RenderOffsetCm` only shifts the rendered surface; it does not change logical water queries.
- `MaxDepthCm` affects material shading only.
- In `HaiDao`, sea level is **−120 cm**, the ocean instance offset is **168 cm**, so logical water Z = **48 cm**.
- A point can be above water while the terrain surface below it is submerged; these are separate outputs.

## 4. Validation

- Outputs reflect the published snapshot only; no query triggers generation or returns data from a pending snapshot.
- `TerrainValid` and `WaterValid` are false when their data is missing or invalid, and numeric outputs then fall back to `0`/`NaN`.
- Out-of-bounds queries return `false` and invalid numeric outputs rather than clamping to the edge.
- After `Cleanup`, queries return `false`/`0` rather than a plausible stale value.
- Blueprint and ocean queries return `false` or `NaN` on failure, never a fabricated success.
- The `Clean → Dirty → Clean` transition was verified in both editor and PIE during VOX-006/VOX-009.
- [04 · PCG Integration](04_PCGIntegration.md) records the real three-point results for the query node.

See [Validation Overview](../Testing/ValidationOverview.md) for the shared validation procedure and evidence.

## 5. Limitations

- Queries do not trigger generation; callers must ensure a snapshot exists.
- After an editor restart, run `VoxelIsles.VOX006.Prepare` or regenerate the PCG volume.
- `TerrainSource` is `EditInstanceOnly`; it is not a class-default property.
- Multiple enabled generator nodes produce `Dirty = Unknown`.
- `SetTerrainSourceComponent` clears the previous source and requires a resync.
- The API is main-thread only; it is not designed for worker-thread terrain sampling.
- There is no persistence layer; snapshots are runtime/editor-session state.

## 6. References

| File | Role |
|---|---|
| `Source/Voxellsles/Terrain/IslandTerrainData.cpp/.h` | Provider, registry, signature, dirty state |
| `Source/Voxellsles/Terrain/PCGTerrainQuery.cpp/.h` | PCG query node |
| `Source/Voxellsles/Terrain/Ocean/IslandOceanActor.cpp/.h` | Blueprint-facing wrapper |
| `Docs/Interfaces/` (private working project) | Original interface notes; not included in the public repo |

- [04 · PCG Integration](04_PCGIntegration.md)
- [05 · Ocean System](05_OceanSystem.md)
- [Validation Overview](../Testing/ValidationOverview.md)
