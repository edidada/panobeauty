# panobeauty studio 应用与基准测试

`panobeauty_app` 是直接调用核心库的跨平台演示应用；`panobeauty_bench` 用同一套库代码做画质与性能量化评估，并生成 Markdown / JSON / HTML 报告。

## 1. 应用形态

| 平台 | 可执行文件形态 | 说明 |
|---|---|---|
| Windows | Win32 + GDI 窗口程序（`wWinMain`，`WIN32` 子系统） | `StretchBlt(HALFTONE)` 展示 RGBA 帧；重绘由 16 ms 定时器驱动 |
| macOS | AppKit 窗口程序（Objective-C++ + ARC，`NSView` + `NSImage`） | `isFlipped=YES` 视口，`NSTimer` 60 Hz 刷新，Cocoa 菜单支持 Cmd+Q |
| Linux | 无窗口命令行形态 | 逐帧驱动 `StudioApp`，用于 CI 冒烟、截图与无障碍环境 |

应用内界面模型在 `apps/studio/include/panobeauty/studio/studio_app.h`（`StudioApp`），三端外壳只负责窗口与输入转发；内置合成素材由 `demo_scene.cpp` 生成（等距柱状 360° 场景、带五官与皮肤纹理的人像及关键点），PNG 截图由零依赖的 `png_writer.cpp` 输出（存储块 DEFLATE + CRC32/Adler32）。

### 功能

- **全景模式**：拖拽旋转（抓取世界语义）、松手惯性、滚轮缩放（FOV 20°–120°）、方向键持续平移；±180° 经线无缝
- **美颜模式**：大眼 0.40、瘦脸 0.35、磨皮 0.65、美白 0.35、红润 0.30、锐化 0.25；默认左右分屏对比处理前后
- **交互**：`1` 全景、`2` 美颜、`Space` 切换前后对比、`S` 保存 PNG 截图（当前工作目录 `panobeauty_screenshot.png`）
- 状态栏/窗口标题实时显示 yaw/pitch/fov 或对比状态、FPS 与快捷键提示

### 运行

```bash
# CMake 构建（三端通用）
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPANOBEAUTY_BUILD_APP=ON
cmake --build build --config Release --target panobeauty_app

# Windows：直接双击或运行 build\\apps\\studio\\Release\\panobeauty_app.exe
# macOS：./build/apps/studio/panobeauty_app

# Linux / 无窗口模式
./build/apps/studio/panobeauty_app --mode pano --yaw 140 --pitch 8 --width 960 --height 540 --frames 2 --screenshot app_pano.png
./build/apps/studio/panobeauty_app --mode beauty --width 960 --height 540 --frames 1 --screenshot app_beauty.png
```

无窗口参数：`--width`、`--height`、`--mode pano|beauty`、`--compare 0|1`、`--yaw/--pitch/--roll/--fov`、`--frames`、`--screenshot <path.png|path.ppm>`、`--help`、`--version`。

## 2. 基准测试（`panobeauty_bench`）

```bash
# 冒烟（小分辨率、性能项不参与门禁；CTest 中为 bench_quick）
./build/apps/bench/panobeauty_bench --quick --check --output-dir bench-quick

# 完整测试（1080p 美颜、4K/8K 全景性能 + 全部画质门禁；失败返回非零）
./build/apps/bench/panobeauty_bench --check --output-dir bench-report
```

输出目录包含：`index.html`（可视化报告）、`benchmark.md`、`benchmark.json`、以及完整模式下的预览图 `pano_demo.png` / `pano_view.png` / `pano_seam.png` / `beauty_before.png` / `beauty_after.png`。CI 的 `benchmark` 作业会上传整目录为 `panobeauty-benchmark-report` 制品。

### 指标口径

- **画质**（对齐商业旗舰 SDK / 顶级全景软件的质量目标，纯 CPU 参考实现不损失精度）：
  - 美颜：肤色高频噪声抑制（dB）、五官轮廓对比度保留率（%）、非肤色区串色（0 LSB）、肤色映射量化误差（≤0.5 LSB）、大眼放大几何误差与 ROI 泄漏、瘦脸位移几何误差与远端泄漏、重复处理逐像素确定性及 Alpha 不变
  - 全景：对独立实现的解析参考场做 RGB PSNR 与 luma SSIM（斜视角 + ±180° 接缝视角）、天顶极区中心采样误差
- **性能**（当前为运行时选定的计算后端：`Auto` 在 macOS 优先 Metal GPU、Windows/Linux 优先 OpenCL GPU，否则原生多线程 CPU；可通过 `--backend auto|cpu|gpu` 指定，CI 基准作业运行原生多线程 CPU，OpenCL 路径由 POCL 作业验证，macOS CI 同时执行 Metal 设备探测与内核一致性测试）：
  - 美颜：1080p 全流程与轻量档单帧耗时、吞吐（MP/s）
  - 全景：4096×2048 → 1920×1080、8192×4096 → 1920×1080 单帧耗时与输出吞吐（MP/s）
