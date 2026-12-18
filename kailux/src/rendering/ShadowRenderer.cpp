#include "ShadowRenderer.h"

#include <utility>

#include "Swapchain.h"
#include "components/entt/SceneSettings.h"
#include "components/gpu/SceneData.h"
#include "profiling/Profiling.h"

namespace kailux
{
    ShadowRenderer::ShadowRenderer(
        const Context &context,
        const Swapchain &swapchain,
        const MeshRegistry &meshRegistry,
        std::span<FrameData, details::kFramesInFlight> frames
    ) : mContext(context), mSwapchain(swapchain), mMeshRegistry(meshRegistry), mFrames(frames)
    {
    }

    void ShadowRenderer::CreateShadowPass()
    {
        mShadowPass = ShadowPass::create(mContext, mSwapchain, details::kFramesInFlight);
    }

    void ShadowRenderer::CreateShadowMaps()
    {
        mDirectionalShadowMap = CreateDirectionalShadowMap(details::kShadowMapResolution);
        mPointShadowMap = CreatePointShadowMap(details::kPointShadowResolution);
    }

    ShadowMap ShadowRenderer::CreateDirectionalShadowMap(uint32_t resolution) const
    {
        return ShadowMap::create(
            mContext,
            resolution,
            details::kShadowCascadeCount * details::kMaxCameraViews,
            mSwapchain.GetDepthFormat(),
            false
        );
    }

    ShadowMap ShadowRenderer::CreatePointShadowMap(uint32_t resolution) const
    {
        return ShadowMap::create(
            mContext,
            resolution,
            details::kMaxPointShadows * details::kPointShadowFaceCount * details::kMaxCameraViews,
            mSwapchain.GetDepthFormat(),
            true
        );
    }

    bool ShadowRenderer::TryUpdateShadowMaps(GraphicsSettings &graphics)
    {
        auto &quality{graphics.shadowQuality};
        quality.Clamp();
        const bool resizeDirectional{graphics.HasDirectionalShadows() &&
                                     quality.directionalResolution != mDirectionalShadowMap.GetResolution()};
        const bool resizePoint{graphics.HasPointShadows() &&
                               quality.pointResolution != mPointShadowMap.GetResolution()};
        if (!resizeDirectional && !resizePoint)
            return true;

        ShadowMap directional;
        ShadowMap point;
        try
        {
            if (resizeDirectional)
                directional = CreateDirectionalShadowMap(quality.directionalResolution);
            if (resizePoint)
                point = CreatePointShadowMap(quality.pointResolution);
        }
        catch (const vk::OutOfDeviceMemoryError &)
        {
            if (resizeDirectional)
                quality.directionalResolution = mDirectionalShadowMap.GetResolution();
            if (resizePoint)
                quality.pointResolution = mPointShadowMap.GetResolution();
            return false;
        }

        mContext.GetDevice().waitIdle();
        if (resizeDirectional)
            std::swap(mDirectionalShadowMap, directional);
        if (resizePoint)
        {
            std::swap(mPointShadowMap, point);
            mPointShadowSets = {};
        }

        for (auto &frame : mFrames)
            frame.RebindShadowMaps(mContext, mDirectionalShadowMap, mPointShadowMap);

        return true;
    }

    void ShadowRenderer::UpdateView(const Scene &scene, uint32_t viewIndex, entt::entity camera, glm::ivec2 extent)
    {
        mDirectionalShadowSets[viewIndex].Update(scene, camera, extent);
        mPointShadowSets[viewIndex].Update(scene, camera);
    }

    ShadowCuller ShadowRenderer::CreateCuller(FrameData &frame) const
    {
        return {frame, mMeshRegistry, mDirectionalShadowSets, mPointShadowSets};
    }

    void ShadowRenderer::WriteSceneData(SceneData &data) const
    {
        for (uint32_t view{}; view < details::kMaxCameraViews; ++view)
        {
            data.directionalShadows.views[view] = mDirectionalShadowSets[view].GetData();
            data.pointShadows.views[view] = mPointShadowSets[view].GetData();
        }
    }

    void ShadowRenderer::Record(const FrameData &frame, CommandRecorder &recorder)
    {
        for (uint32_t view{}; view < details::kMaxCameraViews; ++view)
            if (mDirectionalShadowSets[view].Enabled())
                RecordDirectionalShadows(frame, recorder, view);
        mDirectionalShadowMap.TransitionForSampling(recorder);

        for (uint32_t view{}; view < details::kMaxCameraViews; ++view)
            if (mPointShadowSets[view].GetActiveCount() > 0)
                RecordPointShadows(frame, recorder, view);
        mPointShadowMap.TransitionForSampling(recorder);
    }

