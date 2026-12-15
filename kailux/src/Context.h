#pragma once
#include <vulkan/vulkan_raii.hpp>

#include "Core.h"
#include "DeviceInfo.h"

namespace kailux
{
    class Window;

    class Context
    {
    public:
        KAILUX_DECLARE_NON_COPYABLE_MOVABLE(Context)

        static Context create(Window& window);

        vk::PhysicalDevice              GetPhysicalDevice() const;
        vk::Device                      GetDevice() const;
        const vk::raii::Device&         GetRAIIDevice() const;
        vk::SurfaceKHR                  GetSurface() const;
        vk::Queue                       GetGraphicsQueue() const;
        vk::Queue                       GetTransferQueue() const;
        uint32_t                        GetGraphicsQueueFamilyIndex() const;
        uint32_t                        GetTransferQueueFamilyIndex() const;

        uint32_t                FindMemoryType(uint32_t typeFilter, vk::MemoryPropertyFlags properties) const;
        vk::SampleCountFlagBits GetMaxUsableSampleCount() const;
        bool                    HasDedicatedTransferQueue() const;

        DeviceInfo              GetDeviceInfo() const;
        std::optional<uint64_t> GetProcessVramBytes() const;

        friend class Swapchain;
        friend class FrameData;
        friend class ImGuiBackend;
        friend class TextureAllocator;
        friend class Shader;
        template <class Derived>
        friend class Pipeline;
        friend class GraphicsPipeline;
        friend class ComputePipeline;
        friend class DescriptorLayout;
        friend class DescriptorPool;
        friend class DescriptorSet;
        friend class OneTimeCommand;
        friend class TransferManager;
        friend class ShadowMap;

    private:
        static std::vector<const char *> get_required_extensions();
        static VKAPI_ATTR vk::Bool32 VKAPI_CALL debug_callback(vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
                                                              vk::DebugUtilsMessageTypeFlagsEXT type,
                                                              const vk::DebugUtilsMessengerCallbackDataEXT *
                                                              pCallbackData,
                                                              void *pUser);

        void CreateInstance();
        void SetupDebugMessenger();
        void CreateSurface(Window& window);
        void PickPhysicalDevice();
        void CreateLogicalDevice();
        void CreateQueues();

        static bool     is_device_suitable(const vk::raii::PhysicalDevice& device);
        static uint32_t score_device(const vk::raii::PhysicalDevice& device);

        static std::optional<uint32_t> find_graphics_family(const vk::raii::PhysicalDevice& device, const vk::raii::SurfaceKHR &surface);
        static std::optional<uint32_t> find_transfer_family(const vk::raii::PhysicalDevice& device);

        static DeviceInfo extract_device_info(const vk::raii::PhysicalDevice& device);

        static constexpr std::array      kValidationLayers = {
            "VK_LAYER_KHRONOS_validation"
            };
#ifdef NDEBUG
        static constexpr bool            kEnableValidationLayers = false;
#else
        static constexpr bool            kEnableValidationLayers = true;
#endif
        static constexpr std::array      kDeviceExtensions = {
            vk::KHRSwapchainExtensionName,
            vk::KHRPresentModeFifoLatestReadyExtensionName,
            vk::KHRSpirv14ExtensionName,
            vk::KHRSynchronization2ExtensionName,
            vk::KHRCreateRenderpass2ExtensionName,
            vk::KHRMaintenance7ExtensionName
        };

        vk::raii::Context                mContext;
        vk::raii::Instance               mInstance;

        vk::raii::DebugUtilsMessengerEXT mDebugMessenger;

        vk::raii::PhysicalDevice         mPhysicalDevice;
        vk::raii::Device                 mDevice;

        vk::raii::Queue                  mGraphicsQueue;
        vk::raii::Queue                  mTransferQueue;

        vk::raii::SurfaceKHR             mSurface;

        uint32_t                         mGraphicsQueueFamilyIndex;
        uint32_t                         mTransferQueueFamilyIndex;

        DeviceInfo                       mDeviceInfo;
    };
}
