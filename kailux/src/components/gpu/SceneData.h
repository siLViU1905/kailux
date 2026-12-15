#pragma once

#include "DirectionalShadowsData.h"
#include "LightsData.h"
#include "PointShadowViewsData.h"
#include "Core.h"

namespace kailux
{
    struct SceneData
    {
        LightsData lights;
        DirectionalShadowsData directionalShadows;
        PointShadowViewsData pointShadows;
        glm::vec4 fogColorAndStrength{};
        glm::vec4 fogDistances{};
    };

    KAILUX_CHECK_DATA_STRUCTURE_SIZE(SceneData)
}
