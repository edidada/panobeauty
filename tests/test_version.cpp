#include <cstring>
#include <string>

#include "panobeauty/version.h"
#include "test_framework.hpp"

PB_TEST(version, string_and_components) {
  PB_CHECK_EQ(std::string(panobeauty::version_string()), std::string(PANOBEAUTY_VERSION_STRING));
  PB_CHECK_EQ(panobeauty::version_major(), PANOBEAUTY_VERSION_MAJOR);
  PB_CHECK_EQ(panobeauty::version_minor(), PANOBEAUTY_VERSION_MINOR);
  PB_CHECK_EQ(panobeauty::version_patch(), PANOBEAUTY_VERSION_PATCH);
  PB_CHECK_EQ(std::strlen(panobeauty::version_string()) > 0U, true);
}