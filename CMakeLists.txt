cmake_minimum_required(VERSION 3.20)

project(
  panobeauty
  VERSION 1.0.0
  DESCRIPTION "Cross-platform C++17 beauty filter & 360-degree panorama playback core library"
  HOMEPAGE_URL "https://github.com/edidada/panobeauty"
  LANGUAGES CXX)

if(APPLE)
  # The Metal backend is implemented in Objective-C++ (.mm).
  enable_language(OBJCXX)
endif()

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(PANOBEAUTY_IS_TOP_LEVEL ON)
else()
  set(PANOBEAUTY_IS_TOP_LEVEL OFF)
endif()

option(PANOBEAUTY_BUILD_TESTS "Build panobeauty unit tests" ${PANOBEAUTY_IS_TOP_LEVEL})
option(PANOBEAUTY_BUILD_CLI "Build the panobeauty_cli command line tool" ${PANOBEAUTY_IS_TOP_LEVEL})
option(PANOBEAUTY_BUILD_EXAMPLES "Build example programs" ${PANOBEAUTY_IS_TOP_LEVEL})
option(PANOBEAUTY_BUILD_APP "Build panobeauty_app (studio app) and panobeauty_bench" ${PANOBEAUTY_IS_TOP_LEVEL})
option(PANOBEAUTY_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(PANOBEAUTY_ENABLE_SANITIZERS "Enable AddressSanitizer + UndefinedBehaviorSanitizer (GCC/Clang)" OFF)

if(PANOBEAUTY_BUILD_TESTS)
  include(CTest)
endif()

if(PANOBEAUTY_ENABLE_SANITIZERS)
  if(MSVC)
    message(WARNING "PANOBEAUTY_ENABLE_SANITIZERS is not supported with MSVC; option ignored.")
  else()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# Warning configuration helper (applied privately to every target)
# ---------------------------------------------------------------------------
function(panobeauty_apply_warnings target)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(APPLE)
    set_target_properties(${target} PROPERTIES OBJCXX_EXTENSIONS OFF)
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    if(PANOBEAUTY_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Wshadow
      -Wnon-virtual-dtor
      -Wold-style-cast
      -Wcast-align
      -Wunused
      -Woverloaded-virtual
      -Wnull-dereference
      -Wdouble-promotion
      -Wformat=2)
    if(PANOBEAUTY_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endfunction()

# ---------------------------------------------------------------------------
# Library
# ---------------------------------------------------------------------------
add_library(panobeauty
  src/core/version.cpp
  src/image/image.cpp
  src/image/io.cpp
  src/beauty/beauty_params.cpp
  src/beauty/beauty_pipeline.cpp
  src/pano/camera.cpp
  src/pano/orbit_controller.cpp
  src/pano/panorama_renderer.cpp
  src/accelerator/compute.cpp
  src/accelerator/opencl_runtime.cpp)

if(APPLE)
  target_sources(panobeauty PRIVATE src/accelerator/metal_runtime.mm)
endif()

add_library(panobeauty::panobeauty ALIAS panobeauty)

target_compile_features(panobeauty PUBLIC cxx_std_17)
target_include_directories(panobeauty
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(panobeauty PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(APPLE)
  target_link_libraries(panobeauty PRIVATE "-framework Metal" "-framework Foundation")
  target_compile_definitions(panobeauty PRIVATE PANOBEAUTY_HAS_METAL=1)
  set_target_properties(panobeauty PROPERTIES
    OBJCXX_STANDARD 17
    OBJCXX_STANDARD_REQUIRED ON
    OBJCXX_EXTENSIONS OFF)
  target_compile_options(panobeauty PRIVATE
    "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
endif()
target_compile_definitions(panobeauty PUBLIC
  PANOBEAUTY_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
  PANOBEAUTY_VERSION_MINOR=${PROJECT_VERSION_MINOR}
  PANOBEAUTY_VERSION_PATCH=${PROJECT_VERSION_PATCH})

get_target_property(_panobeauty_lib_type panobeauty TYPE)
if(_panobeauty_lib_type STREQUAL "SHARED_LIBRARY")
  target_compile_definitions(panobeauty PRIVATE PANOBEAUTY_EXPORTS PUBLIC PANOBEAUTY_BUILD_SHARED)
  set_target_properties(panobeauty PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
endif()

set_target_properties(panobeauty PROPERTIES
  OUTPUT_NAME panobeauty
  POSITION_INDEPENDENT_CODE ON)

panobeauty_apply_warnings(panobeauty)

# ---------------------------------------------------------------------------
# Command line tool
# ---------------------------------------------------------------------------
if(PANOBEAUTY_BUILD_CLI)
  add_executable(panobeauty_cli apps/cli/main.cpp)
  target_link_libraries(panobeauty_cli PRIVATE panobeauty)
  panobeauty_apply_warnings(panobeauty_cli)
endif()

# ---------------------------------------------------------------------------
# Examples
# ---------------------------------------------------------------------------
if(PANOBEAUTY_BUILD_EXAMPLES)
  add_executable(panobeauty_quickstart examples/quickstart/main.cpp)
  target_link_libraries(panobeauty_quickstart PRIVATE panobeauty)
  panobeauty_apply_warnings(panobeauty_quickstart)
endif()

# ---------------------------------------------------------------------------
# Studio application + benchmark harness
# ---------------------------------------------------------------------------
if(PANOBEAUTY_BUILD_APP)
  add_subdirectory(apps/studio)
  add_subdirectory(apps/bench)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(PANOBEAUTY_BUILD_TESTS AND BUILD_TESTING)
  add_executable(panobeauty_tests
    tests/test_main.cpp
    tests/test_version.cpp
    tests/test_math.cpp
    tests/test_image.cpp
    tests/test_beauty.cpp
    tests/test_pano.cpp
    tests/test_orbit_controller.cpp
    tests/test_compute.cpp)
  target_link_libraries(panobeauty_tests PRIVATE panobeauty)
  panobeauty_apply_warnings(panobeauty_tests)
  add_test(NAME panobeauty_tests COMMAND panobeauty_tests)

  if(PANOBEAUTY_BUILD_CLI)
    add_test(NAME cli_version COMMAND panobeauty_cli --version)
    add_test(NAME cli_help COMMAND panobeauty_cli --help)
    add_test(NAME cli_unknown_command COMMAND panobeauty_cli definitely-not-a-command)
    set_tests_properties(cli_unknown_command PROPERTIES WILL_FAIL TRUE)
  endif()

  if(PANOBEAUTY_BUILD_EXAMPLES)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/quickstart_out")
    add_test(NAME quickstart_smoke COMMAND panobeauty_quickstart
             WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/quickstart_out")
  endif()

  if(PANOBEAUTY_BUILD_APP)
    add_test(NAME bench_quick COMMAND panobeauty_bench --quick --check
             --output-dir "${CMAKE_CURRENT_BINARY_DIR}/bench_quick_out")
    if(NOT WIN32 AND NOT APPLE)
      add_test(NAME app_smoke COMMAND panobeauty_app --frames 2 --width 320 --height 180
               --screenshot "${CMAKE_CURRENT_BINARY_DIR}/app_smoke.png")
      set_tests_properties(app_smoke PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
  endif()
endif()

# ---------------------------------------------------------------------------
# Install / package config
# ---------------------------------------------------------------------------
set(PANOBEAUTY_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/panobeauty"
    CACHE STRING "Install directory for the panobeauty CMake package files")

install(TARGETS panobeauty
  EXPORT panobeautyTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(PANOBEAUTY_BUILD_CLI)
  install(TARGETS panobeauty_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

configure_package_config_file(
  cmake/panobeautyConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/panobeautyConfig.cmake"
  INSTALL_DESTINATION "${PANOBEAUTY_CMAKE_INSTALL_DIR}")

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/panobeautyConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/panobeautyConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/panobeautyConfigVersion.cmake"
  DESTINATION "${PANOBEAUTY_CMAKE_INSTALL_DIR}")

install(EXPORT panobeautyTargets
  FILE panobeautyTargets.cmake
  NAMESPACE panobeauty::
  DESTINATION "${PANOBEAUTY_CMAKE_INSTALL_DIR}")