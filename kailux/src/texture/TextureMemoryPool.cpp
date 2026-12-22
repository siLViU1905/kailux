#include "TextureMemoryPool.h"

#include <algorithm>

#include "Context.h"
#include "Log.h"

namespace kailux
{
    TextureMemoryPool::TextureMemoryPool() = default;
    TextureMemoryPool::TextureMemoryPool(TextureMemoryPool &&other) noexcept = default;
    TextureMemoryPool &TextureMemoryPool::operator=(TextureMemoryPool &&other) noexcept = default;

    TextureMemoryPool::Allocation::~Allocation()
    {
        if (mBlock)
            mBlock->zone.Free(mOffset);
    }

    vk::DeviceMemory TextureMemoryPool::Allocation::GetMemory() const
    {
        return *mBlock->memory;
    }

    vk::DeviceSize TextureMemoryPool::Allocation::GetOffset() const
    {
        return mOffset;
    }

    Scoped<TextureMemoryPool::Allocation> TextureMemoryPool::Alloc(
        const Context &context, const vk::MemoryRequirements &requirements)
    {
        auto allocation{create_scoped<Allocation>()};
        auto empty{mBlocks.end()};
        for (auto it{mBlocks.begin()}; it != mBlocks.end(); ++it)
        {
            auto block{it->lock()};
            if (!block)
            {
                if (empty == mBlocks.end())
                    empty = it;
                continue;
            }

            if (!(requirements.memoryTypeBits & (1u << block->memoryTypeIndex)))
                continue;

            if (const auto offset{block->zone.TryAlloc(requirements.size, requirements.alignment)})
            {
                allocation->mBlock = std::move(block);
                allocation->mOffset = *offset;
                return allocation;
            }
        }

        const auto size{std::max<vk::DeviceSize>(details::kTextureBlockSize, requirements.size)};
        auto block{create_shared<Block>()};
        block->memoryTypeIndex = context.FindMemoryType(
            requirements.memoryTypeBits, vk::MemoryPropertyFlagBits::eDeviceLocal);
        try
        {
            block->memory = {context.GetRAIIDevice(), vk::MemoryAllocateInfo{size, block->memoryTypeIndex}};
        }
        catch (const vk::OutOfDeviceMemoryError &)
        {
            return {};
        }

        block->zone = FreeListZone::create(0, size);
        allocation->mOffset = block->zone.Alloc(requirements.size, requirements.alignment);
        allocation->mBlock = block;
        if (empty != mBlocks.end())
            *empty = block;
        else
            mBlocks.push_back(block);

        log::console.Debug("texture memory pool: allocated {} MiB", size / (1024 * 1024));
        return allocation;
    }

    TexturePoolStats TextureMemoryPool::GetStats() const
    {
        TexturePoolStats stats;
        for (size_t id{}; id < mBlocks.size(); ++id)
        {
            if (const auto block{mBlocks[id].lock()})
            {
                const auto pool{block->zone.GetStats()};
                stats.blocks.push_back({id, pool});
                stats.usage.usedBytes += pool.usage.usedBytes;
                stats.usage.reservedBytes += pool.usage.reservedBytes;
            }
        }
        return stats;
    }
}
