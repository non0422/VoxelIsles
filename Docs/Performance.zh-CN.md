[English](Performance.md) · [简体中文](Performance.zh-CN.md) · [VoxelIsles](../README.zh-CN.md)

# 性能与证据

**2026-12-16 · HaiDao · UE 5.8.4 · Windows 11 · Ryzen 7 7735H · RTX 4060 Laptop 8 GB · 16 GB RAM · DX12 SM6**

## 01 碰撞：每块只烹制一次

首个材质节会在第二节就绪前触发烹制。延迟提交可消除重复工作，同时保持几何一致。

每组跟踪包含六次重建。`FChaosDerivedDataCooker::Build` 从 1,794 次降至 966 次（单次重建 299 → 161，减少 46%）。网格与 UV、三类实例摘要一致；164,864 条垂直射线零错误。降幅指烹制次数，不代表帧耗时。

[WD-019 · A](Evidence/A.csv) · [WD-019 · C](Evidence/C.csv) · [SHA-256 / traces](Evidence/geometry.txt)

## 02 Win64 · WD-022 R1

![Present FPS](Media/fps.png)

|1280 × 720|s|FPS|1% low|WS / VRAM (MiB)|
|---|---:|---:|---:|---:|
|[Development](Evidence/Development-present.csv)|32.76|98.93|72.53|1684 / 2224|
|[Shipping](Evidence/Shipping-present.csv)|33.51|113.78|81.78|1436 / 2225|

出生点、非前台窗口，预热约 19 秒。采集 DXGI ETW 事件 42，每进程一条交换链。首尾各去 2 秒，时间戳差除以 10,000 得毫秒。FPS 为 1,000 除以平均间隔；1% Low 取最慢 1% 的间隔均值，样本数向上取整。测量的是提交频率。Development 使用 Epic、100% 比例及固定曝光，Shipping 使用默认值，不能据此计算版本提速。

Development 的 UE CSV：游戏线程 / 渲染线程 / GPU 分别为 1.92 / 10.10 / 9.15 ms；水体主通道 0.228 ms，深度预通道 0.147 ms。因编辑器重定向器未进入烹制包，R1 直接加载 Ocean 目录中的材质实例，排除最初 WD-022 材质缺失的 Development 样本。

[Results](Evidence/results.txt) · [Development RAM](Evidence/Development-ram.csv) · [Shipping RAM](Evidence/Shipping-ram.csv) · [Cook](Evidence/cook.txt)

## 03 Editor · WD-022

完整生成 26 次。161 个分块、100,900 个地形三角形，树木 / 岩石 / 地被分别为 952 / 432 / 11,637 个实例。首次 888.09 ms，随后五次中位数 494.15 ms。生成记录依次为请求、地形、海洋、森林、岩石、地被与独立计时的总耗时（毫秒）。早期渲染 CSV 仅取 editor 行比较视角。

|[Editor](Evidence/render.csv)|FPS|1% low|GPU ms|
|---|---:|---:|---:|
|island|56.79|28.69|10.95|
|forest|46.11|22.37|18.83|
|rocks|49.0|25.74|17.62|
|shore|54.21|27.8|14.76|
|route|51.38|25.36|15.05|

[生成记录](Evidence/generation.csv)

## 04 限制与已知问题

另一次 45 轮 GC 观察中，各检查点专用显存为 1,825 MiB。GC 后私有提交量从 5,559 增至 6,050 MiB，内存保留原因待定位。



已知依赖：PCG_Island 保留一条缺失的旧生成网格 SM_Block_Cube_12T 引用。Shipping 烹制带此警告成功。可选 M_Preview 缺失时预览使用默认材质。
