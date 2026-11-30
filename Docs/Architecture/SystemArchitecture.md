[English](SystemArchitecture.md) | [简体中文](SystemArchitecture.zh-CN.md)

[← Docs Home](../README.md) · [Architecture](SystemArchitecture.md) · [Validation](../Testing/ValidationOverview.md)

# System Architecture

VoxelIsles is organised around one rule: **terrain is generated once and published as an immutable snapshot; everything else reads it.** This keeps generation, meshing, queries, and rendering from duplicating the C5 algorithm or drifting out of sync.

## 1. Overview

The module map shows the flow from generation to consumers; the layer table maps each area to its files and responsibility.

```mermaid
flowchart TB
    subgraph Generation
        A[PCGVolume1<br/>PCG_Island] --> B[C5IslandGenerator]
        B --> C[FIslandHeightfield]
        C --> D[Surface extraction]
    end

    subgraph Mesh
        D --> E[IslandChunkMesh]
        E --> F[ProceduralMeshComponent chunks]
    end

    subgraph Data
        C --> G[FIslandTerrainRegistry]
        G --> H[FIslandTerrainDataProvider<br/>immutable snapshot]
    end

    subgraph Consumers
        H --> I[Terrain Query PCG node]
        H --> J[AIslandOceanActor]
        H --> K[Blueprint API]
    end

    I --> L[Height / Slope / Water / Validity]
    J --> M[Water level / depth / submersion]
```

| Layer | Files | Responsibility |
|---|---|---|
| Generation | `IslandHeightfield.*`, `PCGIslandGenerator.*` | C5 noise, island shaping, heightfield, voxel extraction |
| Meshing | `IslandChunkMesh.*` | Hidden-face chunks, materials, collision, preview mesh |
| Data | `IslandTerrainData.*` | Signature, settings, registry, provider, dirty state |
| PCG query | `PCGTerrainQuery.*` | Read-only attribute sampling |
| Ocean | `Ocean/IslandOceanActor.*`, `IslandOcean.*` | Surface placement, water math, queries |
| Bootstrap/tests | `IslandBootstrap.cpp`, `Terrain/Tests/*` | Console commands, map setup, validation harnesses |

## 2. Implementation

### Generation → publish sequence

```mermaid
sequenceDiagram
    participant PCG as PCG Graph
    participant Gen as C5IslandGenerator
    participant Reg as Terrain Registry
    participant Mesh as Chunk Mesher
    participant Ocean as Ocean Actor
    participant Query as Terrain Query

    PCG->>Gen: Execute generation
    Gen->>Gen: Build C5 heightfield
    Gen->>Mesh: Extract surface + build chunks
    Gen->>Reg: Stage pending snapshot
    PCG->>Reg: OnPCGGraphGenerated
    Reg->>Reg: Validate + publish, version++
    Reg-->>Ocean: OnTerrainDataPublished
    Reg-->>Query: Current snapshot available
    Ocean->>Ocean: Reposition surface
    Query->>Query: Sample attributes
```

A failed or cancelled generation does not reach publish. The previous snapshot remains current. `Cleanup` invalidates the snapshot, and queries return invalid data.

### Registry contract

#### States

| State | Meaning |
|---|---|
| `Clean` | Graph parameters match the published snapshot |
| `Dirty` | Parameters differ; the snapshot is stale |
| `Unknown` | No snapshot, multiple generators, unparsable graph, or cleanup |

#### Versioning

- The version increments only on a successful publish.
- Consumers can compare `TerrainVersion` before/after regeneration.
- A query never increments the version.
- PIE generates its own snapshot; it does not share the editor's.

#### Failure model

There are no silent edge clamps. Out-of-bounds, missing snapshot, or unbound ocean source produces:

- `TerrainValid = false`, `WaterValid = false`,
- numeric outputs 0/NaN,
- submersion flags false.

This is deliberate: a gameplay system must be able to distinguish "sea level 0" from "no data".

### Terrain query path

`UPCGTerrainQuerySettings` reads the provider and writes attributes onto the point cloud:

