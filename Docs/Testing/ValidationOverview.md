[English](ValidationOverview.md) | [简体中文](ValidationOverview.zh-CN.md)

[← Docs Home](../README.md) · [Architecture](../Architecture/SystemArchitecture.md) · [Validation](ValidationOverview.md)

# Validation Overview

This page summarises what was verified, how it was verified, and what remains open. It is a condensed public record; the internal working project contains the full logs, CSV files, and capture sets.

## 1. Test Matrix

| Area | Test | Result | Evidence |
|---|---|---|---|
| C5 parity | Heightfield vs. NumPy/SciPy reference, seed 24680 | PASS, accepted tolerance | mean abs 5.648 m, RMS 8.262 m, max 38 m |
| Determinism | Same signature repeated | PASS | identical published output |
| Scale | 256 m and 512 m islands | PASS | acceptance report |
| Surface extraction | Hidden-face geometry | PASS | 161 chunks, 347,358 quads, 694,716 triangles |
| Preview mesh | Single-surface preview | PASS | 131,072 triangles, one component, no collision |
| Materials | 11 terrain parameters | 11/11 PASS | VOX-003 |
| Overrides | 15 parameter overrides | 15/15 PASS | VOX-004 |
| Lifecycle | Chunk/collision release | PASS | working set 7,862 → 4,677 MB |
| Registry | Publish, version, dirty state | PASS | VOX-006, VOX-009 |
| Blueprint API | 26-row terrain query | PASS | VOX-009 |
| PCG query | 3-point height/water/validity | PASS | VOX-009/010 + fresh capture |
| Ocean binding | `PCGVolume_1`, water Z 48 | PASS | VOX-009/010 |
| Ocean parameters | 9-parameter A/B | PASS (parameter plumbing) | VOX-008 |
| Cleanup | Full cleanup regression | **UNKNOWN** | VOX-010 A4 not rerun |
| VRAM | Per-process dedicated VRAM | **UNKNOWN** | not measurable with available tooling |
| Packaging | Standalone packaged build | Not performed | editor-only verification |

## 2. C5 Parity

The C++ implementation uses SplitMix64 + Catmull-Rom; the reference uses NumPy PCG64 + SciPy cubic splines. They are structurally equivalent but not bit-identical.

| Metric | Value |
|---|---:|
| Grid | 512 × 512 |
| Land columns | 134,483 |
| Land surface cubes | 135,175 |
| Grass cubes | 122,253 |
| Sand cubes | 12,922 |
| Connected land components | 1 |
| Max / min height | 85 m / −16 m |
| Mean abs difference | 5.648 m |
| RMS difference | 8.262 m |
| Max abs difference | 38 m |

The difference was reviewed and accepted on 2026-11-27. The project does not claim byte-for-byte parity.

## 3. Registry and Blueprint Regression (VOX-009)

VOX-009 re-ran the system in the real editor with RHI/PIE, not a null-RHI structural test.

Verified:

- 26-row Blueprint terrain query result.
- Dirty transition `Clean → Dirty → Clean`.
- PCG three-point output with `VOX006 PCG PASS`.
- Ocean source `PCGVolume_1`, water Z = 48 cm.
- Terrain version increments only on successful publish.
- Documentation and map hash remained stable across the run.
- F1–F11 PASS.

Caveats recorded by that run:

- Per-process dedicated VRAM was not measurable.
- The screenshots from that run were not visually confirmed by the previous agent; the current showcase set was visually inspected during this release pass.

## 4. PCG Three-Point Query

Command:

```
VoxelIsles.VOX006.QueryGraph /Game/HaiDao/Map/HaiDao.HaiDao:PersistentLevel.VOX006Ocean
```

Results (fresh session, version 1):

| # | Position | TerrainValid | WaterValid | Water Z | Depth | Point submerged | Surface submerged |
|---|---|---:|---:|---:|---:|---:|---:|
| 0 | (−25550, −25550, 47) | 1 | 1 | 48 | 1768 | 1 | 1 |
| 1 | (−25550, −25550, 49) | 1 | 1 | 48 | 1768 | 0 | 1 |
| 2 | (−25700, −25550, 47) | 0 | 0 | 0 | 0 | 0 | 0 |

The run ends with `VOX006 PCG PASS`.

This validates:

