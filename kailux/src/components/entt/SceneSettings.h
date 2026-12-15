#pragma once

#include <limits>
#include "Core.h"

namespace kailux
{
    struct LodSettings
    {
        static constexpr uint32_t kMaxLod{details::kMaxGeometryLods - 1};
        static constexpr float kMaxError{10.f};

        uint32_t maxLod{kMaxLod};
        bool     limitError{true};
        float    errorThreshold{1.5f};

        float GetErrorThreshold() const
        {
            return limitError ? errorThreshold : std::numeric_limits<float>::max();
        }
    };

    struct GraphicsSettings
    {
        glm::vec3   outlineColor{1.f, 0.f, 0.f};
        LodSettings sceneLod{.limitError = false};
        LodSettings simulationLod{};
    };

    struct SceneSettings
    {
        GraphicsSettings graphics{};
    };
}
