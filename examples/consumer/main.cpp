#include <iostream>

#include "panobeauty/pano/camera.h"
#include "panobeauty/version.h"

int main() {
  panobeauty::Camera camera;
  camera.set_yaw_deg(30.0);
  std::cout << "panobeauty " << panobeauty::version_string()
            << " installed-package consumer OK; yaw=" << camera.yaw_deg() << '\n';
  return 0;
}