- the query reads the published snapshot,
- water level matches the ocean actor,
- point vs. surface submersion are independent,
- invalid samples return zeros and false flags.

The graph itself is `Create Points → Terrain Query → Output`; the `Input` node is present but unconnected.

## 5. Ocean Parameters (VOX-008)

Nine material parameters produced measurable A/B changes. Strongest effects:

| Parameter | Mean pixel difference | Pixels changed |
|---|---:|---:|
| `WaterColor` | 12.87 | 59.9% |
| `Roughness` | 36.17 | 82.6% |
| `WaveStrength` | 4.92 | 18.1% |
| `WaveSize` | 3.56 | 8.7% |
| `FlowSpeed` | 3.29 | 6.7% |
| `MaxDepthCm` | 3.18 | 6.1% |
| `CausticIntensity` | 3.34 | 7.8% |
| `CausticSize` | 3.64 | 8.9% |
| `Turbidity` | 3.41 | 7.7% |

This verifies parameter application, not shader authorship. The shader is a third-party dependency and is excluded from the repository.

Performance snapshot: 1 actor, 1 mesh, 1 material instance, `GenerateC5` delta 0, working set 5.260 GiB, private 7.764 GiB, GPU 6.16 ms, texture 1,360 MB, RHI budget 6,469 MB.

## 6. Performance Snapshot

| Metric | Value |
|---|---:|
| Heightfield generation | ≈0.17 s |
| Surface extraction | ≈0.18 s |
| First full generation | ≈2.98 s |
| Warm generation | ≈1.86 s |
| PIE | 60 FPS at 1860 × 1228 |
| Triangles (default island) | 694,716 |

Single-machine measurements; not a platform benchmark.

## 7. Screenshot Integrity

The six public screenshots were captured from a real UE 5.8 editor session and visually inspected.

| File | Resolution | SHA-256 prefix |
|---|---|---|
| `101_IslandOverview.png` | 2578×1458 | `67C903D0` |
| `102_TerrainGeneration.png` | 2578×1458 | `137A6B28` |
| `103_ChunkMesh.png` | 2578×1458 | `B041B083` |
| `104_PCGGraph.png` | 1474×1026 | `49405424` |
| `105_PCGQueryResults.png` | 2578×1458 | `0A7E2398` |
| `106_OceanSystem.png` | 2578×1458 | `D1C7D0AA` |

Known visual caveats: red PCG volume bounds in viewport shots, Chinese editor UI, and an unsaved indicator in some captures.

## 8. Reproduction

### Prerequisites

- UE 5.8 (tested with 5.8.4)
- Visual Studio 2022 C++ toolchain
- Windows, DX12

### Steps

1. Build `VoxellslesEditor` in Development Editor.
2. Open `HaiDao`.
3. Run `VoxelIsles.VOX006.Prepare` (or generate `PCGVolume1`).
4. Confirm the log reports a published terrain version and `source=PCGVolume_1`.
5. Run `VoxelIsles.VOX006.QueryGraph` and filter `LogVOX006Graph`.
6. Expect three rows plus `VOX006 PCG PASS`.

The public repository excludes the water material, so the ocean surface will show a missing-material fallback. Terrain and query validation do not depend on the water shader.

## 9. Open Items

| Item | Status | Why it matters |
|---|---|---|
| Cleanup/unload regression | UNKNOWN | VOX-010 A4 was not rerun; no claim of current cleanup behaviour |
| Per-process dedicated VRAM | UNKNOWN | Tooling could not isolate process VRAM |
| Mineprep redistribution rights | UNRESOLVED | Assets excluded; legal clarity still required |
| Exact five modified normal textures | Pending | MP-002 does not enumerate them in a machine-readable list |
| `SM_Block_Cube_12T` provenance | Pending | Excluded for lack of source/license record |
| Packaged build | Not performed | Verification is editor/PIE based |
| C5 reference external origin | Undocumented | Local reference data is not published |

## 10. Reporting Policy

- A feature is marked PASS only when a real run produced a log or screenshot.
- Structural Blueprint validation from a null-RHI run is not treated as gameplay proof; VOX-009 replaced it with a real-RHI regression.
- Unknown items are listed as UNKNOWN, not inferred from adjacent passes.
- Third-party shader behaviour is separated from project-owned parameter plumbing.
