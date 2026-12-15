#pragma once

#include <algorithm>
#include <array>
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

    struct ShadowQualitySettings
    {
        static constexpr std::array kDirectionalResolutions{512u, 1024u, details::kShadowMapResolution, 4096u};
        static constexpr std::array kPointResolutions{128u, 256u, details::kPointShadowResolution, 1024u};
        static constexpr float kMinDistance{1.f};
        static constexpr float kMaxDistance{500.f};

        float    distance{details::kMaxShadowDistance};
        uint32_t directionalResolution{details::kShadowMapResolution};
        uint32_t pointResolution{details::kPointShadowResolution};
        uint32_t filterRadius{1};

        bool operator==(const ShadowQualitySettings &) const = default;

        void Clamp()
        {
            distance = std::clamp(distance, kMinDistance, kMaxDistance);
            if (!std::ranges::contains(kDirectionalResolutions, directionalResolution))
                directionalResolution = details::kShadowMapResolution;
            if (!std::ranges::contains(kPointResolutions, pointResolution))
                pointResolution = details::kPointShadowResolution;
            if (filterRadius > 2)
                filterRadius = 1;
        }
    };

    inline constexpr std::array kShadowQualityPresets{
        ShadowQualitySettings{25.f, 512, 128, 0},
        ShadowQualitySettings{50.f, 1024, 256, 1},
        ShadowQualitySettings{},
        ShadowQualitySettings{150.f, 4096, 1024, 2}
    };

    struct FogSettings
    {
        bool      enabled{true};
        float     startDistance{15.f};
        float     endDistance{60.f};
        float     strength{0.55f};
        glm::vec3 color{0.20f, 0.28f, 0.36f};

        void Clamp()
        {
            startDistance = std::max(startDistance, 0.f);
            endDistance = std::max(endDistance, startDistance + 0.01f);
            strength = std::clamp(strength, 0.f, 1.f);
            color = glm::clamp(color, 0.f, 1.f);
        }
    };

    struct GraphicsSettings
    {
        glm::vec3             outlineColor{1.f, 0.f, 0.f};
        ShadowMode            shadowMode{ShadowMode::All};
        ShadowQualitySettings shadowQuality{};
        FogSettings           fog{};
        LodSettings           sceneLod{.limitError = false};
        LodSettings           simulationLod{};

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
