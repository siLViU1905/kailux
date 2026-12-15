from conan import ConanFile
from conan.tools.cmake import cmake_layout, CMakeToolchain
from conan.tools.files import copy
import os

class kailux(ConanFile):
    name = "kailux"
    version = "1.0"
    package_type = "application"
    settings = "os", "compiler", "build_type", "arch"

    generators = "CMakeDeps"

    options = {"samples": [True, False], "profiling": [True, False]}
    default_options = {"samples": True, "profiling": True}

    def requirements(self):
        self.requires("glfw/3.4")
        self.requires("imgui/1.92.9b-docking", force=True)
        self.requires("imgui_backends/1.92.9b")
        self.requires("glm/1.0.1")
        self.requires("entt/3.16.0")
        self.requires("magic_enum/0.9.7")
        self.requires("imguizmo/cci.20261010")
        self.requires("stb/cci.20230920")
        self.requires("assimp/6.0.2")
        self.requires("portable-file-dialogs/0.1.0")
        self.requires("nlohmann_json/3.12.0")
        self.requires("joltphysics/5.2.0")
        self.requires("shaderc/2025.3")
        self.requires("onetbb/2023.1.0")
        self.requires("meshoptimizer/1.0")
        self.requires("openal-soft/1.24.3")
        self.requires("dr_libs/cci.20230529")
        self.requires("libuv/1.53.0")

    def configure(self):
        self.options["imgui"].with_glfw = True
        self.options["imgui"].with_vulkan = True

        self.options["openal-soft"].shared = True

    def layout(self):
        cmake_layout(self)

    def generate(self):
        tc = CMakeToolchain(self)
        tc.cache_variables["KAILUX_BUILD_SAMPLES"] = bool(self.options.samples)
        tc.cache_variables["KAILUX_ENABLE_PROFILING"] = bool(self.options.profiling)
        tc.generate()

        backends = self.dependencies["imgui_backends"].package_folder

        bindings_dir = os.path.join(backends, "res", "bindings")
        bindings_dest_dir = os.path.join(self.source_folder, "kailux", "src", "imgui_backend", "bindings")
        copy(self, "*", bindings_dir, bindings_dest_dir)

        misc_dir = os.path.join(backends, "res", "misc", "cpp")
        misc_dest_dir = os.path.join(self.source_folder, "kailux", "src", "imgui_backend", "misc")

        copy(self, "*", misc_dir, misc_dest_dir)

        openal = self.dependencies["openal-soft"].cpp_info
        openal_runtime_dir = os.path.join(self.generators_folder, "runtime")
        for bin_dir in openal.bindirs:
            copy(self, "*.dll", bin_dir, openal_runtime_dir, keep_path=False)
        for lib_dir in openal.libdirs:
            copy(self, "*.so*", lib_dir, openal_runtime_dir, keep_path=False)

        licenses_dir = os.path.join(self.generators_folder, "licenses")
        for dependency in self.dependencies.host.values():
            if not dependency.package_folder:
                continue
            dependency_licenses = os.path.join(dependency.package_folder, "licenses")
            if os.path.isdir(dependency_licenses):
                copy(self, "*", dependency_licenses, os.path.join(licenses_dir, dependency.ref.name))