[English](04_PCGIntegration.md) | [简体中文](04_PCGIntegration.zh-CN.md)

[← Docs Home](../README.md) · [01](01_TerrainGeneration.md) · [02](02_ChunkMesh.md) · [03](03_TerrainDataAPI.md) · [04](04_PCGIntegration.md) · [05](05_OceanSystem.md)

# 04 · PCG Integration

VOX-006 connects the terrain data registry to the PCG framework through a custom **Terrain Query** node. The node reads the latest published terrain snapshot and writes terrain, coast, and water attributes onto a point cloud. Query is separate from generation: `PCG_Island` runs `C5IslandGenerator` and publishes terrain, while `PCG_VOX006_Query` only reads the published snapshot. The query graph contains no generator node, cannot create terrain, and reports invalid data when no snapshot exists.

![VOX-006 PCG query graph](../Showcase/Screenshots/PCG/104_PCGGraph.png)

*The `PCG VOX006 Query` graph exactly as authored: Create Points → Terrain Query → Output. The Input node is present but not connected.*

## 1. Overview

The graph is intentionally minimal:

```
[Input]            (present, unconnected)

[Create Points] → [Terrain Query] → [Output]
```

- **Input** exists as a PCG input node but has **no link** into the chain. It is not part of the executed path.
- **Create Points** supplies the sample positions. Its array is configured with 7 elements in the Details panel.
- **Terrain Query** samples the registry for each point.
- **Output** exposes the resulting point cloud with the added attributes.

## 2. Implementation

`UPCGTerrainQuerySettings` is a read-only consumer. It never triggers C5 generation.

### 2.1 Sources

| Setting | Rule |
|---|---|
| `TerrainSourceComponent` | Preferred; points at the PCG volume/component that published the snapshot |
| `TerrainSourceVolume` | Alternative volume reference |
| `OceanSource` | `AIslandOceanActor` used for water attributes |
| `TargetVolumeName` | Legacy; must remain `None` or the node errors |

`TerrainSourceComponent` and `TerrainSourceVolume` are mutually exclusive.

### 2.2 Validity Semantics

Two independent validity flags prevent consumers from treating missing data as real:

- **`TerrainValid`** — the point is inside the grid and a snapshot is published.
- **`WaterValid`** — an ocean source is bound and its water data is valid.

When either is false:

- numeric outputs fall back to 0 (or `NaN` where applicable),
- submersion flags are false,
- no stale or edge-clamped value is returned.

## 3. Key Features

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

Point and surface submersion are independent: a point above the water can still sit over submerged terrain. Valid points carry both from the same snapshot; invalid points return zeros and false flags rather than a plausible height.

## 4. Validation

Command used in the editor:

```
VoxelIsles.VOX006.QueryGraph /Game/HaiDao/Map/HaiDao.HaiDao:PersistentLevel.VOX006Ocean
```

Fresh editor session, terrain version 1:

- **Point 0** — Z 47, water level 48, depth 1768; point and terrain surface both submerged.
- **Point 1** — Z 49, water level 48, depth 1768; point not submerged, terrain surface submerged.
- **Point 2** — Z 47, outside the valid sample region; both validity flags 0 and all numeric values 0.

Final line: `VOX006 PCG PASS`.

`Version=1` reflects a freshly prepared editor session. VOX-009 reported version 11 after repeated regeneration; the version is state-dependent, while the attribute semantics are unchanged.

![Three-point query results](../Showcase/Screenshots/PCG/105_PCGQueryResults.png)

*Real editor Output Log after `VoxelIsles.VOX006.QueryGraph`: three test points and `VOX006 PCG PASS`.*

See [Validation Overview](../Testing/ValidationOverview.md) for the complete query table.

## 5. Limitations

- The node is main-thread and read-only.
- It cannot generate terrain or repair a missing snapshot.
- After editor restart, run `VoxelIsles.VOX006.Prepare` before querying.
- The `Input` node is intentionally unconnected in the current graph; do not assume an input-driven point cloud path.
- `TargetVolumeName` is legacy; a non-`None` value is treated as an error.
- `DistanceToCoast` is in grid cells, and `Height` is in centimetres.
- Only three headline points are asserted by the showcase command; the seven configured array entries are not all independently verified here.

## 6. References

| File | Role |
|---|---|
| `Source/Voxellsles/Terrain/PCGTerrainQuery.cpp/.h` | Terrain Query node implementation |
| `Source/Voxellsles/Terrain/Tests/VOX006TerrainQueryGraph.cpp` | Console command that executes the three-point validation |
| `Content/VoxelIsles/Tests/VOX006/PCG_VOX006_Query.uasset` | Query graph |
| `Content/VoxelIsles/PCG/PCG_Island.uasset` | Generation graph |
| `Content/VoxelIsles/Tests/VOX007/BP_VOX007Probe.uasset` | Blueprint probe used for the 26-row regression |

Related docs: [Validation Overview](../Testing/ValidationOverview.md) · [Terrain Generation](01_TerrainGeneration.md) · [Terrain Data API](03_TerrainDataAPI.md) · [Ocean System](05_OceanSystem.md)
