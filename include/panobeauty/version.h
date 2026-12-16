#pragma once

// Version macros are injected by CMake as PUBLIC compile definitions so that
// there is a single source of truth: the `project(panobeauty VERSION x.y.z)`
// declaration in the top-level CMakeLists.txt.

#define PANOBEAUTY_STRINGIFY_IMPL(x) #x
#define PANOBEAUTY_STRINGIFY(x) PANOBEAUTY_STRINGIFY_IMPL(x)

#if !defined(PANOBEAUTY_VERSION_MAJOR) || !defined(PANOBEAUTY_VERSION_MINOR) || \
    !defined(PANOBEAUTY_VERSION_PATCH)
#  error "panobeauty version macros must be provided by the build system"
#endif

#define PANOBEAUTY_VERSION_STRING                              \
  PANOBEAUTY_STRINGIFY(PANOBEAUTY_VERSION_MAJOR)               \
  "." PANOBEAUTY_STRINGIFY(PANOBEAUTY_VERSION_MINOR)           \
      "." PANOBEAUTY_STRINGIFY(PANOBEAUTY_VERSION_PATCH)

#include "panobeauty/export.h"

namespace panobeauty {

/// Library version as a "major.minor.patch" string, e.g. "1.0.0".
PANOBEAUTY_API const char* version_string() noexcept;

/// Numeric version components (also available as macros above).
PANOBEAUTY_API int version_major() noexcept;
PANOBEAUTY_API int version_minor() noexcept;
PANOBEAUTY_API int version_patch() noexcept;

}  // namespace panobeauty