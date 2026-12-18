#pragma once

#include <entt/entt.hpp>

#include "passes/ComputeCompactor.h"
#include "passes/ComputeCuller.h"

namespace kailux
{
    class CommandRecorder;
    class FrameData;
    class Scene;

    class ComputeCulling
    {
    public:
        void CreatePasses(const Context &context);
        const ComputeCuller &GetCuller() const;
        const ComputeCompactor &GetCompactor() const;

        void Execute(
            const Scene &scene,
            const FrameData &frame,
            const CommandRecorder &recorder,
            entt::entity camera,
            vk::Extent2D extent,
            CullingPreset preset
        ) const;

    private:
        static void prepare_commands(const FrameData &frame, const CommandRecorder &recorder, uint32_t commandCount);
        void CompactCommands(const FrameData &frame, const CommandRecorder &recorder, uint32_t commandCount) const;

        ComputeCuller    mComputeCuller;
        ComputeCompactor mComputeCompactor;
    };
}
