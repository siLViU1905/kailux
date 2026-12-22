#pragma once

#include <memory>
#include <vector>
#include <vulkan/vulkan_raii.hpp>

#include "Core.h"
#include "utilities/FreeListZone.h"

namespace kailux
{
    class Context;

    class TextureMemoryPool
    {
        struct Block
        {
            uint32_t               memoryTypeIndex{};
            vk::raii::DeviceMemory memory{nullptr};
            FreeListZone           zone;
        };

    public:
        class Allocation
        {
        public:
            Allocation() = default;
            Allocation(const Allocation &) = delete;
            Allocation &operator=(const Allocation &) = delete;
            ~Allocation();

            vk::DeviceMemory GetMemory() const;
            vk::DeviceSize GetOffset() const;

        private:
            friend class TextureMemoryPool;
            Shared<Block>  mBlock;
            vk::DeviceSize mOffset{};
        };

        KAILUX_DECLARE_NON_COPYABLE_MOVABLE(TextureMemoryPool)

        Scoped<Allocation> Alloc(const Context &context, const vk::MemoryRequirements &requirements);
        TexturePoolStats GetStats() const;

    private:
        // Live textures own their blocks. The default textures keep block zero alive.
        std::vector<std::weak_ptr<Block>> mBlocks;
    };
}
