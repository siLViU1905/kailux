#pragma once
#include <cstdint>

namespace kailux
{
    enum class RenderMode : uint8_t
    {
        Editor,
        Runtime
    };

    struct SimulationMsaa
    {
        uint32_t samples{1};
        uint32_t supported{1};
    };

    struct EngineSpecification
    {
        RenderMode renderMode{RenderMode::Editor};

        bool useImgui{};

        float physicsTickRate{60.f};

        bool enableHrtf{false};

        uint32_t simulationSamples{4};
    };
}