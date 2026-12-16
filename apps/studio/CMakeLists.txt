# Platform-independent studio application model + reusable demo assets/PNG writer.
add_library(panobeauty_studio_core STATIC
  src/demo_scene.cpp
  src/png_writer.cpp
  src/studio_app.cpp)
target_include_directories(panobeauty_studio_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(panobeauty_studio_core PUBLIC panobeauty)
panobeauty_apply_warnings(panobeauty_studio_core)

if(WIN32)
  add_executable(panobeauty_app WIN32 platform/win32_main.cpp)
  target_link_libraries(panobeauty_app PRIVATE panobeauty_studio_core user32 gdi32)
  panobeauty_apply_warnings(panobeauty_app)
elseif(APPLE)
  add_executable(panobeauty_app platform/macos_main.mm)
  target_link_libraries(panobeauty_app PRIVATE panobeauty_studio_core "-framework Cocoa" "-framework CoreGraphics" "-framework QuartzCore")
  target_compile_options(panobeauty_app PRIVATE -fobjc-arc -fobjc-weak)
  set_target_properties(panobeauty_app PROPERTIES
    OBJCXX_STANDARD 17
    OBJCXX_STANDARD_REQUIRED ON
    OBJCXX_EXTENSIONS OFF)
else()
  add_executable(panobeauty_app platform/headless_main.cpp)
  target_link_libraries(panobeauty_app PRIVATE panobeauty_studio_core)
  panobeauty_apply_warnings(panobeauty_app)
endif()

install(TARGETS panobeauty_app RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})