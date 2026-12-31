# panobeauty

[![CI](https://github.com/edidada/panobeauty/actions/workflows/ci.yml/badge.svg)](https://github.com/edidada/panobeauty/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.cppreference.com/w/cpp/17)
[![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey.svg)](#平台支持)

面向 **Windows / macOS / Linux** 的跨平台 C++17 **美颜滤镜** 与 **360° 全景播放** 核心库。
运行时动态检测计算设备：**macOS 优先 Metal GPU，Windows/Linux 优先 OpenCL GPU，无 GPU 自动回退原生多线程 CPU**；Metal 直接使用系统框架，OpenCL 通过运行时动态加载，零第三方运行时依赖，确定性输出、逐平台 CI 验证，可直接作为
Direct3D 11 / Metal / OpenGL ES 外壳或命令行批处理的核心算法层。

- **计算后端（`panobeauty::Compute`）**：`ComputeBackend::{Auto, Cpu, Gpu}`，`Auto` 在 macOS 优先 Metal GPU、Windows/Linux 优先 OpenCL GPU（无 GPU 则多线程 CPU）；`panobeauty_cli devices` 可查看探测结果；环境变量 `PANOBEAUTY_COMPUTE=auto|cpu|gpu`；Metal 与 OpenCL 内核均覆盖全景重投影与美颜全流程，CPU 侧按行多线程并行（默认使用硬件线程数，上限 32）并做单遍融合优化

- **Windows**：MSVC 2022 编译，可作为 Win32 / WinUI / D3D11 播放器外壳的算法核心
- **macOS**：AppleClang（Xcode 或 CMake GUI）编译，核心库内置 Metal 计算后端（Objective-C++/ARC），可与 Objective-C++ / AppKit 外壳混编
- **Linux**：GCC / Clang 命令行构建，直接使用 `panobeauty_cli` 做批处理

---

## 特性

### 美颜（`panobeauty::BeautyPipeline`）

- 基于人脸关键点的 **大眼放大**（单眼 / 双眼径向放大形变）与 **下颌线瘦脸**（多点径向收缩形变），
  逆向映射 + 双线性采样，半径外像素严格不变
- YCbCr 规则提取肤色区域并羽化，**双边滤波**仅作用于皮肤像素，保留五官边缘
- **美白**、**红润** 肤色调校，肤色掩码外像素保持逐位不变
- 全局 **USM 锐化**
- 所有参数 `[0, 1]` 且严格校验；相同输入必得相同输出

### 全景播放（`Camera` / `PanoramaRenderer` / `OrbitController`）

- 等距柱状（equirectangular）全景 `RGBA8` 纹理 → 透视视口渲染
- 完整相机模型：yaw 环绕、pitch 限位（±85°）、roll、垂直 FOV `[20°, 120°]`，非有限输入抛异常
- 双线性采样：水平方向环绕（经度 ±180° 接缝无缝），垂直方向夹紧
- 平台无关的轨道控制器：指针拖拽（抓取世界语义）、松手惯性衰减、滚轮缩放、方向键持续平移
- 不依赖任何窗口系统：Windows 鼠标消息、macOS `NSEvent`、Linux 终端均可直接驱动

### 图像与工程化

- `panobeauty::Image`：紧凑 RGBA8 图像容器，边界检查访问 + 非检查快路径
- 二进制 PPM (P6) / PGM (P5) 读写：注释、CRLF、任意 `maxval`（1–65535）缩放、严格错误检查
- `panobeauty_cli`：`info` / `render` / `beauty` / `devices` 子命令，支持 `--backend auto|cpu|gpu`（`metal` / `opencl` 为 `gpu` 别名）
- **`panobeauty_app`（studio 应用）**：直接调用本库的跨平台应用 —— Windows 为 Win32 + GDI 窗口程序，macOS 为 AppKit 窗口程序，Linux 为无窗口命令行形态；内置合成 360° 全景与人像素材，支持拖拽/惯性/缩放、全景与美颜模式切换、前后分屏对比、PNG 截图
- **`panobeauty_bench`（应用效果基准）**：量化美颜与全景的画质/性能/交互指标，对标国内外旗舰 GPU 管线的公开规格档位，输出 Markdown / JSON / HTML 报告与预览图；完整结果见 [docs/APP.md](docs/APP.md)
- CMake 安装导出包：`find_package(panobeauty CONFIG REQUIRED)` → `panobeauty::panobeauty`
- 零依赖单元测试套件 + `bench_quick` / `app_smoke` 冒烟测试；GitHub Actions 在 Windows / macOS / Linux 上 Debug+Release 双配置
  以 `-Werror` 编译并运行测试；另有 ASan+UBSan 作业、安装消费作业与完整基准报告作业
- 构建工具分支：`conan2`、`xmake`、`vcpkg` 分别提供对应的 Conan 2 配方、xmake 工程与 vcpkg 端口及各自 CI

---

## 平台支持

| 平台 | 推荐工具链 | CI 验证 | 典型接入方式 |
|---|---|---|---|
| Windows 10/11 x64 | MSVC 2022（Visual Studio 生成器或 Ninja） | `windows-latest` Debug + Release | 内置 Win32/GDI 应用 `panobeauty_app`；或 WinUI / Electron 原生模块；D3D11 外壳 + 本库参考核心 |
| macOS（Apple Silicon / Intel） | AppleClang（C++17 + Objective-C++），Xcode 或命令行 | `macos-latest` Debug + Release | 内置 AppKit 应用 `panobeauty_app`；或 SwiftUI 内以 Objective-C++ 封装；Metal 外壳 |
| Linux x64 | GCC 11+ / Clang 14+ | `ubuntu-latest` Debug + Release | 内置无窗口形态 `panobeauty_app`、`panobeauty_cli` 批处理，或作为服务端批处理库 |

> 平台适配（D3D11 / Metal / 窗口事件映射）见 [docs/PORTING.md](docs/PORTING.md)；应用与基准说明见 [docs/APP.md](docs/APP.md)。

---

## 快速开始

要求：CMake ≥ 3.20，支持 C++17 的编译器。无任何第三方依赖需要下载。

### 使用 CMake Presets（Linux / macOS / 已配置 Ninja 的 Windows）

```bash
cmake --preset dev-debug
cmake --build --preset dev-debug
ctest --preset dev-debug
```

### 通用命令（任意生成器，含 Windows Visual Studio 多配置生成器）

```bash
cmake -S . -B build -DPANOBEAUTY_WARNINGS_AS_ERRORS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Windows 下可以在 Visual Studio 里直接用 “Open Folder / 打开文件夹” 打开仓库根目录，
CMake 会自动读取 `CMakeLists.txt` 与 `CMakePresets.json`；macOS 下可使用
`cmake -G Xcode -S . -B build-xcode` 生成 Xcode 工程。

### 作为安装包被其他项目消费

```bash
cmake --install build --prefix /path/to/install
cmake -S examples/consumer -B consumer-build -DCMAKE_PREFIX_PATH=/path/to/install
cmake --build consumer-build
```

---

## 代码示例

### C++：美颜 + 全景

```cpp
#include "panobeauty/beauty/beauty_pipeline.h"
#include "panobeauty/image/io.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/panorama_renderer.h"

int main() {
  using namespace panobeauty;

  // --- 360 全景：从 equirect 渲染一帧透视视口 ---
  Image equirect = load_image("pano.ppm");           // 支持 .ppm / .pgm
  CameraState state;
  state.yaw_deg = 35.0;
  state.pitch_deg = 12.0;
  state.fov_deg = 90.0;
  Image view = PanoramaRenderer::render(equirect, Camera(state), 1280, 720);
  save_image("view.ppm", view);

  // --- 美颜：形变 + 磨皮 + 美白 + 红润 + 锐化 ---
  Image portrait = load_image("portrait.ppm");
  BeautyParams params;
  params.skin_smoothing = 0.6;
  params.whitening = 0.3;
  params.rosy = 0.2;
  params.sharpen = 0.4;
  params.big_eyes = 0.5;
  params.slim_face = 0.5;

  FaceGeometry geometry;
  geometry.left_eye = Vec2{58.0, 68.0};
  geometry.right_eye = Vec2{102.0, 68.0};
  geometry.jawline = {Vec2{40.0, 112.0}, Vec2{80.0, 128.0}, Vec2{120.0, 112.0}};

  BeautyPipeline(params).process(portrait, &geometry);
  save_image("portrait_beauty.ppm", portrait);
}
```

### C++：拖拽 / 滚轮 / 惯性（与窗口系统解耦）

```cpp
OrbitController controller;
controller.set_viewport(1280, 720);

controller.pointer_down(mouse_x, mouse_y);          // 鼠标左键按下
controller.pointer_move(mouse_x, mouse_y, dt_secs); // 每次 WM_MOUSEMOVE / mouseDragged
controller.pointer_up();                            // 松开，剩余速度成为惯性
controller.wheel(wheel_notches);                    // 正数放大
controller.set_pan_key(PanKey::Left, true);         // 方向键按住

// 每帧（例如 16ms）调用：
controller.update(0.016);
Image frame = PanoramaRenderer::render(equirect, controller.camera(), 1280, 720);
```

### 命令行

```bash
# 查看图像信息
panobeauty_cli info photo.ppm

# 全景：yaw 45°、pitch -10°、FOV 80°、输出 1280x720
panobeauty_cli render pano.ppm view.ppm --yaw 45 --pitch -10 --fov 80 --width 1280 --height 720

# 美颜：带关键点的大眼 + 瘦脸
panobeauty_cli beauty in.ppm out.ppm \
  --smooth 0.5 --whiten 0.3 --rosy 0.2 --sharpen 0.2 \
  --big-eyes 0.5 --slim 0.5 \
  --left-eye 58,68 --right-eye 102,68 --jaw 40,112 --jaw 80,128 --jaw 120,112

# 版本 / 帮助
panobeauty_cli --version
panobeauty_cli --help
```

### 运行 studio 应用与基准测试

```bash
# 应用：Windows / macOS 打开交互窗口；Linux 为无窗口形态（可截图）
panobeauty_app
panobeauty_app --mode pano --yaw 140 --pitch 8 --width 960 --height 540 --frames 2 --screenshot app_pano.png
panobeauty_app --mode beauty --width 960 --height 540 --frames 1 --screenshot app_beauty.png

# 应用效果基准：--check 在门禁失败时返回非零；报告输出到 bench-report/
panobeauty_bench --check --output-dir bench-report
panobeauty_bench --quick --check --output-dir bench-quick
```

应用快捷键：`1` 全景、`2` 美颜、`Space` 前后分屏对比、`S` 保存 PNG 截图；鼠标拖拽旋转、滚轮缩放、方向键平移。指标口径与最新实测结果见 [docs/APP.md](docs/APP.md)。

完整可运行的端到端示例见 [`examples/quickstart/main.cpp`](examples/quickstart/main.cpp)。

---

## 目录结构

```text
panobeauty/
├── .github/
│   ├── dependabot.yml
│   └── workflows/ci.yml          # Windows / macOS / Linux 矩阵 + ASan/UBSan + 安装消费 + 基准报告
├── apps/
│   ├── cli/main.cpp              # panobeauty_cli
│   ├── studio/                   # panobeauty_app（StudioApp 模型 + Win32 / AppKit / 无窗口外壳 + 合成素材 + PNG 写出）
│   └── bench/                    # panobeauty_bench（指标计算 + 门禁 + HTML/Markdown/JSON 报告）
├── cmake/panobeautyConfig.cmake.in
├── docs/
│   ├── ARCHITECTURE.md           # 模块设计、算法公式、错误模型、线程安全
│   ├── PORTING.md                # 接入 D3D11 / Metal / 窗口事件 / 视频解码
│   └── APP.md                    # studio 应用与基准测试说明、最新实测结果
├── examples/
│   ├── consumer/                 # find_package(panobeauty) 消费示例
│   └── quickstart/               # 合成全景 + 渲染 + 美颜端到端示例
├── include/panobeauty/
│   ├── export.h  version.h  core/math.h
│   ├── image/{image.h, io.h}
│   ├── beauty/{beauty_params.h, beauty_pipeline.h}
│   └── pano/{camera.h, orbit_controller.h, panorama_renderer.h}
├── src/{core,image,beauty,pano}/ # 实现
├── tests/                        # 零依赖单元测试（7 个源文件）
├── CMakeLists.txt
├── CMakePresets.json
├── CHANGELOG.md  CONTRIBUTING.md  SECURITY.md  LICENSE
└── README.md
```

---

## API 速览

| 头文件 | 主要符号 | 说明 |
|---|---|---|
| `panobeauty/image/image.h` | `Image`, `Rgba` | RGBA8 图像；`pixel()`/`row()` 快路径，`at()` 带边界检查 |
| `panobeauty/image/io.h` | `load_ppm`, `save_ppm`, `load_image`, `save_image`, `IoError` | P6/P5 读写与扩展名分发 |
| `panobeauty/beauty/beauty_params.h` | `BeautyParams`, `FaceGeometry` | 参数校验与关键点输入 |
| `panobeauty/beauty/beauty_pipeline.h` | `BeautyPipeline` | 就地处理：形变 → 磨皮 → 调色 → 锐化 |
| `panobeauty/pano/camera.h` | `Camera`, `CameraState`, `direction_to_equirect` | 相机姿态归一化与射线生成 |
| `panobeauty/pano/panorama_renderer.h` | `PanoramaRenderer::render` | equirect → 透视视口（双线性 + 水平环绕） |
| `panobeauty/pano/orbit_controller.h` | `OrbitController`, `PanKey` | 拖拽/惯性/滚轮/键盘交互状态机 |
| `panobeauty/core/math.h` | `Vec2`, `Vec3`, `wrap_degrees`, ... | 无依赖双精度向量数学 |
| `panobeauty/version.h` | `version_string()` 等 | 版本查询 |
| `panobeauty/studio/studio_app.h` | `StudioApp`, `StudioMode` | 应用模型：资产、输入路由、美颜/全景渲染与状态 |
| `panobeauty/studio/demo_scene.h` | `make_demo_portrait`, `make_demo_panorama` | 内置合成人像（含关键点）与 360° 场景 |
| `panobeauty/studio/png_writer.h` | `save_png` | 零依赖 PNG 编码（应用截图与基准预览） |

算法公式与设计细节见 [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)；应用与基准见 [docs/APP.md](docs/APP.md)。

---

## 质量保障

`.github/workflows/ci.yml` 在每次 push / PR 时运行：

| 作业 | 环境 | 内容 |
|---|---|---|
| `build-and-test` | ubuntu / macos / windows × Debug, Release | CMake 配置（`PANOBEAUTY_WARNINGS_AS_ERRORS=ON`）→ 构建 → 运行全部单元测试与 CLI/quickstart 冒烟测试 |
| `sanitizers` | ubuntu-latest | `-fsanitize=address,undefined -fno-sanitize-recover=all` + 泄漏检测（`detect_leaks=1`） |
| `install-consumer` | ubuntu-latest | `cmake --install` 后由独立工程 `find_package(panobeauty 1.0 CONFIG REQUIRED)` 构建并运行消费者 |
| `benchmark` | ubuntu-latest Release | `panobeauty_bench --check` 运行 21 项画质/性能/交互门禁，生成并上传 `panobeauty-benchmark-report`（HTML/Markdown/JSON + 预览图），同时验证 `panobeauty_app` 无窗口截图 |

- C++17；MSVC `/W4 /permissive- /WX`；GCC/AppleClang `-Wall -Wextra -Wpedantic -Wshadow -Wold-style-cast -Wcast-align -Wdouble-promotion -Wformat=2 -Werror`
- 测试覆盖：数学工具、PNG 无关的 PNM 解析（含畸形输入）、美颜每一阶段的效果不变量、
  相机基与射线、全景渲染方向/接缝/双线性映射、控制器拖拽/惯性/缩放/键盘/边界条件
- 无任何全局可变状态；库函数对同一输入完全确定

---

## 路线图

- [x] Metal（macOS）与 OpenCL（Windows/Linux）GPU 后端（运行时动态检测，有 GPU 用 GPU，无 GPU 自动回退多线程 CPU）与 `panobeauty_cli devices` 设备探测
- [ ] CUDA / Direct3D 11 计算着色器后端（与 CPU 参考实现保持逐像素可对照）
- [ ] NV12 / YUV420P 零拷贝输入输出
- [ ] 视频帧序列输入（FFmpeg 适配层示例：Windows Media Foundation / macOS AVFoundation）
- [ ] 等距柱状 ↔ 立方体贴图转换、VR180 / 立体左右分屏采样
- [ ] 轻量人脸关键点检测示例（可插拔推理后端，不进入核心库依赖）

---

## 许可

[MIT](LICENSE) © 2026 edidada