#include "panobeauty/beauty/beauty_params.h"

#include <stdexcept>
#include <string>

namespace panobeauty {
namespace {

void validate_unit(double value, const char* name) {
  if (!is_finite(value) || value < 0.0 || value > 1.0) {
    throw std::invalid_argument(std::string("BeautyParams: ") + name + " must be inside [0, 1]");
  }
}

}  // namespace

void BeautyParams::validate() const {
  validate_unit(skin_smoothing, "skin_smoothing");
  validate_unit(whitening, "whitening");
  validate_unit(rosy, "rosy");
  validate_unit(sharpen, "sharpen");
  validate_unit(slim_face, "slim_face");
  validate_unit(big_eyes, "big_eyes");
}

bool BeautyParams::operator==(const BeautyParams& other) const noexcept {
  return skin_smoothing == other.skin_smoothing && whitening == other.whitening &&
         rosy == other.rosy && sharpen == other.sharpen && slim_face == other.slim_face &&
         big_eyes == other.big_eyes;
}

}  // namespace panobeauty