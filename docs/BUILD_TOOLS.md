# 构建工具分支

本分支（`vcpkg`）在保持 CMake 为主构建系统的基础上，额外提供 **vcpkg 端口**（`ports/panobeauty/`），可通过 overlay 或提交到私有/个人 registry 的方式用 vcpkg 构建与消费。

| 分支 | 构建工具 | 关键文件 | 专用 CI |
|---|---|---|---|
| `main` | CMake ≥ 3.20（参考实现） | `CMakeLists.txt`、`CMakePresets.json` | `.github/workflows/ci.yml` |
| `conan2` | Conan 2 + CMake | `conanfile.py`、`test_package/` | `.github/workflows/conan2.yml` |
| `xmake` | xmake ≥ 2.8 | `xmake.lua` | `.github/workflows/xmake.yml` |
| `vcpkg` | vcpkg 端口 + CMake | `ports/panobeauty/` | `.github/workflows/vcpkg.yml` |

## vcpkg 用法

```bash
# 安装端口（overlay，无需修改 vcpkg 官方 ports 目录）
vcpkg install panobeauty --overlay-ports=/path/to/panobeauty/ports

# 查看安装结果
vcpkg list panobeauty

# 在 CMake 工程中消费（Linux / macOS）
cmake -S examples/consumer -B consumer-build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build consumer-build
./consumer-build/panobeauty_consumer

# Windows（使用默认 Visual Studio 生成器，与 vcpkg 端口保持一致）
cmake -S examples/consumer -B consumer-build ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake"
cmake --build consumer-build --config Release
consumer-build\Release\panobeauty_consumer.exe
```

端口说明（`ports/panobeauty/`）：

- `vcpkg.json`：版本 1.0.0、MIT、仅依赖宿主工具 `vcpkg-cmake` / `vcpkg-cmake-config`
- `portfile.cmake`：`vcpkg_check_linkage(ONLY_STATIC_LIBRARY)`；`vcpkg_from_git` 固定拉取 main 提交 `da7ce87`；CMake 仅构建并安装 `panobeauty` 库与 `panobeauty_cli`（关闭测试、示例与 studio 应用）；修正 CMake 配置路径、复制 CLI 工具并安装版权文件
- 导出目标：`find_package(panobeauty 1.0 CONFIG REQUIRED)` → `panobeauty::panobeauty`，CLI 为 `tools/panobeauty/panobeauty_cli`

CI（`.github/workflows/vcpkg.yml`）在 Ubuntu / macOS / Windows 上使用预装或自举的 vcpkg 安装端口，再用 `examples/consumer` 结合 vcpkg 工具链构建并运行消费者程序（Linux/macOS 单配置 Release，Windows 默认 Visual Studio 生成器 `--config Release`）。