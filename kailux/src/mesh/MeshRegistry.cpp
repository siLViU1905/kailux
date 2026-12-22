#include "MeshRegistry.h"
#include <algorithm>
#include <limits>

#include "TransferManager.h"

namespace kailux
{
    MeshRegistry::MeshRegistry()
    {
    }

    MeshRegistry::MeshRegistry(MeshRegistry &&other) noexcept : mVertexBuffer(std::move(other.mVertexBuffer)),
                                                                mIndexBuffer(std::move(other.mIndexBuffer)),
                                                                mBuiltinVertexZone(other.mBuiltinVertexZone),
                                                                mBuiltinIndexZone(other.mBuiltinIndexZone),
                                                                mAssetVertexZone(std::move(other.mAssetVertexZone)),
                                                                mAssetIndexZone(std::move(other.mAssetIndexZone)),
                                                                mAllocs(std::move(other.mAllocs)),
                                                                mFreeSlots(std::move(other.mFreeSlots)),
                                                                mBuiltins(other.mBuiltins),
                                                                mGeneration(other.mGeneration)
    {
    }

    MeshRegistry &MeshRegistry::operator=(MeshRegistry &&other) noexcept
    {
        if (this != &other)
        {
            mVertexBuffer = std::move(other.mVertexBuffer);
            mIndexBuffer = std::move(other.mIndexBuffer);
            mBuiltinVertexZone = other.mBuiltinVertexZone;
            mBuiltinIndexZone = other.mBuiltinIndexZone;
            mAssetVertexZone = std::move(other.mAssetVertexZone);
            mAssetIndexZone = std::move(other.mAssetIndexZone);
            mAllocs = std::move(other.mAllocs);
            mFreeSlots = std::move(other.mFreeSlots);
            mBuiltins = other.mBuiltins;
            mGeneration = other.mGeneration;
        }
        return *this;
    }

    MeshRegistry MeshRegistry::create(const Context &context, vk::CommandBuffer cmd,
                                      std::vector<Buffer> &stagingBuffers)
    {
        MeshRegistry registry;
        registry.mVertexBuffer = buffer_allocator::alloc_vertex(context, kBuiltinZoneSize + kInitialVertexBytes);
        registry.mIndexBuffer = buffer_allocator::alloc_index(context, kBuiltinZoneSize / 2 + kInitialIndexBytes);

        registry.mBuiltinVertexZone = {0, kBuiltinZoneSize, 0};
        registry.mBuiltinIndexZone = {0, kBuiltinZoneSize / 2, 0};
        registry.mAssetVertexZone = FreeListZone::create(kBuiltinZoneSize, kInitialVertexBytes);
        registry.mAssetIndexZone = FreeListZone::create(kBuiltinZoneSize / 2, kInitialIndexBytes);

        auto uploadShape = [&](auto genFn, MeshHandle &out)
        {
            auto data = genFn();
            out = registry.UploadInternal(data.vertices, data.indices, context, cmd, stagingBuffers, true, {});
        };

        uploadShape([]() { return mesh_geometry::generate_plane(); }, registry.mBuiltins.plane);
        uploadShape([]() { return mesh_geometry::generate_cube(); }, registry.mBuiltins.cube);
        uploadShape([]() { return mesh_geometry::generate_sphere(); }, registry.mBuiltins.sphere);
        uploadShape([]() { return mesh_geometry::generate_cone(); }, registry.mBuiltins.cone);
        uploadShape([]() { return mesh_geometry::generate_cylinder(); }, registry.mBuiltins.cylinder);
        uploadShape([]() { return mesh_geometry::generate_torus(); }, registry.mBuiltins.torus);

        return registry;
    }

    bool MeshRegistry::TryReserve(const Context &context, TransferManager &transfers,
                                  std::span<const vk::DeviceSize> vertexSizes,
                                  std::span<const vk::DeviceSize> indexSizes)
    {
        const auto vertices{mAssetVertexZone.RequiredCapacity(vertexSizes, sizeof(Vertex))};
        const auto indices{mAssetIndexZone.RequiredCapacity(indexSizes, sizeof(IndexType))};
        if (vertices == mAssetVertexZone.GetSize() && indices == mAssetIndexZone.GetSize())
            return true;

        const auto properties{context.GetPhysicalDevice().getProperties2<
            vk::PhysicalDeviceProperties2, vk::PhysicalDeviceMaintenance3Properties,
            vk::PhysicalDeviceMaintenance4Properties>()};
        const auto limit{std::min(properties.get<vk::PhysicalDeviceMaintenance3Properties>().maxMemoryAllocationSize,
                                  properties.get<vk::PhysicalDeviceMaintenance4Properties>().maxBufferSize)};
        if (limit < kBuiltinZoneSize)
            return false;

        const auto maxVertices{std::min<vk::DeviceSize>(limit / sizeof(Vertex), std::numeric_limits<int32_t>::max())
                               * sizeof(Vertex) - kBuiltinZoneSize};
        const auto maxIndices{std::min<vk::DeviceSize>(limit / sizeof(IndexType), std::numeric_limits<uint32_t>::max())
                              * sizeof(IndexType) - kBuiltinZoneSize / 2};
        if (vertices > maxVertices || indices > maxIndices)
            return false;

        const auto grow{[](vk::DeviceSize current, vk::DeviceSize required, vk::DeviceSize maximum)
        {
            return required > current ? std::min(maximum, std::max(required, current * 2)) : current;
        }};
        const auto vertexCapacity{grow(mAssetVertexZone.GetSize(), vertices, maxVertices)};
        const auto indexCapacity{grow(mAssetIndexZone.GetSize(), indices, maxIndices)};
        if (TryResize(context, transfers, vertexCapacity, indexCapacity))
            return true;

        if (transfers.HasPending())
            transfers.Drain(context);
        else if (vertexCapacity == vertices && indexCapacity == indices)
            return false;

        return TryResize(context, transfers, vertices, indices);
    }

