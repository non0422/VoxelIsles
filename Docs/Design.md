[English](Design.md) · [简体中文](Design.zh-CN.md) · [VoxelIsles](../README.md)

# From a seed to a shoreline

```mermaid
flowchart LR
 T[Slate Toolkit] --> G[PCG Island]
 G --> H[C5 heightfield]
 H --> M[Chunk mesh + Chaos]
 H --> Q[Terrain queries]
 Q --> O[Ocean level]
 Q --> F[Forest]
 O --> F
 F --> R[Rock]
 R --> C[Ground cover]
 F --> I[ISM]
 R --> I
 C --> I
 O --> W[Water MID]
```

Arrows show data dependencies. PCG orchestrates work; the native terrain registry makes heights available even when the rendering mesh is being rebuilt. A saved instance count alone cannot establish that the spatial index is current.

## 01  Build less geometry

The seeded generator samples five cubic-interpolated value-noise grids. Domain warping breaks up the radial silhouette; coastal falloff and bays define where columns meet the sea. Random draws stay ordered while independent grid work runs in parallel. Each cell stores a column top, so overhangs and caves are outside this representation.

```text
     height / material          exposed top rectangles
     4G  4G  4G  3S             +-----------+---+
     4G  4G  4G  3S       ->    |  grass    | S |
     3S  3S  3S  3S             +-----------+---+
                                |      sand     |
                                +---------------+
```

Illustration: merge equal-height, equal-material tops only when UVs can repeat. Reject buried faces; keep exposed side steps. For two material sections, creating collision immediately on the first would cook a partial chunk. Set its collision flag before the second section submits both. Rows publish in order to bound temporary buffers.

[Heightfield](../Source/Voxellsles/Terrain/IslandHeightfield.cpp) · [Mesh](../Source/Voxellsles/Terrain/IslandChunkMesh.cpp) · [Registry](../Source/Voxellsles/Terrain/IslandTerrainData.cpp) · [PCG query](../Source/Voxellsles/Terrain/PCGTerrainQuery.cpp)

## 02  Placement is ordered

![PCG · historical graph](Media/pcg.png)

_Archived terrain graph during development. Current graphs: [Island](../Content/VoxelIsles/PCG/PCG_Island.uasset) · [Forest / Rock / GroundCover](../Content/VoxelIsles/WorldDecoration)_

Candidate → terrain sample → dry support → local occupancy → instance. The shared 5 m spatial hash narrows neighbour searches. Testing the centre and four support points against one resolved water level rejects partially submerged footprints.

1. **[Forest](../Source/Voxellsles/WorldDecoration/PCGWDForestClusterTrees.cpp)** · Select cluster centres and compositions, fill clusters, then scatter individual trees. Separate trunk exclusion from canopy influence.
2. **[Rock](../Source/Voxellsles/WorldDecoration/WDRockGeneratorActor.cpp)** · Large anchors reserve space before clusters and scattered stones. Later stages consume the prior occupancy.
3. **[GroundCover](../Source/Voxellsles/WorldDecoration/PCGWDGroundCover.cpp)** · Decoration, flower and grass passes use slope, sand weight and obstacle influence. Batch by mesh and display settings into ISM components; keep query records independent of visibility.

## 03  Water: separate depth from motion

![Single Layer Water](Media/water.png)

```mermaid
flowchart LR
 UV[Flow A B C] --> N[OceanNormalHLSL] --> S[Single Layer Water]
 D[OceanDepthCm] --> B[OceanBaseHLSL] --> S
 F[Foam mask] --> B
 D --> C[OceanCausticHLSL]
 AB[Caustic A + B] --> C --> L[ColorScaleBehindWater]
 L --> S
 A[Absorption + scattering] --> S
```

Signal diagram of the V10 Custom nodes. High-frequency normal detail fades with distance. Two moving caustic samples scale the colour behind the surface. Disabling caustics left blue patches on the sand; disabling foam removed them. The base node therefore blends a stable depth term into moving foam with `smoothstep(0.5, 0.85, shore)`. The actor separately updates underwater post processing.

![Sand A/B](Media/sand.png)

_Same camera: original foam mask (left), depth-gated motion (right)._

[HLSL](Evidence/nodes.hlsl) · [V10](../Content/VoxelIsles/Ocean/Materials/M_OceanWater_V10.uasset) · [Texture synthesis](../SourceAssets/Ocean/generate_textures.py) · [Actor](../Source/Voxellsles/Terrain/Ocean/IslandOceanActor.cpp)

## 04  Editing without a full rebuild

![Slate Toolkit](Media/toolkit.png)

An override key pairs the module and field. Draft preview shares the geometry builder but skips collision. Update follows stale dependencies; auto and manual requests coalesce while work is active. The PIE bridge checks source identity before rebinding. In a cold world, wait for upstream indices rather than picking an arbitrary actor.

[Slate](../Source/Voxellsles/Toolkit.cpp) · [Overrides](../Source/Voxellsles/IslandOverrides.inl) · [Draft](../Source/Voxellsles/IslandDraft.inl) · [PIE](../Source/Voxellsles/IslandPIEBridge.inl) · [Performance](Performance.md)