    void ShadowRenderer::RecordDirectionalShadows(const FrameData &frame, CommandRecorder &recorder, uint32_t viewIndex)
    {
        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::DirectionalShadows);
        const auto cmd{recorder.GetCommandBuffer()};
        const auto extent{mDirectionalShadowMap.GetExtent()};

        const auto& shadowSet{mDirectionalShadowSets[viewIndex]};
        mDirectionalShadowMap.TransitionForRendering(recorder);

        const auto& drawCount{frame.GetMeshUploadState().directionalShadowDrawCounts};

        for (uint32_t cascade{}; cascade < details::kShadowCascadeCount; ++cascade)
        {
            recorder.BeginRendering({
                {},
                extent,
                mDirectionalShadowMap.GetLayerView(viewIndex * details::kShadowCascadeCount + cascade),
                vk::ImageLayout::eDepthAttachmentOptimal,
                vk::AttachmentLoadOp::eClear
            });

            recorder.SetViewport(extent);
            recorder.SetScissor(extent);

            mShadowPass.Bind(cmd);
            mMeshRegistry.Bind(cmd);
            frame.GetShadowDescriptorSet().Bind(mShadowPass.GetPipeline(), cmd);
            mShadowPass.Push(cmd, graphics_pass_push_constants::ShadowCascade{
                shadowSet.GetCascade(cascade)
            });

            const auto list{details::directional_shadow_draw_list(viewIndex, cascade)};
            KAILUX_PROFILE_GPU_DRAWS(GpuSection::DirectionalShadows, drawCount[list]);
            if (drawCount[list] > 0)
                cmd.drawIndexedIndirect(
                    frame.GetDirectionalShadowCommandsBuffer().GetBuffer(),
                    static_cast<vk::DeviceSize>(list) * details::kMaxMeshes * sizeof(vk::DrawIndexedIndirectCommand),
                    drawCount[list],
                    sizeof(vk::DrawIndexedIndirectCommand)
                );
            recorder.EndRendering();
        }
    }

    void ShadowRenderer::RecordPointShadows(const FrameData &frame, CommandRecorder &recorder, uint32_t viewIndex)
    {
        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::PointShadows);
        const auto cmd{recorder.GetCommandBuffer()};
        const auto extent{mPointShadowMap.GetExtent()};
        const auto &shadowSet{mPointShadowSets[viewIndex]};

        const auto& drawCount{frame.GetMeshUploadState().pointShadowDrawCounts};

        for (uint32_t slot{}; slot < shadowSet.GetActiveCount(); ++slot)
        {
            if (!shadowSet.NeedsRedraw(slot))
                continue;

            mPointShadowMap.TransitionForRendering(recorder);
            for (uint32_t face{}; face < details::kPointShadowFaceCount; ++face)
            {
                const uint32_t cube{viewIndex * details::kMaxPointShadows + slot};
                const uint32_t layer{cube * details::kPointShadowFaceCount + face};

                recorder.BeginRendering({
                    {},
                    extent,
                    mPointShadowMap.GetLayerView(layer),
                    vk::ImageLayout::eDepthAttachmentOptimal,
                    vk::AttachmentLoadOp::eClear
                });

                recorder.SetViewportNoFlip(extent);
                recorder.SetScissor(extent);

                mShadowPass.Bind(cmd);
                mMeshRegistry.Bind(cmd);
                frame.GetShadowDescriptorSet().Bind(mShadowPass.GetPipeline(), cmd);
                mShadowPass.Push(cmd, graphics_pass_push_constants::ShadowCascade{
                                     shadowSet.GetFace(slot, face)
                                 });

                const auto list{details::point_shadow_draw_list(viewIndex, slot, face)};
                KAILUX_PROFILE_GPU_DRAWS(GpuSection::PointShadows, drawCount[list]);
                if (drawCount[list] > 0)
                    cmd.drawIndexedIndirect(
                        frame.GetPointShadowCommandsBuffer().GetBuffer(),
                        static_cast<vk::DeviceSize>(list) * details::kMaxMeshes * sizeof(vk::DrawIndexedIndirectCommand),
                        drawCount[list],
                        sizeof(vk::DrawIndexedIndirectCommand)
                    );

                recorder.EndRendering();
            }
        }
    }

    const ShadowPass &ShadowRenderer::GetShadowPass() const
    {
        return mShadowPass;
    }

    const ShadowMap &ShadowRenderer::GetDirectionalShadowMap() const
    {
        return mDirectionalShadowMap;
    }

    const ShadowMap &ShadowRenderer::GetPointShadowMap() const
    {
        return mPointShadowMap;
    }
}
