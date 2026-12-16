vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_git(
  OUT_SOURCE_PATH SOURCE_PATH
  URL https://github.com/edidada/panobeauty.git
  REF da7ce872fdd79f8342e99c20b14d72ff9204775e
  HEAD_REF main
)

vcpkg_cmake_configure(
  SOURCE_PATH "${SOURCE_PATH}"
  OPTIONS
    -DPANOBEAUTY_BUILD_TESTS=OFF
    -DPANOBEAUTY_BUILD_EXAMPLES=OFF
    -DPANOBEAUTY_BUILD_APP=OFF
    -DPANOBEAUTY_BUILD_CLI=ON
    -DPANOBEAUTY_WARNINGS_AS_ERRORS=ON
)

vcpkg_cmake_install()

vcpkg_cmake_config_fixup(
  PACKAGE_NAME panobeauty
  CONFIG_PATH lib/cmake/panobeauty
)

vcpkg_copy_tools(
  TOOL_NAMES panobeauty_cli
  AUTO_CLEAN
)

file(REMOVE_RECURSE
  "${CURRENT_PACKAGES_DIR}/debug/include"
  "${CURRENT_PACKAGES_DIR}/debug/share"
)

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")