-- xmake build script for panobeauty (branch: xmake)
-- Usage: xmake f -m release && xmake build -a && xmake run panobeauty_tests

set_project("panobeauty")
set_version("1.0.0", { soname = true })
set_xmakever("2.8.0")
set_languages("c++17")
set_license("MIT")

add_rules("mode.debug", "mode.release")

local function panobeauty_warnings(target)
  if is_plat("windows") then
    add_cxflags("/W4", "/permissive-", "/utf-8", "/Zc:__cplusplus", "/WX", { private = true })
  else
    add_cxflags(
      "-Wall", "-Wextra", "-Wpedantic", "-Wshadow", "-Wnon-virtual-dtor",
      "-Wold-style-cast", "-Wcast-align", "-Wunused", "-Woverloaded-virtual",
      "-Wnull-dereference", "-Wdouble-promotion", "-Wformat=2", "-Werror",
      { private = true }
    )
  end
end

target("panobeauty")
  set_kind("static")
  add_files(
    "src/core/version.cpp",
    "src/image/image.cpp",
    "src/image/io.cpp",
    "src/beauty/beauty_params.cpp",
    "src/beauty/beauty_pipeline.cpp",
    "src/pano/camera.cpp",
    "src/pano/orbit_controller.cpp",
    "src/pano/panorama_renderer.cpp"
  )
  add_includedirs("include", { public = true })
  add_defines(
    "PANOBEAUTY_VERSION_MAJOR=1",
    "PANOBEAUTY_VERSION_MINOR=0",
    "PANOBEAUTY_VERSION_PATCH=0",
    { public = true }
  )
  set_policy("build.c++.modules", false)
  add_cxflags("-fPIC", { force = true })
  if not is_plat("windows") then
    panobeauty_warnings("panobeauty")
  else
    panobeauty_warnings("panobeauty")
  end

target("panobeauty_cli")
  set_kind("binary")
  add_files("apps/cli/main.cpp")
  add_deps("panobeauty")
  panobeauty_warnings("panobeauty_cli")

target("panobeauty_quickstart")
  set_kind("binary")
  add_files("examples/quickstart/main.cpp")
  add_deps("panobeauty")
  panobeauty_warnings("panobeauty_quickstart")

target("panobeauty_studio_core")
  set_kind("static")
  add_files(
    "apps/studio/src/demo_scene.cpp",
    "apps/studio/src/png_writer.cpp",
    "apps/studio/src/studio_app.cpp"
  )
  add_includedirs("apps/studio/include", { public = true })
  add_deps("panobeauty", { public = true })
  panobeauty_warnings("panobeauty_studio_core")

target("panobeauty_app")
  set_kind("binary")
  add_deps("panobeauty_studio_core")
  if is_plat("windows") then
    add_files("apps/studio/platform/win32_main.cpp")
    add_syslinks("user32", "gdi32")
    add_ldflags("/SUBSYSTEM:WINDOWS", { force = true })
    panobeauty_warnings("panobeauty_app")
  elseif is_plat("macosx") or is_plat("macos") then
    add_files("apps/studio/platform/macos_main.mm")
    add_cxflags("-fobjc-arc", "-fobjc-weak")
    add_frameworks("Cocoa", "CoreGraphics", "QuartzCore")
    set_encodings("utf-8")
  else
    add_files("apps/studio/platform/headless_main.cpp")
    panobeauty_warnings("panobeauty_app")
  end

target("panobeauty_bench")
  set_kind("binary")
  add_files("apps/bench/bench_main.cpp", "apps/bench/metrics.cpp")
  add_deps("panobeauty_studio_core")
  panobeauty_warnings("panobeauty_bench")

target("panobeauty_tests")
  set_kind("binary")
  add_files(
    "tests/test_main.cpp",
    "tests/test_version.cpp",
    "tests/test_math.cpp",
    "tests/test_image.cpp",
    "tests/test_beauty.cpp",
    "tests/test_pano.cpp",
    "tests/test_orbit_controller.cpp"
  )
  add_deps("panobeauty")
  panobeauty_warnings("panobeauty_tests")