    void MeshRegistry::Trim(const Context &context, TransferManager &transfers)
    {
        const auto trim{[](const FreeListZone &zone, vk::DeviceSize initial)
        {
            const auto occupied{zone.GetOccupiedExtent()};
            if (occupied <= initial)
                return initial;
            return occupied <= zone.GetSize() / 2 ? occupied : zone.GetSize();
        }};
        const auto vertices{trim(mAssetVertexZone, kInitialVertexBytes)};
        const auto indices{trim(mAssetIndexZone, kInitialIndexBytes)};
        if (vertices != mAssetVertexZone.GetSize() || indices != mAssetIndexZone.GetSize())
            TryResize(context, transfers, vertices, indices);
    }

    bool MeshRegistry::TryResize(const Context &context, TransferManager &transfers,
                                 vk::DeviceSize vertexCapacity, vk::DeviceSize indexCapacity)
    {
        std::vector<TransferManager::BufferReplacement> replacements;
        const auto prepare{[&](Buffer &current, Buffer replacement, auto offset, auto count, vk::DeviceSize stride)
        {
            replacements.push_back({current, std::move(replacement), {}});
            auto &buffer{replacements.back()};
            buffer.regions.reserve(mAllocs.size());
            for (const auto &mesh : mAllocs)
                if (mesh.*count)
                    buffer.regions.emplace_back(mesh.*offset, mesh.*offset, (mesh.*count) * stride);
        }};

        try
        {
            if (vertexCapacity != mAssetVertexZone.GetSize())
                prepare(mVertexBuffer, buffer_allocator::alloc_vertex(context, kBuiltinZoneSize + vertexCapacity),
                        &MeshAlloc::vertexOffset, &MeshAlloc::vertexCount, sizeof(Vertex));
            if (indexCapacity != mAssetIndexZone.GetSize())
                prepare(mIndexBuffer, buffer_allocator::alloc_index(context, kBuiltinZoneSize / 2 + indexCapacity),
                        &MeshAlloc::indexOffset, &MeshAlloc::indexCount, sizeof(IndexType));

            transfers.ReplaceBuffers(context, replacements);
        }
        catch (const vk::OutOfDeviceMemoryError &)
        {
            return false;
        }

        mAssetVertexZone.Resize(vertexCapacity);
        mAssetIndexZone.Resize(indexCapacity);
        return true;
    }

    void MeshRegistry::Destroy(MeshHandle handle)
    {
        assert(handle.Valid());
        auto &a = mAllocs[handle.index];
        assert(!a.is_builtin && "Cannot destroy built-in shapes");

        mAssetVertexZone.Free(a.vertexOffset);
        mAssetIndexZone.Free(a.indexOffset);
        mFreeSlots.push_back(handle.index);
        a = {};
    }

    MeshView MeshRegistry::View(MeshHandle handle, uint32_t lod) const
    {
        assert(handle.Valid());
        const auto &alloc{mAllocs[handle.index]};
        const auto &l{alloc.lods[std::min(lod, alloc.lodCount - 1)]};
        return {
            static_cast<uint32_t>(alloc.indexOffset / sizeof(IndexType)) + l.firstIndex,
        l.indexCount,
        static_cast<int32_t>(alloc.vertexOffset / sizeof(Vertex))
        };
    }

    void MeshRegistry::Bind(vk::CommandBuffer cmd) const
    {
        cmd.bindVertexBuffers(0, mVertexBuffer.GetBuffer(), {0});
        cmd.bindIndexBuffer(mIndexBuffer.GetBuffer(), 0, vk::IndexType::eUint32);
    }

    uint32_t MeshRegistry::GetMeshCount() const
    {
        return static_cast<uint32_t>(mAllocs.size());
    }

