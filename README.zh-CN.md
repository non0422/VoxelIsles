[English](README.md) · [简体中文](README.zh-CN.md)

# VoxelIsles
**Unreal Engine 5.8.4  /  Technical Art  /  C++ · PCG · Slate · HLSL**

同一份高度场决定方块海岸、水线和三层生态分布。在编辑器中改变岛形，树木、岩石和地被会按新地表重新选址。

![HaiDao · Forest](Docs/Media/forest.png)

**[↓ Win64 Shipping](https://github.com/non0422/VoxelIsles/releases/tag/v1.0.0)**  ·  [技术拆解](Docs/Design.zh-CN.md)  ·  [性能证据](Docs/Performance.zh-CN.md)  ·  [来源与授权](THIRD_PARTY_NOTICES.zh-CN.md)

| 整岛轮廓 | 岩石分布 |
|---|---|
| ![Island](Docs/Media/island.png) | ![Rocks](Docs/Media/rocks.png) |
| **成品 · 海滩** | **成品 · 内陆** |
| ![Coast](Docs/Media/coast.png) | ![Trees](Docs/Media/inland.png) |

## 技术看点

- **[C5](Source/Voxellsles/Terrain/IslandHeightfield.cpp)** — 五层噪声塑造岛形。仅合并兼容的水平面，保留阶梯轮廓；161 个分块共 100,900 个地形三角形。
- **[PCG](Source/Voxellsles/WorldDecoration)** — 实测场景包含 952 棵树、432 块岩石和 11,637 个地被实例。根部限制近邻放置，树冠改变局部环境。
- **[Ocean V10](Content/VoxelIsles/Ocean/Materials)** — 单层水体叠加三层流动法线，以深度遮罩限制动态泡沫范围，让水下沙块轮廓清晰。
- **[Toolkit](Source/Voxellsles/Toolkit.cpp)** — 草稿预览跳过碰撞，支持逐项覆盖与按需更新。首次完整生成耗时 888 ms，随后五次中位数为 494 ms。

## 运行与编辑

1. **Windows x64** · 下载 Release 中的成品 ZIP，按 SHA256SUMS.txt 校验，完整解压并运行 `Voxellsles.exe`。使用支持 DX12 / SM6 的显卡。成品进入 HaiDao；创作面板仅在编辑器中提供。
2. **UE 5.8.4** · 克隆仓库。安装 Visual Studio 2022 的“使用 C++ 的游戏开发”工作负载及 Windows SDK。右键 `Voxellsles.uproject` 生成工程文件，以 Development Editor / Win64 构建 `VoxellslesEditor`，再打开工程。保留描述文件列出的插件。
3. **`/Game/HaiDao/Map/HaiDao`** · 在编辑器控制台执行 `VoxelIsles.Toolkit`。冷启动先用 **Generate All**，再进入 PIE。关闭自动更新后可覆盖地形种子并点击 **Update**，待地被生成完毕后对比。

工程名和可执行文件沿用原拼写 `Voxellsles`。已知烹制警告与内存限制见性能文档。
