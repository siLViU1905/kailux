#pragma once

#include <cstdint>

namespace kailux
{
    struct MemoryUsage
    {
        uint64_t usedBytes{};
        uint64_t reservedBytes{};
    };

    struct MemoryPoolStats
    {
        MemoryUsage usage;
        uint64_t    freeBytes{};
        uint64_t    largestFreeBlockBytes{};

        double GetFragmentationPercent() const
        {
            if (!freeBytes)
                return 0.0;

            return 100.0 * (freeBytes - largestFreeBlockBytes) / freeBytes;
        }
    };

    struct MeshMemoryStats
    {
        MemoryUsage     builtins;
        MemoryPoolStats vertices;
        MemoryPoolStats indices;
    };

    struct VramStats
    {
        MeshMemoryStats meshes;
        MemoryPoolStats textures;
        MemoryUsage     gizmos;
        MemoryUsage     particles;
        uint64_t        sceneTargetBytes{};
        uint64_t        simulationTargetBytes{};
        uint64_t        directionalShadowBytes{};
        uint64_t        pointShadowBytes{};
        uint64_t        environmentBytes{};
        uint64_t        swapchainAttachmentBytes{};
        uint64_t        cullingBytes{};
    };
}
