#include <cmath>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "panobeauty/accelerator/compute.h"
#include "panobeauty/beauty/beauty_pipeline.h"
#include "panobeauty/image/image.h"
#include "panobeauty/image/io.h"
#include "panobeauty/pano/camera.h"
#include "panobeauty/pano/panorama_renderer.h"
#include "panobeauty/version.h"

namespace {

using panobeauty::BeautyParams;
using panobeauty::BeautyPipeline;
using panobeauty::Camera;
using panobeauty::CameraState;
using panobeauty::Compute;
using panobeauty::ComputeBackend;
using panobeauty::FaceGeometry;
using panobeauty::Image;
using panobeauty::PanoramaRenderer;
using panobeauty::Rgba;
using panobeauty::Vec2;

class UsageError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

const char* const kUsage = R"USAGE(panobeauty - beauty filter & 360-degree panorama processor

USAGE
  panobeauty <command> [arguments]

COMMANDS
  info <input>                  Print dimensions and mean luma of a PPM/PGM image.
  render <input> <output>       Render a perspective viewport from an equirectangular image.
  beauty <input> <output>       Apply the beauty pipeline (warp + skin + sharpen).
  devices                       List detected compute devices and active backend.
  --help, -h                    Show this help.
  --version, -V                 Show the version.

RENDER OPTIONS
  --yaw <deg>       Camera yaw in degrees (default 0).
  --pitch <deg>     Camera pitch in degrees (default 0, clamped to +/-85).
  --roll <deg>      Camera roll in degrees (default 0).
  --fov <deg>       Vertical field of view (default 75, clamped to [20, 120]).
  --width <px>      Output width (default 640).
  --height <px>     Output height (default 360).
  --backend <auto|cpu|gpu>  Compute backend (default auto: Metal/OpenCL GPU if present).

BEAUTY OPTIONS (values in [0, 1])
  --smooth <v>      Edge-preserving skin smoothing.
  --whiten <v>      Skin whitening.
  --rosy <v>        Rosy skin tint.
  --sharpen <v>     Unsharp mask amount.
  --slim <v>        Jaw-line slimming (requires --jaw landmarks).
  --big-eyes <v>    Eye magnification (requires --left-eye/--right-eye).
  --left-eye x,y    Left eye landmark in pixels.
  --right-eye x,y   Right eye landmark in pixels.
  --jaw x,y         Jaw-line landmark in pixels (repeatable).
  --backend <auto|cpu|gpu>  Compute backend (default auto: Metal/OpenCL GPU if present).

EXAMPLES
  panobeauty info photo.ppm
  panobeauty render pano.ppm view.ppm --yaw 45 --pitch -10 --fov 80 --width 1280 --height 720
  panobeauty beauty in.ppm out.ppm --smooth 0.5 --whiten 0.3 --sharpen 0.2
)USAGE";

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

std::string next_value(const std::vector<std::string>& args, std::size_t& index,
                       const std::string& option) {
  if (index + 1 >= args.size()) {
    throw UsageError("missing value for option " + option);
  }
  ++index;
  return args[index];
}

ComputeBackend parse_backend_option(const std::string& value, const std::string& option) {
  if (value == "auto") {
    return ComputeBackend::Auto;
  }
  if (value == "cpu") {
    return ComputeBackend::Cpu;
  }
  if (value == "gpu") {
    return ComputeBackend::Gpu;
  }
  throw UsageError("invalid value for " + option + ": '" + value + "' (expected auto|cpu|gpu)");
}

int cmd_devices(const std::vector<std::string>& args) {
  if (args.size() != 1) {
    throw UsageError("devices takes no arguments");
  }
  const auto devices = Compute::enumerate_devices();
  std::cout << "active: " << Compute::backend_label() << " (requested "
            << Compute::backend_name(Compute::requested_backend()) << ", gpu_available="
            << (Compute::gpu_available() ? "true" : "false") << ")\n";
  std::cout << "devices: " << devices.size() << '\n';
  for (const auto& device : devices) {
    std::cout << "  - " << device.api << " " << device.name << " ["
              << (device.is_gpu ? "GPU" : "CPU") << ", CUs=" << device.compute_units
              << ", global_mem=" << device.global_memory_bytes << "]\n";
  }
  const std::string diag = Compute::diagnostic();
  if (!diag.empty()) {
    std::cout << "diagnostic: " << diag << '\n';
  }
  return 0;
}

Vec2 parse_point(const std::string& text, const std::string& option) {
  const std::size_t comma = text.find(',');
  if (comma == std::string::npos) {
    throw UsageError("invalid point for " + option + " (expected x,y): '" + text + "'");
  }
  const double x = parse_double(text.substr(0, comma), option);
  const double y = parse_double(text.substr(comma + 1), option);
  return Vec2{x, y};
}

