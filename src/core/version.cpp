#include "panobeauty/version.h"

namespace panobeauty {

const char* version_string() noexcept { return PANOBEAUTY_VERSION_STRING; }
int version_major() noexcept { return PANOBEAUTY_VERSION_MAJOR; }
int version_minor() noexcept { return PANOBEAUTY_VERSION_MINOR; }
int version_patch() noexcept { return PANOBEAUTY_VERSION_PATCH; }

}  // namespace panobeauty