    MeshMemoryStats MeshRegistry::GetMemoryStats() const
    {
        return {
            {mBuiltinVertexZone.cursor + mBuiltinIndexZone.cursor,
             mBuiltinVertexZone.capacity + mBuiltinIndexZone.capacity},
            mAssetVertexZone.GetStats(),
            mAssetIndexZone.GetStats()
        };
    }

    LodInfo MeshRegistry::GetLodInfo(MeshHandle handle) const
    {
        assert(handle.Valid());
        const auto &alloc = mAllocs[handle.index];

        LodInfo info;
        info.count = alloc.lodCount;

        for (uint32_t i{1}; i < alloc.lodCount; ++i)
            info.errors[i - 1] = alloc.lods[i].error;

        return info;
    }

    BuiltinMeshes MeshRegistry::GetBuiltins() const
    {
        return mBuiltins;
    }

    uint64_t MeshRegistry::GetGeneration() const
    {
        return mGeneration;
    }

    MeshBufferRegions MeshRegistry::GetRegions(MeshHandle handle) const
    {
        assert(handle.Valid());
        const auto &alloc = mAllocs[handle.index];
        return {
            mVertexBuffer.GetBuffer(),
            alloc.vertexOffset,
            static_cast<vk::DeviceSize>(alloc.vertexCount) * sizeof(Vertex),
            mIndexBuffer.GetBuffer(),
            alloc.indexOffset,
            static_cast<vk::DeviceSize>(alloc.indexCount) * sizeof(IndexType)
        };
    }

    MeshHandle MeshRegistry::AllocSlot()
    {
        if (!mFreeSlots.empty())
        {
            auto id = mFreeSlots.back();
            mFreeSlots.pop_back();
            return {id};
        }
        mAllocs.emplace_back();

        return {static_cast<uint32_t>(mAllocs.size() - 1)};
    }

    MeshHandle MeshRegistry::UploadInternal(
        std::span<const Vertex> vertices,
        std::span<const IndexType> indices,
        const Context &context,
        vk::CommandBuffer cmd,
        std::vector<Buffer> &stagingBuffers,
        bool isBuiltin,
        std::span<const mesh_geometry::LodLevel> extraLods)
    {
        auto totalIndices{indices.size()};
        for (const auto &lod : extraLods)
            totalIndices += lod.indices.size();

        std::vector<IndexType> packed;
        packed.reserve(totalIndices);
        packed.assign(indices.begin(), indices.end());

        std::array<LodAlloc, details::kMaxGeometryLods> lods{};
        lods.front() = {
            0,
            static_cast<uint32_t>(indices.size()),
            0.f
        };

        uint32_t lodCount{1};
        for (const auto &lod : extraLods)
        {
            lods[lodCount] = {
                static_cast<uint32_t>(packed.size()),
                static_cast<uint32_t>(lod.indices.size()),
                lod.error
            };
            packed.insert(packed.end(), lod.indices.begin(), lod.indices.end());
            ++lodCount;
        }

        const vk::DeviceSize vsize{vertices.size_bytes()};
        const vk::DeviceSize isize{packed.size() * sizeof(IndexType)};

        vk::DeviceSize voffset, ioffset;

        if (isBuiltin)
        {
            voffset = mBuiltinVertexZone.Alloc(vsize, sizeof(Vertex));
            ioffset = mBuiltinIndexZone.Alloc(isize, sizeof(IndexType));
        } else
        {
            voffset = mAssetVertexZone.Alloc(vsize, sizeof(Vertex));
            ioffset = mAssetIndexZone.Alloc(isize, sizeof(IndexType));
        }

        upload_buffer_region(vertices.data(), vsize, mVertexBuffer, voffset, context, cmd, stagingBuffers);
        upload_buffer_region(packed.data(), isize, mIndexBuffer, ioffset, context, cmd, stagingBuffers);

        auto handle = AllocSlot();
        mAllocs[handle.index] = {
            voffset,
            static_cast<uint32_t>(vertices.size()),
            ioffset,
            static_cast<uint32_t>(packed.size()),
            lods,
            lodCount,
            isBuiltin
        };

        ++mGeneration;
        return handle;
    }

    void MeshRegistry::upload_buffer_region(const void *data, vk::DeviceSize size, Buffer &dst,
                                            vk::DeviceSize dstOffset, const Context &context, vk::CommandBuffer cmd,
                                            std::vector<Buffer> &stagingBuffers)
    {
        auto &staging = stagingBuffers.emplace_back(buffer_allocator::alloc_staging(context, size));
        staging.Upload(data, size);

        vk::BufferCopy region(0, dstOffset, size);
        cmd.copyBuffer(staging.GetBuffer(), dst.GetBuffer(), region);
    }

    MeshHandle MeshRegistry::Upload(const Context &context,
                                    vk::CommandBuffer cmd,
                                    const mesh_geometry::MeshData &data,
                                    std::vector<Buffer> &stagingBuffer
    )
    {
        return UploadInternal(
            data.vertices,
            data.indices,
            context,
            cmd,
            stagingBuffer,
            false,
            data.lods
        );
    }
}