- **交互**：360° 整圈拖拽回中误差、松手惯性自然停止时间

> 行业顶级参考为商业 GPU 管线的公开规格/目标档位（1080p 美颜 60fps ≈ 16.67 ms/帧、8K 全景 → 1080p 60fps 预算 16.67 ms/帧、重投影 PSNR ≥ 38 dB 等），CPU 单线程耗时与 GPU 帧时间不是同硬件直接对比。

### 最新完整基准结果

来源：GitHub Actions `ubuntu-latest`（4 逻辑核）Release 构建，`panobeauty_bench --check`，21 / 21 项门禁通过，结论 PASS。

| 类别 | 指标 | 实测 | 验收目标 |
|---|---|---:|---|
| 美颜·画质 | 肤色磨皮降噪量 | 10.88 dB | ≥ 4.00 dB |
| 美颜·画质 | 磨皮后五官轮廓对比度保留率 | 95.1 % | ≥ 60.0% |
| 美颜·画质 | 非肤色区域串色最大误差 | 0 LSB | ≤ 0 LSB |
| 美颜·画质 | 美白/红润肤色映射量化误差 | 0.40 LSB | ≤ 0.50 LSB |
| 美颜·画质 | 大眼几何放大误差 | 1.11 % | ≤ 3.00% |
| 美颜·画质 | 大眼 ROI 外像素改动数 | 0 px | ≤ 0 px |
| 美颜·画质 | 瘦脸轮廓位移误差 | 0.47 % | ≤ 5.00% |
| 美颜·画质 | 瘦脸远端区域改动误差 | 0 LSB | ≤ 0 LSB |
| 美颜·画质 | 重复处理逐像素一致且 Alpha 不变 | 1 bool | ≥ 1 |
| 美颜·性能 | 1080p 全流程单帧耗时（CPU 单线程，含拷贝） | 220.03 ms | ≤ 1500 ms（CPU 基线门槛） |
| 美颜·性能 | 1080p 全流程吞吐 | 9.42 MP/s | ≥ 1.30 MP/s |
| 美颜·性能 | 1080p 轻量档（提亮+红润）单帧耗时 | 24.61 ms | ≤ 600 ms（CPU 基线门槛） |
| 美颜·性能 | 与 1080p 60fps 预算(16.67 ms)差距倍数 | 13.2 x | 仅记录 |
| 全景·画质 | 重投影 PSNR（斜视角 yaw 37° / pitch 12° / roll 5°） | 62.60 dB | ≥ 38.00 dB |
| 全景·画质 | 重投影 SSIM | 0.9998 | ≥ 0.9800 |
| 全景·画质 | ±180° 经线接缝视角 PSNR | 62.37 dB | ≥ 38.00 dB |
| 全景·画质 | 天顶极区中心像素最大通道误差 | 0.20 LSB | ≤ 16.00 LSB |
| 全景·性能 | 4096×2048 → 1920×1080 单帧耗时（CPU 单线程） | 176.79 ms | ≤ 1200 ms（CPU 基线门槛） |
| 全景·性能 | 4096×2048 → 1920×1080 输出吞吐 | 11.73 MP/s | ≥ 1.50 MP/s |
| 全景·性能 | 8192×4096 → 1920×1080 单帧耗时（CPU 单线程） | 180.96 ms | ≤ 2000 ms（CPU 基线门槛） |
| 全景·性能 | 4K→1080p 与 60fps 预算(16.67 ms)差距倍数 | 10.6 x | 仅记录 |
| 交互 | 360° 整圈拖拽回中误差 | 0.00000000 deg | ≤ 0.000001 deg |
| 交互 | 惯性滑动自然停止时间 | 2.17 s | ≤ 5.00 s |

说明：

- 画质指标均对齐商业旗舰 SDK 的目标：磨皮在压低噪声 10.88 dB 的同时保留 95.1% 五官边缘对比度，ROI 外零改动；全景重投影与 ±180° 接缝 PSNR 均超过 62 dB，远高于 38 dB 目标。
- 性能早期为 CPU 单线程参考基线（美颜 1080p 约 220 ms、4K/8K 全景 → 1080p 约 177–181 ms）；本版本已加入运行时动态 Metal（macOS）/ OpenCL GPU 后端与 CPU 多线程按行并行，历史数字仅作对照，最新数据以报告中的 `backend_label` 与实测列为准。
- `panobeauty_bench --backend gpu` 可在具备 GPU 的设备上强制走 GPU 内核（macOS 使用 Metal，Windows/Linux 使用 OpenCL，CI 的 POCL 用于验证 OpenCL 路径）；`panobeauty_cli devices` 查看设备探测与后端选择结果。