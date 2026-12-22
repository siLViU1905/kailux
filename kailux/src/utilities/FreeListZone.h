#pragma once

#include <list>
#include <optional>
#include <span>
#include <vulkan/vulkan_raii.hpp>

#include "VramStats.h"

namespace kailux
{
    class FreeListZone
    {
    public:
        static FreeListZone create(vk::DeviceSize base, vk::DeviceSize capacity);

        vk::DeviceSize Alloc(vk::DeviceSize size, vk::DeviceSize alignment = kDefaultAlignment);

        std::optional<vk::DeviceSize> TryAlloc(vk::DeviceSize size, vk::DeviceSize alignment = kDefaultAlignment);

        void Free(vk::DeviceSize offset);

        vk::DeviceSize RequiredCapacity(std::span<const vk::DeviceSize> sizes, vk::DeviceSize alignment) const;
        vk::DeviceSize GetOccupiedExtent() const;
        void Resize(vk::DeviceSize capacity);

        vk::DeviceSize GetSize() const;
        MemoryPoolStats GetStats() const;

    private:
        static constexpr vk::DeviceSize kDefaultAlignment{16};

        struct Block
        {
            vk::DeviceSize offset{};
            vk::DeviceSize size{};
        };

        vk::DeviceSize mBase{};
        vk::DeviceSize mCapacity{};

        std::list<Block> mFreeBlocks;
        std::list<Block> mUsedBlocks;
    };
}