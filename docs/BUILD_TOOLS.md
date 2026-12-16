# 构建工具分支

本分支（`xmake`）在保持 CMake 为主构建系统的基础上，额外提供 **xmake** 工程脚本，支持 Windows / macOS / Linux 三端直接构建库、CLI、studio 应用、基准与测试。

| 分支 | 构建工具 | 关键文件 | 专用 CI |
|---|---|---|---|
| `main` | CMake ≥ 3.20（参考实现） | `CMakeLists.txt`、`CMakePresets.json` | `.github/workflows/ci.yml` |
| `conan2` | Conan 2 + CMake | `conanfile.py`、`test_package/` | `.github/workflows/conan2.yml` |
| `xmake` | xmake ≥ 2.8 | `xmake.lua` | `.github/workflows/xmake.yml` |
| `vcpkg` | vcpkg 端口 + CMake | `ports/panobeauty/` | `.github/workflows/vcpkg.yml` |

## xmake 用法

```bash
# 配置（debug 或 release）
xmake f -y -m release

# 构建全部目标：panobeauty、panobeauty_cli、panobeauty_quickstart、
# panobeauty_studio_core、panobeauty_app、panobeauty_bench、panobeauty_tests
xmake build -y -a

# 运行测试与冒烟
xmake run panobeauty_tests
xmake run panobeauty_cli --version
xmake run panobeauty_bench --quick --check --output-dir bench-quick

# 应用（Linux 为无窗口命令行形态）
xmake run panobeauty_app --mode pano --yaw 140 --pitch 8 --width 960 --height 540 --frames 2 --screenshot app_pano.png
```

目标平台差异：

- Windows：`panobeauty_app` 为 Win32 窗口程序（`win32_main.cpp`，`/SUBSYSTEM:WINDOWS`，链接 `user32`、`gdi32`）
- macOS：`panobeauty_app` 为 AppKit 窗口程序（`macos_main.mm`，`-fobjc-arc -fobjc-weak`，链接 `Cocoa`、`CoreGraphics`、`QuartzCore`）
- Linux：`panobeauty_app` 为无窗口命令行形态（`headless_main.cpp`）

CI（`.github/workflows/xmake.yml`）在 Ubuntu / macOS / Windows × Debug/Release 上执行配置、全目标构建、单元测试、CLI 冒烟、快速基准门禁与 Linux 应用无窗口冒烟。