#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/studio/studio_app.h"
#include "panobeauty/version.h"

namespace {

using panobeauty::Camera;
using panobeauty::CameraState;
using panobeauty::studio::StudioApp;
using panobeauty::studio::StudioMode;

const char* const kUsage = R"USAGE(panobeauty_app - beauty & 360-degree panorama studio (headless shell)

USAGE
  panobeauty_app [options]

OPTIONS
  --width <px>       Render width (default 1280).
  --height <px>      Render height (default 720).
  --mode <pano|beauty>  Initial mode (default pano).
  --compare <0|1>    Before/after split in beauty mode (default 1).
  --yaw <deg>        Initial panorama yaw (default 0).
  --pitch <deg>      Initial panorama pitch (default 0).
  --roll <deg>       Initial panorama roll (default 0).
  --fov <deg>        Initial vertical FOV (default 75).
  --frames <n>       Number of frames to simulate (default 1).
  --screenshot <path>  Save the last rendered frame (.png or .ppm).
  --backend <auto|cpu|gpu>  Compute backend (default auto: GPU if present).
  --help, -h         Show this help.
  --version, -V      Show the version.
)USAGE";

class UsageError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

double parse_double(const std::string& text, const std::string& option) {
  std::size_t consumed = 0;
  double value = 0.0;
  try {
    value = std::stod(text, &consumed);
  } catch (const std::exception&) {
    throw UsageError("invalid number for " + option + ": '" + text + "'");
  }
  if (consumed != text.size() || !std::isfinite(value)) {
    throw UsageError("invalid number for " + option + ": '" + text + "'");
  }
  return value;
}

int parse_int(const std::string& text, const std::string& option) {
  std::size_t consumed = 0;
  int value = 0;
  try {
    value = std::stoi(text, &consumed);
  } catch (const std::exception&) {
    throw UsageError("invalid integer for " + option + ": '" + text + "'");
  }
  if (consumed != text.size()) {
    throw UsageError("invalid integer for " + option + ": '" + text + "'");
  }
  return value;
}

struct Options {
  int width = 1280;
  int height = 720;
  StudioMode mode = StudioMode::Panorama;
  bool compare = true;
  CameraState camera;
  int frames = 1;
  std::string screenshot;
  panobeauty::ComputeBackend backend = panobeauty::ComputeBackend::Auto;
};

Options parse_options(const std::vector<std::string>& args) {
  Options options;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& option = args[i];
    auto value = [&args, &i, &option]() -> std::string {
      if (i + 1 >= args.size()) {
        throw UsageError("missing value for option " + option);
      }
      ++i;
      return args[i];
    };
    if (option == "--width") {
      options.width = parse_int(value(), option);
    } else if (option == "--height") {
      options.height = parse_int(value(), option);
    } else if (option == "--mode") {
      const std::string v = value();
      if (v == "pano" || v == "panorama") {
        options.mode = StudioMode::Panorama;
      } else if (v == "beauty") {
        options.mode = StudioMode::Beauty;
      } else {
        throw UsageError("invalid --mode: '" + v + "' (expected pano or beauty)");
      }
    } else if (option == "--compare") {
      options.compare = parse_int(value(), option) != 0;
    } else if (option == "--yaw") {
      options.camera.yaw_deg = parse_double(value(), option);
    } else if (option == "--pitch") {
      options.camera.pitch_deg = parse_double(value(), option);
    } else if (option == "--roll") {
      options.camera.roll_deg = parse_double(value(), option);
    } else if (option == "--fov") {
      options.camera.fov_deg = parse_double(value(), option);
    } else if (option == "--frames") {
      options.frames = parse_int(value(), option);
    } else if (option == "--screenshot") {
      options.screenshot = value();
    } else if (option == "--backend") {
      const std::string v = value();
      if (v != "auto" && v != "cpu" && v != "gpu") {
        throw UsageError("invalid --backend: '" + v + "' (expected auto, cpu or gpu)");
      }
      panobeauty::ComputeBackend parsed = panobeauty::ComputeBackend::Auto;
      if (!panobeauty::Compute::parse_backend(v, parsed)) {
        throw UsageError("invalid --backend: '" + v + "' (expected auto, cpu or gpu)");
      }
      options.backend = parsed;
    } else {
      throw UsageError("unknown option: " + option);
    }
  }
  if (options.width <= 0 || options.height <= 0) {
    throw UsageError("--width and --height must be positive");
  }
  if (options.frames <= 0) {
    throw UsageError("--frames must be positive");
  }
  return options;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
      args.emplace_back(argv[i]);
    }
    for (const std::string& arg : args) {
      if (arg == "--help" || arg == "-h") {
        std::cout << kUsage;
        return 0;
      }
      if (arg == "--version" || arg == "-V") {
        std::cout << "panobeauty_app " << panobeauty::version_string() << '\n';
        return 0;
      }
    }
    const Options options = parse_options(args);
    StudioApp app(options.width, options.height);
    app.set_mode(options.mode);
    app.set_compare(options.compare);
    app.set_backend(options.backend);
    app.set_camera(Camera(options.camera));

    for (int f = 0; f < options.frames; ++f) {
      // A short drag gesture on the first frame exercises the orbit controller.
      if (f == 0 && options.mode == StudioMode::Panorama) {
        app.pointer_down(static_cast<double>(options.width) * 0.5,
                         static_cast<double>(options.height) * 0.5);
        app.pointer_move(static_cast<double>(options.width) * 0.5 - 24.0,
                         static_cast<double>(options.height) * 0.5 + 6.0, 0.016);
        app.pointer_up();
      }
      app.update(1.0 / 60.0);
      app.render();
    }
    if (!options.screenshot.empty()) {
      if (!app.save_screenshot(options.screenshot)) {
        std::cerr << "error: failed to save screenshot to " << options.screenshot << '\n';
        return 1;
      }
    }
    std::cout << app.status() << '\n';
    return 0;
  } catch (const UsageError& e) {
    std::cerr << "usage error: " << e.what() << "\nTry 'panobeauty_app --help'.\n";
    return 2;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
  }
}