```
Create Points → Terrain Query → Output
```

The `Input` node exists in the graph but is not connected. The node is main-thread and read-only; it never calls the generator.

The query exposes 13 attributes, including height, slope, normal, terrain type, coast distance, version, terrain/water validity, water level, depth, and the two submersion flags. See [04 · PCG Integration](../Modules/04_PCGIntegration.md).

### Ocean path

`AIslandOceanActor`:

1. Resolves `TerrainSource` (`APCGVolume*`).
2. Reads the published snapshot and sea level.
3. Computes `WaterLevelWorldZ = TerrainSeaLevelWorldZ + WaterLevelOffsetCm`.
4. Positions/scales the `OceanSurface` plane.
5. Answers depth/submersion queries analytically.
6. Repositions on registry events; no per-frame tick.

The water material is external. The C++ actor owns placement and queries, not shading.

### Design decisions

| Decision | Why | Cost |
|---|---|---|
| PCG node instead of a standalone actor | Native graph regeneration and dirty tracking | Tied to PCG execution lifetime |
| Immutable snapshot | Safe sharing, no per-query recompute | Full heightfield memory resident |
| Hidden-face extraction | Large triangle reduction vs. full cubes | More complex mesher and seam handling |
| 32-block chunks | Balance draw calls and rebuild granularity | 161 components for the default island |
| Main-thread queries | Simplicity and determinism | Not suitable for heavy worker-thread sampling |
| Analytic water queries | No physics volume or overlap cost | Water shader and logic can diverge if `RenderOffsetCm` is misused |

## 3. Key Features

### Coordinates and units

| Quantity | Convention |
|---|---|
| Height | centimetres, `int16` in the heightfield |
| Grid cell | 100 cm by default |
| Chunk | 32 × 32 blocks |
| Coast distance | grid cells |
| Water level | world Z, cm |
| Water depth | cm, clamped at 0 |
| Slope | rise/run |
| Terrain type | 0 grass/dirt, 1 sand |

These conventions are repeated in the API docs because mixing centimetres, metres, and cells is the most common integration mistake.

### Lifecycle and ownership

- The registry owns published snapshots.
- The heightfield is immutable after publish; readers do not lock.
- Chunks are owned by `UIslandManagedChunkList`; `Release` clears sections/collision before destroy.
- The ocean actor owns one mesh component and one dynamic material instance; sync reuses them.
- The query node owns no terrain data; it samples the provider.
- Editor console commands are `WITH_EDITOR` only; runtime does not depend on them.

## 4. Validation

The contracts described above — registry states, version semantics, failure model, query path, and ocean path — were verified by VOX-009. See [Validation Overview](../Testing/ValidationOverview.md).

## 5. Limitations

- The terrain pipeline is tied to the PCG execution lifetime.
- The full heightfield is resident in memory.
- Queries are main-thread only and unsuitable for heavy worker-thread sampling.
- Water shading is external; the C++ actor owns placement and queries, not shading.
- There are no silent clamps: consumers must check `TerrainValid` / `WaterValid` rather than treating 0/NaN as real data.
- Hidden-face extraction moves seam handling complexity into the mesher.
- The public scene is not a complete visual reproduction: the level references the excluded water material, and the imported model is not included. Terrain generation, chunk meshing, the registry, and PCG queries remain reviewable and buildable.

### Public repository boundary

This repository contains the self-developed code and content. The following are deliberately outside the boundary:

- Mineprep water assets and `MI_HaiDao_Water`,
- the imported `SM_Block_Cube_12T` model,
- engine binaries/content,
- internal test evidence and local paths.

## 6. References

- [Terrain Generation](../Modules/01_TerrainGeneration.md)
- [Chunk Mesh](../Modules/02_ChunkMesh.md)
- [Terrain Data API](../Modules/03_TerrainDataAPI.md)
- [PCG Integration](../Modules/04_PCGIntegration.md)
- [Ocean System](../Modules/05_OceanSystem.md)
- [Validation Overview](../Testing/ValidationOverview.md)
