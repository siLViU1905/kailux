#include "FreeListZone.h"

#include <algorithm>
#include <stdexcept>

#include "Log.h"

namespace kailux
{
    FreeListZone FreeListZone::create(vk::DeviceSize base, vk::DeviceSize capacity)
    {
        FreeListZone zone;
        zone.mBase = base;
        zone.mCapacity = capacity;
        zone.mFreeBlocks.emplace_back(base, capacity);
        return zone;
    }

    vk::DeviceSize FreeListZone::Alloc(vk::DeviceSize size, vk::DeviceSize alignment)
    {
        if (const auto offset{TryAlloc(size, alignment)})
            return *offset;
        throw std::runtime_error{"Asset zone out of memory"};
    }

    std::optional<vk::DeviceSize> FreeListZone::TryAlloc(vk::DeviceSize size, vk::DeviceSize alignment)
    {
        for (auto it{mFreeBlocks.begin()}; it != mFreeBlocks.end(); ++it)
        {
            const auto aligned{((it->offset + alignment - 1ul) / alignment) * alignment};
            const auto padding{aligned - it->offset};

            if (it->size >= size + padding)
            {
                if (aligned < mBase
                    || (aligned + size) > (mBase + mCapacity))
                    return std::nullopt;

                const auto offset{aligned};

                const auto remaining{it->size - size - padding};
                if (remaining > 0)
                {
                    const Block leftover{aligned + size, remaining};
                    mFreeBlocks.insert(std::next(it), leftover);
                }

                if (padding > 0)
                    it->size = padding;
                else
                    mFreeBlocks.erase(it);

                mUsedBlocks.emplace_back(offset, size);
                return offset;
            }
        }
        return std::nullopt;
    }

    void FreeListZone::Free(vk::DeviceSize offset)
    {
        const auto it{std::ranges::find_if(
            mUsedBlocks,
            [offset](const auto& block)
            {
                return block.offset == offset;
            }
            )};

        if (it == mUsedBlocks.end())
        {
            log::console.Debug("free list zone: cannot free block with offset '{}'", offset);
            return;
        }

        const Block freed{*it};
        mUsedBlocks.erase(it);

        const auto pos{std::ranges::lower_bound(
            mFreeBlocks,
            freed.offset,
            {},
            &Block::offset
            )};

        const auto inserted{mFreeBlocks.insert(pos, freed)};
        const auto next{std::next(inserted)};
        if (next != mFreeBlocks.end()
            && inserted->offset + inserted->size == next->offset)
        {
            inserted->size += next->size;
            mFreeBlocks.erase(next);
        }

        if (inserted != mFreeBlocks.begin())
        {
            const auto prev{std::prev(inserted)};
            if (prev->offset + prev->size == inserted->offset)
            {
                prev->size += inserted->size;
                mFreeBlocks.erase(inserted);
            }
        }
    }

    vk::DeviceSize FreeListZone::RequiredCapacity(std::span<const vk::DeviceSize> sizes, vk::DeviceSize alignment) const
    {
        auto end{mBase + GetOccupiedExtent()};
        for (const auto size : sizes)
            end = (end + alignment - 1) / alignment * alignment + size;
        if (end <= mBase + mCapacity)
            return mCapacity;

        FreeListZone trial;
        trial.mBase = mBase;
        trial.mCapacity = mCapacity;
        trial.mFreeBlocks = mFreeBlocks;

        for (const auto size : sizes)
        {
            if (trial.TryAlloc(size, alignment))
                continue;

            const auto start{mBase + trial.GetOccupiedExtent()};
            const auto aligned{(start + alignment - 1) / alignment * alignment};
            trial.Resize(aligned + size - mBase);
            trial.Alloc(size, alignment);
        }
        return trial.mCapacity;
    }

    vk::DeviceSize FreeListZone::GetOccupiedExtent() const
    {
        if (!mFreeBlocks.empty() && mFreeBlocks.back().offset + mFreeBlocks.back().size == mBase + mCapacity)
            return mCapacity - mFreeBlocks.back().size;
        return mCapacity;
    }

    void FreeListZone::Resize(vk::DeviceSize capacity)
    {
        if (capacity == mCapacity)
            return;

        const auto occupied{GetOccupiedExtent()};
        if (capacity < occupied)
            throw std::invalid_argument("Cannot shrink an occupied range");

        if (occupied == mCapacity)
            mFreeBlocks.emplace_back(mBase + occupied, capacity - occupied);
        else if (capacity == occupied)
            mFreeBlocks.pop_back();
        else
            mFreeBlocks.back().size = capacity - occupied;
        mCapacity = capacity;
    }

    MemoryPoolStats FreeListZone::GetStats() const
    {
        MemoryPoolStats stats;
        stats.usage.reservedBytes = mCapacity;
        for (const auto &block : mUsedBlocks)
            stats.usage.usedBytes += block.size;

        for (const auto &block : mFreeBlocks)
        {
            stats.freeBytes += block.size;
            stats.largestFreeBlockBytes = std::max(stats.largestFreeBlockBytes, block.size);
        }
        return stats;
    }

    vk::DeviceSize FreeListZone::GetSize() const
    {
        return mCapacity;
    }
}
