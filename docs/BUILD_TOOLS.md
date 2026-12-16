# 构建工具分支

本分支（`conan2`）在保持 CMake 为主构建系统的基础上，额外提供 **Conan 2** 配方，便于按包消费或本地一键构建、测试、打包。

| 分支 | 构建工具 | 关键文件 | 专用 CI |
|---|---|---|---|
| `main` | CMake ≥ 3.20（参考实现） | `CMakeLists.txt`、`CMakePresets.json` | `.github/workflows/ci.yml` |
| `conan2` | Conan 2 + CMake | `conanfile.py`、`test_package/` | `.github/workflows/conan2.yml` |
| `xmake` | xmake ≥ 2.8 | `xmake.lua` | `.github/workflows/xmake.yml` |
| `vcpkg` | vcpkg 端口 + CMake | `ports/panobeauty/` | `.github/workflows/vcpkg.yml` |

## Conan 2 用法

```bash
python -m pip install "conan>=2.0"
conan profile detect --force

# 构建 + 运行单元测试/冒烟测试 + 打包 + test_package 消费验证
conan create . -s build_type=Release -o "panobeauty/*:with_tests=True" -o "panobeauty/*:with_app=True"

# 只打包静态/动态库与 CLI（默认选项）
conan create . -s build_type=Release -o "panobeauty/*:shared=True"

# 本地开发构建（等效 CMake）
conan build . -s build_type=Debug -o "panobeauty/*:with_tests=True"
```

配方选项：`shared`、`with_cli`（默认开）、`with_app`（studio 应用与基准）、`with_tests`、`with_examples`、`warnings_as_errors`（默认开）。`test_package` 通过 `find_package(panobeauty 1.0 CONFIG REQUIRED)` 链接 `panobeauty::panobeauty` 验证安装导出。

CI（`.github/workflows/conan2.yml`）在 Ubuntu（静态 + 测试 + 应用、动态库 + 测试）、macOS（静态 + 测试 + 应用）、Windows（静态 + 测试 + 应用）上执行 `conan create`。