int cmd_info(const std::vector<std::string>& args) {
  if (args.size() != 2) {
    throw UsageError("info expects exactly one input file");
  }
  const Image image = panobeauty::load_image(args[1]);

  double luma_sum = 0.0;
  for (int y = 0; y < image.height(); ++y) {
    const Rgba* row = image.row(y);
    for (int x = 0; x < image.width(); ++x) {
      luma_sum += 0.299 * static_cast<double>(row[x].r) +
                  0.587 * static_cast<double>(row[x].g) + 0.114 * static_cast<double>(row[x].b);
    }
  }
  const double mean_luma = luma_sum / static_cast<double>(image.pixel_count());

  std::cout << "width=" << image.width() << " height=" << image.height()
            << " pixels=" << image.pixel_count() << " mean_luma=" << std::fixed
            << std::setprecision(2) << mean_luma << '\n';
  return 0;
}

int cmd_render(const std::vector<std::string>& args) {
  if (args.size() < 3) {
    throw UsageError("render requires <input> <output>");
  }
  const std::filesystem::path input = args[1];
  const std::filesystem::path output = args[2];

  CameraState state;
  int width = 640;
  int height = 360;
  ComputeBackend backend = ComputeBackend::Auto;

  for (std::size_t i = 3; i < args.size(); ++i) {
    const std::string option = args[i];
    const std::string value = next_value(args, i, option);
    if (option == "--yaw") {
      state.yaw_deg = parse_double(value, option);
    } else if (option == "--pitch") {
      state.pitch_deg = parse_double(value, option);
    } else if (option == "--roll") {
      state.roll_deg = parse_double(value, option);
    } else if (option == "--fov") {
      state.fov_deg = parse_double(value, option);
    } else if (option == "--width") {
      width = parse_int(value, option);
    } else if (option == "--height") {
      height = parse_int(value, option);
    } else if (option == "--backend") {
      backend = parse_backend_option(value, option);
    } else {
      throw UsageError("unknown option for render: " + option);
    }
  }
  if (width <= 0 || height <= 0) {
    throw UsageError("render: --width and --height must be positive");
  }

  const Camera camera(state);
  const Image source = panobeauty::load_image(input);
  const Image view = PanoramaRenderer::render(source, camera, width, height, backend);
  panobeauty::save_image(output, view);

  std::cout << "rendered " << view.width() << "x" << view.height() << " -> " << output.string()
            << " [" << Compute::backend_label() << "]\n";
  return 0;
}

int cmd_beauty(const std::vector<std::string>& args) {
  if (args.size() < 3) {
    throw UsageError("beauty requires <input> <output>");
  }
  const std::filesystem::path input = args[1];
  const std::filesystem::path output = args[2];

  BeautyParams params;
  FaceGeometry geometry;
  ComputeBackend backend = ComputeBackend::Auto;

  for (std::size_t i = 3; i < args.size(); ++i) {
    const std::string option = args[i];
    const std::string value = next_value(args, i, option);
    if (option == "--smooth") {
      params.skin_smoothing = parse_double(value, option);
    } else if (option == "--whiten") {
      params.whitening = parse_double(value, option);
    } else if (option == "--rosy") {
      params.rosy = parse_double(value, option);
    } else if (option == "--sharpen") {
      params.sharpen = parse_double(value, option);
    } else if (option == "--slim") {
      params.slim_face = parse_double(value, option);
    } else if (option == "--big-eyes") {
      params.big_eyes = parse_double(value, option);
    } else if (option == "--left-eye") {
      geometry.left_eye = parse_point(value, option);
    } else if (option == "--right-eye") {
      geometry.right_eye = parse_point(value, option);
    } else if (option == "--jaw") {
      geometry.jawline.push_back(parse_point(value, option));
    } else if (option == "--backend") {
      backend = parse_backend_option(value, option);
    } else {
      throw UsageError("unknown option for beauty: " + option);
    }
  }

  const BeautyPipeline pipeline(params, backend);  // validates parameter ranges
  Image image = panobeauty::load_image(input);
  pipeline.process(image, &geometry);
  panobeauty::save_image(output, image);

  std::cout << "beautified " << image.width() << "x" << image.height() << " -> "
            << output.string() << " [" << Compute::backend_label() << "]\n";
  return 0;
}

int run(int argc, char** argv) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) {
    args.emplace_back(argv[i]);
  }
  if (args.empty()) {
    std::cerr << kUsage;
    return 2;
  }

  const std::string command = args[0];
  if (command == "--help" || command == "-h" || command == "help") {
    std::cout << kUsage;
    return 0;
  }
  if (command == "--version" || command == "-V") {
    std::cout << "panobeauty " << panobeauty::version_string() << '\n';
    return 0;
  }
  if (command == "info") {
    return cmd_info(args);
  }
  if (command == "render") {
    return cmd_render(args);
  }
  if (command == "beauty") {
    return cmd_beauty(args);
  }
  if (command == "devices") {
    return cmd_devices(args);
  }
  throw UsageError("unknown command: " + command);
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const UsageError& e) {
    std::cerr << "usage error: " << e.what() << "\nTry 'panobeauty --help'.\n";
    return 2;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
  }
}