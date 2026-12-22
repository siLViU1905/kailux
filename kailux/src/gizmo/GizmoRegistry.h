#pragma once
#include "GizmoGeometry.h"
#include "../utilities/LinearZone.h"
#include "Context.h"
#include "Core.h"
#include "buffer/Buffer.h"
#include "utilities/VramStats.h"

namespace kailux
{
    using GizmoHandle = Handle;

    class GizmoRegistry
    {
    public:
        KAILUX_DECLARE_NON_COPYABLE_MOVABLE(GizmoRegistry)

        static GizmoRegistry create(const Context &context,
                                    vk::CommandBuffer cmd,
                                    std::vector<Buffer> &stagingBuffers);

        struct BuiltinGizmos
        {
            GizmoHandle pointLight;
            GizmoHandle camera;
            GizmoHandle audioSource;
            GizmoHandle particleEmitter;
        };

        struct GizmoAlloc
        {
            vk::DeviceSize vertexOffset{};
            uint32_t vertexCount{};
            vk::DeviceSize indexOffset{};
            uint32_t indexCount{};
        };

        struct GizmoView
        {
            uint32_t firstIndex{};
            uint32_t indexCount{};
            int32_t vertexOffset{};
        };

        GizmoView View(GizmoHandle handle) const;

        void Bind(vk::CommandBuffer cmd) const;

        BuiltinGizmos GetBuiltins() const;

        MemoryUsage GetMemoryUsage() const
        {
            return {
                mBuiltinVertexZone.cursor + mBuiltinIndexZone.cursor,
                mVertexBuffer.GetSize() + mIndexBuffer.GetSize()
            };
        }

    private:
        static constexpr vk::DeviceSize kVertexAlignment  = sizeof(GizmoVertex);
        static constexpr vk::DeviceSize kBuiltinZoneSize  = (4 * 1024 * 1024 / kVertexAlignment) * kVertexAlignment;

        GizmoHandle AllocSlot();

        GizmoHandle Upload(const Context &context,
                           vk::CommandBuffer cmd,
                           const gizmo_geometry::GizmoData &data,
                           std::vector<Buffer> &stagingBuffers);

        static void upload_buffer_region(const void *data,
                                         vk::DeviceSize size,
                                         Buffer &dst,
                                         vk::DeviceSize dstOffset,
                                         const Context &context,
                                         vk::CommandBuffer cmd,
                                         std::vector<Buffer> &stagingBuffers);

        Buffer mVertexBuffer;
        Buffer mIndexBuffer;

        LinearZone mBuiltinVertexZone;
        LinearZone mBuiltinIndexZone;

        std::vector<GizmoAlloc> mAllocs;

        BuiltinGizmos mBuiltins;
    };
}
