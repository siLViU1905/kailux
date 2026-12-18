#include "ComputeCulling.h"

#include <cmath>

#include "Camera.h"
#include "FrameData.h"
#include "profiling/Profiling.h"
#include "scene/Scene.h"

namespace kailux
{
    void ComputeCulling::CreatePasses(const Context &context)
    {
        mComputeCuller = ComputeCuller::create(context, details::kFramesInFlight);
        mComputeCompactor = ComputeCompactor::create(context, details::kFramesInFlight);
    }

    const ComputeCuller &ComputeCulling::GetCuller() const
    {
        return mComputeCuller;
    }

    const ComputeCompactor &ComputeCulling::GetCompactor() const
    {
        return mComputeCompactor;
    }

    void ComputeCulling::Execute(
        const Scene &scene,
        const FrameData &frame,
        const CommandRecorder &recorder,
        entt::entity camera,
        vk::Extent2D extent,
        CullingPreset preset
    ) const
    {
        KAILUX_PROFILE_GPU(
            recorder.GetCommandBuffer(),
            preset == CullingPreset::SceneView ? GpuSection::SceneCulling : GpuSection::SimulationCulling
        );
        const auto cmd{recorder.GetCommandBuffer()};

        const auto& uploadState{frame.GetMeshUploadState()};
        const auto totalObjects{uploadState.objectCount};
        const auto commandCount{uploadState.batches.GetCommandCount()};

        prepare_commands(frame, recorder, commandCount);
        if (totalObjects == 0)
            return;

        mComputeCuller.Bind(cmd);
        frame.GetCullerDescriptorSet().Bind(mComputeCuller.GetPipeline(), cmd);

        const auto cameraData{camera::build_camera_data(scene, camera, glm::ivec2{extent.width, extent.height})};

        const auto planes{camera::get_frustum_planes(cameraData.projection, cameraData.view)};

        const float projFactor{
            0.5f * static_cast<float>(extent.height) * std::abs(cameraData.projection[1][1])
        };
        const glm::vec4 cameraPosition{glm::vec3(cameraData.positionAndExposure), projFactor};

        const auto& graphics{scene.GetGraphicsSettings()};
        const auto& lod{preset == CullingPreset::SceneView ? graphics.sceneLod : graphics.simulationLod};

        mComputeCuller.Push<compute_pass_push_constants::CullParams>(
            cmd,
            {
                planes,
                cameraPosition,
                {
                    static_cast<float>(totalObjects),
                    static_cast<float>(lod.maxLod),
                    lod.GetErrorThreshold(),
                    0.f
                }
            }
        );

        const auto groupX{(totalObjects + ComputeCuller::kWorkgroupSize - 1) / ComputeCuller::kWorkgroupSize};
        mComputeCuller.Execute(cmd, {groupX, 1, 1});

        recorder.BufferMemoryBarriers(frame.GetCullerOutputMemoryBarriers());

        CompactCommands(frame, recorder, commandCount);

        KAILUX_PROFILE_GPU_INDIRECT_DRAWS(
            cmd,
            frame.GetCullerCountBuffer().GetBuffer(),
            preset == CullingPreset::SceneView ? GpuSection::ScenePass : GpuSection::SimulationView
        );
    }

    void ComputeCulling::prepare_commands(const FrameData &frame, const CommandRecorder &recorder, uint32_t commandCount)
    {
        const auto cmd{recorder.GetCommandBuffer()};
        cmd.fillBuffer(
            frame.GetCullerCountBuffer().GetBuffer(),
            0,
            frame.GetCullerCountBuffer().GetSize(),
            0
        );

        if (commandCount > 0)
            cmd.copyBuffer(
                frame.GetCullerInputCommandsBuffer().GetBuffer(),
                frame.GetBatchCommandsBuffer().GetBuffer(),
                vk::BufferCopy{0, 0, commandCount * sizeof(vk::DrawIndexedIndirectCommand)}
            );

        recorder.BufferMemoryBarriers(frame.GetCullerFillMemoryBarriers());
    }

    void ComputeCulling::CompactCommands(const FrameData &frame, const CommandRecorder &recorder, uint32_t commandCount) const
    {
        const auto cmd{recorder.GetCommandBuffer()};
        mComputeCompactor.Bind(cmd);
        frame.GetCompactorDescriptorSet().Bind(mComputeCompactor.GetPipeline(), cmd);
        mComputeCompactor.Push<compute_pass_push_constants::CompactParams>(cmd, {commandCount});
        mComputeCompactor.Execute(
            cmd,
            {(commandCount + ComputeCompactor::kWorkgroupSize - 1) / ComputeCompactor::kWorkgroupSize, 1, 1}
        );

        recorder.BufferMemoryBarriers(frame.GetCullerBufferMemoryBarriers());
    }
}
