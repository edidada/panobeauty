import os

from conan import ConanFile
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain, cmake_layout
from conan.tools.files import copy


class PanoBeautyConan(ConanFile):
    name = "panobeauty"
    version = "1.0.0"
    license = "MIT"
    url = "https://github.com/edidada/panobeauty"
    homepage = "https://github.com/edidada/panobeauty"
    description = "Cross-platform C++17 beauty filter & 360-degree panorama playback core library"
    topics = ("beauty", "panorama", "360", "image-processing", "cpp17")
    package_type = "library"
    settings = "os", "arch", "compiler", "build_type"
    options = {
        "shared": [True, False],
        "fPIC": [True, False],
        "with_cli": [True, False],
        "with_app": [True, False],
        "with_tests": [True, False],
        "with_examples": [True, False],
        "warnings_as_errors": [True, False],
    }
    default_options = {
        "shared": False,
        "fPIC": True,
        "with_cli": True,
        "with_app": False,
        "with_tests": False,
        "with_examples": False,
        "warnings_as_errors": True,
    }
    exports_sources = (
        "CMakeLists.txt",
        "cmake/*",
        "include/*",
        "src/*",
        "apps/*",
        "tests/*",
        "examples/*",
        "LICENSE",
    )

    def config_options(self):
        if self.settings.os == "Windows":
            del self.options.fPIC

    def configure(self):
        if self.options.shared:
            self.options.rm_safe("fPIC")

    def layout(self):
        cmake_layout(self)

    def generate(self):
        deps = CMakeDeps(self)
        deps.generate()
        tc = CMakeToolchain(self)
        tc.variables["BUILD_SHARED_LIBS"] = bool(self.options.shared)
        tc.variables["PANOBEAUTY_BUILD_TESTS"] = bool(self.options.with_tests)
        tc.variables["PANOBEAUTY_BUILD_CLI"] = bool(self.options.with_cli)
        tc.variables["PANOBEAUTY_BUILD_EXAMPLES"] = bool(self.options.with_examples)
        tc.variables["PANOBEAUTY_BUILD_APP"] = bool(self.options.with_app)
        tc.variables["PANOBEAUTY_WARNINGS_AS_ERRORS"] = bool(self.options.warnings_as_errors)
        tc.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()
        if self.options.with_tests:
            cmake.test()

    def package(self):
        copy(
            self,
            "LICENSE",
            src=self.source_folder,
            dst=os.path.join(self.package_folder, "licenses"),
        )
        cmake = CMake(self)
        cmake.install()

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "panobeauty")
        self.cpp_info.set_property("cmake_target_name", "panobeauty::panobeauty")
        self.cpp_info.set_property("pkg_config_name", "panobeauty")
        self.cpp_info.libs = ["panobeauty"]
        self.cpp_info.defines.extend([
            "PANOBEAUTY_VERSION_MAJOR=1",
            "PANOBEAUTY_VERSION_MINOR=0",
            "PANOBEAUTY_VERSION_PATCH=0",
        ])
        if self.options.shared:
            self.cpp_info.defines.append("PANOBEAUTY_BUILD_SHARED")