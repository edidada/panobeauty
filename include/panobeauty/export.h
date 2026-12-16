#pragma once

// Symbol visibility / DLL export helper for panobeauty.
//
//   * Static library builds:       no macro is required, PANOBEAUTY_API is empty.
//   * Shared library builds:       CMake defines PANOBEAUTY_EXPORTS while building
//                                  the library and PANOBEAUTY_BUILD_SHARED for
//                                  every consumer of the shared target.
//
// Keeping the macro in a public header lets Windows DLL consumers and ELF/Mach-O
// consumers use the very same headers.

#if defined(PANOBEAUTY_STATIC_DEFINE)
#  define PANOBEAUTY_API
#elif defined(_WIN32) || defined(__CYGWIN__)
#  if defined(PANOBEAUTY_BUILD_SHARED)
#    if defined(PANOBEAUTY_EXPORTS)
#      define PANOBEAUTY_API __declspec(dllexport)
#    else
#      define PANOBEAUTY_API __declspec(dllimport)
#    endif
#  else
#    define PANOBEAUTY_API
#  endif
#elif defined(PANOBEAUTY_BUILD_SHARED) && defined(PANOBEAUTY_EXPORTS)
#  if defined(__GNUC__) || defined(__clang__)
#    define PANOBEAUTY_API __attribute__((visibility("default")))
#  else
#    define PANOBEAUTY_API
#  endif
#else
#  define PANOBEAUTY_API
#endif