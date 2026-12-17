[English](Performance.md) · [简体中文](Performance.zh-CN.md) · [VoxelIsles](../README.md)

# Performance and evidence

**2026-12-16 · HaiDao · UE 5.8.4 · Windows 11 · Ryzen 7 7735H · RTX 4060 Laptop 8 GB · 16 GB RAM · DX12 SM6**

## 01 Collision: one cook per chunk

The first section triggered a cook before the second was ready. Deferring it preserved the geometry while cutting redundant work.

Six rebuilds per trace. `FChaosDerivedDataCooker::Build` calls fell from 1,794 to 966 (299 → 161 per rebuild, −46%). Mesh/UV and three instance hashes match; 164,864 vertical rays returned zero errors. This is a reduction in cook count, not frame time.

[WD-019 · A](Evidence/A.csv) · [WD-019 · C](Evidence/C.csv) · [SHA-256 / traces](Evidence/geometry.txt)

## 02 Win64 · WD-022 R1

![Present FPS](Media/fps.png)

|1280 × 720|s|FPS|1% low|WS / VRAM (MiB)|
|---|---:|---:|---:|---:|
|[Development](Evidence/Development-present.csv)|32.76|98.93|72.53|1684 / 2224|
|[Shipping](Evidence/Shipping-present.csv)|33.51|113.78|81.78|1436 / 2225|

Spawn view in background windows, ~19 s warmup. DXGI ETW event 42, one swap chain per process. Trim 2 s at each end; successive timestamp differences / 10,000 give milliseconds. FPS = 1,000 / mean interval. For 1% low use the slowest 1%, rounded up. This measures submissions, not scanout. Development used Epic, 100% and fixed exposure; Shipping used defaults. These are not matched speedup tests.

Development UE CSV: Game / Render / GPU 1.92 / 10.10 / 9.15 ms. Water main pass 0.228 ms, depth prepass 0.147 ms. R1 loads the material instance directly from the Ocean folder because the editor redirector was absent from the cook. The initial WD-022 Development water capture is excluded.

[Results](Evidence/results.txt) · [Development RAM](Evidence/Development-ram.csv) · [Shipping RAM](Evidence/Shipping-ram.csv) · [Cook](Evidence/cook.txt)

## 03 Editor · WD-022

26 full generations · 161 chunks · 100,900 terrain triangles · 952 trees / 432 rocks / 11,637 ground-cover instances. First 888.09 ms, next five median 494.15 ms. The generation log lists request, terrain, ocean, forest, rock, ground cover and total ms; the total is measured separately. Use only the editor rows in the earlier render CSV for view comparisons.

|[Editor](Evidence/render.csv)|FPS|1% low|GPU ms|
|---|---:|---:|---:|
|island|56.79|28.69|10.95|
|forest|46.11|22.37|18.83|
|rocks|49.0|25.74|17.62|
|shore|54.21|27.8|14.76|
|route|51.38|25.36|15.05|

[Generation log](Evidence/generation.csv)

## 04 Limits and known issues

A separate 45-run GC series retained 1,825 MiB dedicated GPU memory at the checkpoints. Private commit after GC rose from 5,559 to 6,050 MiB. Retention remains unresolved.



Known dependency: PCG_Island retains a missing generated SM_Block_Cube_12T reference. Shipping cook succeeded with this warning. The optional M_Preview material also has a default-material fallback.
