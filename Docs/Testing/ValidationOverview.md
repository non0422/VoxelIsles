[English](ValidationOverview.md) | [简体中文](ValidationOverview.zh-CN.md)

[← Docs Home](../README.md) · [Architecture](../Architecture/SystemArchitecture.md) · [Validation](ValidationOverview.md)

# Validation Overview

## 1. Overview

This page summarises what was verified, how it was verified, and what remains open. It is a condensed public record; the internal working project contains the full logs, CSV files, and capture sets.

The scope is the VoxelIsles UE 5.8 plugin as exercised in the editor and in PIE: terrain generation, chunk mesh extraction, materials and parameter overrides, chunk lifecycle, the terrain registry and Blueprint API, PCG queries, and ocean parameter binding. Dedicated per-process VRAM, the post-A4 cleanup regression, and a standalone packaged build are outside what the available evidence can confirm; those items are listed in §5.

Complete test matrix:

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

## 2. Implementation

### Test environment

- UE 5.8 (tested with 5.8.4)
- Visual Studio 2022 C++ toolchain
- Windows, DX12

### Reproduction steps

1. Build `VoxellslesEditor` in Development Editor.
2. Open `HaiDao`.
3. Run `VoxelIsles.VOX006.Prepare` (or generate `PCGVolume1`).
4. Confirm the log reports a published terrain version and `source=PCGVolume_1`.
5. Run `VoxelIsles.VOX006.QueryGraph` and filter `LogVOX006Graph`.
6. Expect three rows plus `VOX006 PCG PASS`.

The public repository excludes the water material, so the ocean surface will show a missing-material fallback. Terrain and query validation do not depend on the water shader.

### Measurement method

C5 parity compares the project's C++ generator (SplitMix64 + Catmull-Rom) against a NumPy PCG64 + SciPy cubic-spline reference on a 512 × 512 grid at seed 24680. The two implementations are structurally equivalent but not bit-identical, so the comparison is reported as difference metrics and accepted on tolerance rather than byte equality.

### Screenshot integrity

Each published screenshot was captured from a real UE 5.8 editor session, visually inspected during this release pass, and hashed over the file bytes; the recorded value is the first eight hex digits of the SHA-256 digest. File name, resolution, and hash prefix are listed in §4.6. Known visual caveats: red PCG volume bounds in viewport shots, Chinese editor UI, and an unsaved indicator in some captures.

## 3. Key Features

What each test class establishes:

| Area | What it proves |
|---|---|
| C5 parity | The C++ generator tracks the NumPy/SciPy reference within the accepted tolerance; byte-for-byte parity is not claimed. |
| Determinism | Repeating a signature reproduces the same published output. |
| Scale | Both 256 m and 512 m islands pass acceptance. |
| Surface extraction | Hidden-face culling yields the expected chunk, quad, and triangle counts. |
| Preview mesh | The preview is a single-surface, single-component mesh with no collision. |
| Materials | All 11 terrain parameters apply. |
| Overrides | All 15 parameter overrides take effect. |
| Lifecycle | Chunk and collision release reduces the working set. |
| Registry and Blueprint API | Publish, version, and dirty-state semantics plus the 26-row query work under real RHI in the editor. |
| PCG query and ocean binding | The query reads the published snapshot, water level matches the ocean actor, and invalid samples return zeros with false flags. |
| Ocean parameters | All nine parameters measurably change the rendered frame; this is parameter plumbing, not shader authorship. |

Cleanup after the A4 regression, per-process VRAM, and packaged builds are not proven by this set and are carried in §5.

## 4. Validation

### 4.1 C5 parity

Structurally equivalent, not bit-identical:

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

### 4.2 Registry and Blueprint regression (VOX-009)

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

### 4.3 PCG three-point query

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

### 4.4 Ocean parameters (VOX-008)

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

Performance snapshot for this run: 1 actor, 1 mesh, 1 material instance, `GenerateC5` delta 0, working set 5.260 GiB, private 7.764 GiB, GPU 6.16 ms, texture 1,360 MB, RHI budget 6,469 MB.

### 4.5 Performance snapshot

| Metric | Value |
|---|---:|
| Heightfield generation | ≈0.17 s |
| Surface extraction | ≈0.18 s |
| First full generation | ≈2.98 s |
| Warm generation | ≈1.86 s |
| PIE | 60 FPS at 1860 × 1228 |
| Triangles (default island) | 694,716 |

Single-machine measurements; not a platform benchmark.

### 4.6 Screenshot integrity

The four public screenshots were captured from a real UE 5.8 editor session and visually inspected.

| File | Resolution | SHA-256 prefix |
|---|---|---|
| `102_TerrainGeneration.png` | 2578×1458 | `137A6B28` |
| `103_ChunkMesh.png` | 2578×1458 | `B041B083` |
| `104_PCGGraph.png` | 1474×1026 | `49405424` |
| `105_PCGQueryResults.png` | 2000×364 | `95AC7B92` |

Known visual caveats: red PCG volume bounds in viewport shots, Chinese editor UI, and an unsaved indicator in some captures.

## 5. Limitations

### Open items

| Item | Status | Why it matters |
|---|---|---|
| Cleanup/unload regression | UNKNOWN | VOX-010 A4 was not rerun; no claim of current cleanup behaviour |
| Per-process dedicated VRAM | UNKNOWN | Tooling could not isolate process VRAM |
| Mineprep redistribution rights | UNRESOLVED | Assets excluded; legal clarity still required |
| Exact five modified normal textures | Pending | MP-002 does not enumerate them in a machine-readable list |
| `SM_Block_Cube_12T` provenance | Pending | Excluded for lack of source/license record |
| Packaged build | Not performed | Verification is editor/PIE based |
| C5 reference external origin | Undocumented | Local reference data is not published |

### Known gaps

- **Cleanup (A4):** VOX-010 A4 was not rerun, so cleanup/unload behaviour after that point is UNKNOWN.
- **Per-process VRAM:** dedicated VRAM could not be isolated with the available tooling; only aggregate figures are reported.
- **Packaged build:** no standalone packaged build was tested; all verification is editor/PIE based.
- **CI:** the recorded verification is manual editor/PIE runs; no CI-produced evidence is included in this record.
- **Water shader:** the third-party shader is excluded from the public repository and is not validated as project code.

### Reporting policy

- A feature is marked PASS only when a real run produced a log or screenshot.
- Structural Blueprint validation from a null-RHI run is not treated as gameplay proof; VOX-009 replaced it with a real-RHI regression.
- Unknown items are listed as UNKNOWN, not inferred from adjacent passes.
- Third-party shader behaviour is separated from project-owned parameter plumbing.

## 6. References

- [Docs Home](../README.md)
- [System Architecture](../Architecture/SystemArchitecture.md)
- [Terrain Generation](../Modules/01_TerrainGeneration.md)
- [Chunk Mesh](../Modules/02_ChunkMesh.md)
- [Terrain Data API](../Modules/03_TerrainDataAPI.md)
- [PCG Integration](../Modules/04_PCGIntegration.md)
- [Ocean System](../Modules/05_OceanSystem.md)
- [Showcase](../Showcase/README.md)
- Internal work items cited above: VOX-003, VOX-004, VOX-006, VOX-008, VOX-009, VOX-010, MP-002.
