from conan import ConanFile
from conan.errors import ConanException
from conan.tools.files import copy, load, replace_in_file
import os


class ImGuiBackendsConan(ConanFile):
    name = "imgui_backends"
    version = "1.92.9b"
    description = "Dear ImGui GLFW/Vulkan backends + imgui_stdlib, with local patches"
    license = "MIT"
    package_type = "header-library"
    no_copy_source = True

    def requirements(self):
        self.requires(f"imgui/{self.version}-docking")

    def package(self):
        imgui = self.dependencies["imgui"].package_folder

        bindings_dst = os.path.join(self.package_folder, "res", "bindings")
        misc_dst = os.path.join(self.package_folder, "res", "misc", "cpp")

        for pattern in ["*imgui_impl_glfw*", "*imgui_impl_vulkan*"]:
            copy(self, pattern, os.path.join(imgui, "res", "bindings"), bindings_dst)

        copy(self, "*imgui_stdlib*", os.path.join(imgui, "res", "misc", "cpp"), misc_dst)

        vulkan_backend = os.path.join(bindings_dst, "imgui_impl_vulkan.cpp")
        self._patch_vulkan_semaphores(vulkan_backend)
        self._patch_vulkan_viewport_layouts(vulkan_backend)

    def _patch_vulkan_semaphores(self, path):
        replace_in_file(self, path,
                        "info.pSignalSemaphores = &fsd->RenderCompleteSemaphore;",
                        "info.pSignalSemaphores = &wd->FrameSemaphores[wd->FrameIndex].RenderCompleteSemaphore;")
        replace_in_file(self, path,
                        "info.pWaitSemaphores = &fsd->RenderCompleteSemaphore;",
                        "info.pWaitSemaphores = &wd->FrameSemaphores[wd->FrameIndex].RenderCompleteSemaphore;")
        self.output.info("Patched imgui_impl_vulkan.cpp: per-image RenderCompleteSemaphore")

    def _patch_vulkan_viewport_layouts(self, path):
        source = load(self, path)
        setup = "ImGui_ImplVulkanH_CreateWindowCommandBuffers(physical_device, device, wd, queue_family, allocator);"
        old_layout = "barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;"
        if source.count(setup) != 1 or source.count(old_layout) != 1:
            raise ConanException("Unexpected ImGui Vulkan viewport implementation")

        start = source.index(setup) + len(setup)
        end = source.find("\n}", start)
        initialization = source[start:end].rstrip()
        if (end == -1 or "barrier.image = wd->Frames[i].Backbuffer;" not in initialization
                or "vkQueueSubmit(queue, 1, &submit_info, fence)" not in initialization
                or not initialization.endswith("queue = VK_NULL_HANDLE;")):
            raise ConanException("Unexpected ImGui Vulkan swapchain initialization")

        replace_in_file(self, path, initialization, "")
        replace_in_file(self, path, old_layout, "barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;")
        self.output.info("Patched imgui_impl_vulkan.cpp: transition only the acquired viewport image")

    def package_info(self):
        self.cpp_info.includedirs = []
        self.cpp_info.libdirs = []
        self.cpp_info.bindirs = []
        self.cpp_info.resdirs = ["res"]
