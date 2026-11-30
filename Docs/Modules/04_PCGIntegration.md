[English](04_PCGIntegration.md) | [简体中文](04_PCGIntegration.zh-CN.md)

[← Docs Home](../README.md) · [01](01_TerrainGeneration.md) · [02](02_ChunkMesh.md) · [03](03_TerrainDataAPI.md) · [04](04_PCGIntegration.md) · [05](05_OceanSystem.md)

# 04 · PCG Integration

VOX-006 connects the terrain data registry to the PCG framework through a custom **Terrain Query** node. The node reads the latest published terrain snapshot and writes terrain, coast, and water attributes onto an input point cloud.

![VOX-006 PCG query graph](../Showcase/Screenshots/PCG/104_PCGGraph.png)

*The `PCG VOX006 Query` graph exactly as authored: Create Points → Terrain Query → Output. The Input node is present but not connected.*

![Three-point query results](../Showcase/Screenshots/PCG/105_PCGQueryResults.png)

*Real editor Output Log after `VoxelIsles.VOX006.QueryGraph`: three test points and `VOX006 PCG PASS`.*

## 1. Graph Structure

The graph is intentionally minimal:

```
[Input]            (present, unconnected)

[Create Points] → [Terrain Query] → [Output]
```

- **Input** exists as a PCG input node but has **no link** into the chain. It is not part of the executed path.
- **Create Points** supplies the sample positions. Its array is configured with 7 elements in the Details panel.
- **Terrain Query** samples the registry for each point.
- **Output** exposes the resulting point cloud with the added attributes.

The showcase validation command asserts three headline points from that setup. The remaining configured entries are not individually claimed as verified in this document.

## 2. Terrain Query Node

`UPCGTerrainQuerySettings` is a read-only consumer. It never triggers C5 generation.

### 2.1 Sources

| Setting | Rule |
|---|---|
| `TerrainSourceComponent` | Preferred; points at the PCG volume/component that published the snapshot |
| `TerrainSourceVolume` | Alternative volume reference |
| `OceanSource` | `AIslandOceanActor` used for water attributes |
| `TargetVolumeName` | Legacy; must remain `None` or the node errors |

`TerrainSourceComponent` and `TerrainSourceVolume` are mutually exclusive.

### 2.2 Outputs

| Attribute | Meaning | Unit |
|---|---|---|
| `Height` | Terrain surface height | cm |
| `Slope` | Rise/run | ratio |
| `Normal` | Surface normal | vector |
| `TerrainType` | 0 = grass/dirt, 1 = sand | enum |
| `DistanceToCoast` | Distance to coast | **grid cells** |
| `IsLand` | Land mask | bool |
| `TerrainVersion` | Published snapshot version | int |
| `TerrainValid` | Terrain sample valid | bool |
| `WaterValid` | Water sample valid | bool |
| `WaterLevelWorldZ` | Logical water surface Z | cm |
| `WaterDepth` | Water depth at the point | cm |
| `IsPointSubmerged` | Point itself is below water | bool |
| `IsTerrainSurfaceSubmerged` | Terrain surface below water | bool |

`Height` is centimetres despite the legacy pin label that may read as metres. `DistanceToCoast` is in cells, not centimetres.

## 3. Validity Semantics

Two independent validity flags prevent consumers from treating missing data as real:

- **`TerrainValid`** — the point is inside the grid and a snapshot is published.
- **`WaterValid`** — an ocean source is bound and its water data is valid.

When either is false:

- numeric outputs fall back to 0 (or `NaN` where applicable),
- submersion flags are false,
- no stale or edge-clamped value is returned.

This is why the third test point reports zeros rather than a plausible terrain height.

## 4. The Three Test Points

Command used in the editor:

```
VoxelIsles.VOX006.QueryGraph /Game/HaiDao/Map/HaiDao.HaiDao:PersistentLevel.VOX006Ocean
```

Observed output (2026-11-30, fresh editor session, terrain version 1):

| # | X | Y | Z | Version | TerrainValid | WaterValid | Level | Depth | PointSubmerged | SurfaceSubmerged |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | −25550 | −25550 | 47 | 1 | 1 | 1 | 48 | 1768 | 1 | 1 |
| 1 | −25550 | −25550 | 49 | 1 | 1 | 1 | 48 | 1768 | 0 | 1 |
| 2 | −25700 | −25550 | 47 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |

Final line: `VOX006 PCG PASS`.

### Interpretation

- **Point 0** is 1 cm below the water surface (Z 47 < 48). Both the point and the terrain surface are submerged. `WaterDepth=1768 cm` is the depth from the water surface to the terrain at that XY.
- **Point 1** is 1 cm above the water surface (Z 49 > 48), so `IsPointSubmerged=0`. The underlying terrain is still below water, so `IsTerrainSurfaceSubmerged=1`. This is the key distinction the node exposes.
- **Point 2** lies outside the terrain/valid sample region. Both validity flags are 0 and all numeric values fall back to 0. This exercises the documented failure path.

`Version=1` reflects a freshly prepared editor session. VOX-009 reported version 11 after repeated regeneration; the version is state-dependent, while the attribute semantics are unchanged.

### Why this validates the integration

The test simultaneously proves:

1. The PCG node reads the same snapshot the ocean actor uses (`Level=48` matches the actor's water Z).
2. Validity flags distinguish a real sample from an out-of-bounds sample.
3. Point and surface submersion are independent outputs.
4. The graph completes with a deterministic PASS marker rather than relying on visual inspection.

## 5. Relationship to the Generation Graph

`PCG_Island` (the PCGVolume graph) is separate from `PCG_VOX006_Query`:

- `PCG_Island` runs `C5IslandGenerator` and publishes the terrain.
- `PCG_VOX006_Query` only **reads** the published snapshot.

The query graph does not contain a generator node and cannot create terrain. If no snapshot exists, it reports invalid data.

## 6. Related Files

| File | Role |
|---|---|
| `Source/Voxellsles/Terrain/PCGTerrainQuery.cpp/.h` | Terrain Query node implementation |
| `Source/Voxellsles/Terrain/Tests/VOX006TerrainQueryGraph.cpp` | Console command that executes the three-point validation |
| `Content/VoxelIsles/Tests/VOX006/PCG_VOX006_Query.uasset` | Query graph |
| `Content/VoxelIsles/PCG/PCG_Island.uasset` | Generation graph |
| `Content/VoxelIsles/Tests/VOX007/BP_VOX007Probe.uasset` | Blueprint probe used for the 26-row regression |

## 7. Known Limitations

- The node is main-thread and read-only.
- It cannot generate terrain or repair a missing snapshot.
- After editor restart, run `VoxelIsles.VOX006.Prepare` before querying.
- The `Input` node is intentionally unconnected in the current graph; do not assume an input-driven point cloud path.
- `TargetVolumeName` is legacy; a non-`None` value is treated as an error.
- `DistanceToCoast` is in grid cells, and `Height` is in centimetres.
- Only three headline points are asserted by the showcase command; the seven configured array entries are not all independently verified here.
