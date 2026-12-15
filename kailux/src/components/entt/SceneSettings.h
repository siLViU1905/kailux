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

    enum class ShadowMode : uint8_t
    {
        Disabled,
        DirectionalOnly,
        PointOnly,
        All
    };

    struct GraphicsSettings
    {
        glm::vec3   outlineColor{1.f, 0.f, 0.f};
        ShadowMode  shadowMode{ShadowMode::All};
        LodSettings sceneLod{.limitError = false};
        LodSettings simulationLod{};

        bool HasDirectionalShadows() const
        {
            return shadowMode == ShadowMode::DirectionalOnly || shadowMode == ShadowMode::All;
        }

        bool HasPointShadows() const
        {
            return shadowMode == ShadowMode::PointOnly || shadowMode == ShadowMode::All;
        }
    };

    struct SceneSettings
    {
        GraphicsSettings graphics{};
    };
}
