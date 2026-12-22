#include "FrameRenderer.h"

#include "RenderTransitions.h"
#include "ViewManager.h"
#include "components/entt/GizmoComponent.h"
#include "components/entt/WorldTransform.h"
#include "gizmo/GizmoRegistry.h"
#include "imgui_backend/ImGuiBackend.h"
#include "particles/ParticleSystem.h"
#include "profiling/Profiling.h"
#include "scene/Scene.h"
#include "texture/TextureRegistry.h"

namespace kailux
{
    FrameRenderer::FrameRenderer(
        const Context &context,
        const Swapchain &swapchain,
        std::span<FrameData, details::kFramesInFlight> frames,
        const ViewManager &viewManager,
        ImGuiBackend &imGuiBackend,
        const MeshRegistry &meshRegistry,
        const TextureRegistry &textureRegistry,
        const GizmoRegistry &gizmoRegistry,
        ParticleSystem &particleSystem
    ) : mContext(context),
        mSwapchain(swapchain),
        mFrames(frames),
        mViewManager(viewManager),
        mImGuiBackend(imGuiBackend),
        mMeshRegistry(meshRegistry),
        mTextureRegistry(textureRegistry),
        mGizmoRegistry(gizmoRegistry),
        mParticleSystem(particleSystem),
        mShadowRenderer(context, swapchain, meshRegistry, frames),
        mFrameDataUpdater(meshRegistry, textureRegistry, mShadowRenderer)
    {
    }

    void FrameRenderer::CreateGraphicsPasses()
    {
        mMainPass = MainPass::create(mContext, mSwapchain, details::kFramesInFlight);
        mSkyboxPass = SkyboxPass::create(mContext, mSwapchain, details::kFramesInFlight);
        mGizmoPass = GizmoPass::create(mContext, mSwapchain, details::kFramesInFlight);
        mOutlinePass = OutlinePass::create(mContext, mSwapchain, details::kFramesInFlight);
        mShadowRenderer.CreateShadowPass();
    }

    void FrameRenderer::CreateComputePasses()
    {
        mComputePicker = ComputePicker::create(mContext, details::kFramesInFlight);
        mComputeCulling.CreatePasses(mContext);
        mShadowRenderer.CreateShadowMaps();
    }

    void FrameRenderer::CreateFrameResources()
    {
        for (uint32_t i{}; i < details::kFramesInFlight; ++i)
            mFrames[i] = FrameData::create(
                mContext,
                mSwapchain,
                mViewManager.GetSceneView(i),
                mMainPass,
                mSkyboxPass,
                mGizmoPass,
                mComputePicker,
                mOutlinePass,
                mComputeCulling.GetCuller(),
                mComputeCulling.GetCompactor(),
                mShadowRenderer.GetShadowPass(),
                mShadowRenderer.GetDirectionalShadowMap(),
                mShadowRenderer.GetPointShadowMap(),
                mTextureRegistry
            );
    }

    bool FrameRenderer::TryUpdateShadowMaps(GraphicsSettings &graphics)
    {
        return mShadowRenderer.TryUpdateShadowMaps(graphics);
    }

    void FrameRenderer::ReadOutputBuffers(const FrameData &frame)
    {
        mFrameDataUpdater.ReadOutputBuffers(frame);
    }

    uint32_t FrameRenderer::GetPickedEntity() const
    {
        return mFrameDataUpdater.GetPickedEntity();
    }

    VramStats FrameRenderer::GetVramStats() const
    {
        const auto imageBytes{[device = mContext.GetDevice()](vk::Image image) -> uint64_t
        {
            return image ? device.getImageMemoryRequirements(image).size : 0;
        }};
        const auto targetBytes{[&](const RenderTarget &target)
        {
            uint64_t bytes{imageBytes(target.GetColorTexture().GetImage()) +
                           imageBytes(target.GetDepthTexture().GetImage())};
            if (target.IsMultisampled())
                bytes += imageBytes(target.GetPresentedTexture().GetImage());
            if (target.HasIdTexture())
            {
                bytes += imageBytes(target.GetIdTexture().GetImage());
                if (target.IsMultisampled())
                    bytes += imageBytes(target.GetResolvedIdTexture().GetImage());
            }
            return bytes;
        }};

        VramStats stats;
        stats.meshes = mMeshRegistry.GetMemoryStats();
        stats.textures = mTextureRegistry.GetMemoryStats();
        stats.gizmos = mGizmoRegistry.GetMemoryUsage();
        stats.particles = mParticleSystem.GetMemoryUsage();
        stats.directionalShadowBytes = imageBytes(mShadowRenderer.GetDirectionalShadowMap().GetImage());
        stats.pointShadowBytes = imageBytes(mShadowRenderer.GetPointShadowMap().GetImage());
        stats.environmentBytes = imageBytes(mSkyboxPass.GetTexture().GetImage()) +
                                 imageBytes(mSkyboxPass.GetIrradianceMapTexture().GetImage()) +
                                 imageBytes(mSkyboxPass.GetPrefilteredEnvTexture().GetImage()) +
                                 imageBytes(mSkyboxPass.GetBrdfLutTexture().GetImage());
        stats.swapchainAttachmentBytes = imageBytes(mSwapchain.GetColorImage()) + imageBytes(mSwapchain.GetDepthImage());

        for (uint32_t i{}; i < details::kFramesInFlight; ++i)
        {
            stats.sceneTargetBytes += targetBytes(mViewManager.GetSceneView(i));
            stats.simulationTargetBytes += targetBytes(mViewManager.GetSimulationView(i));
            const auto &frame{mFrames[i]};
            stats.cullingBytes += frame.GetBatchCommandsBuffer().GetSize() +
                                  frame.GetInstanceIdsBuffer().GetSize() +
                                  frame.GetCullerCountBuffer().GetSize();
        }
        return stats;
    }

    void FrameRenderer::SetOnImGuiRender(OnImGuiRender &&callback)
    {
        mOnImGuiRender = std::move(callback);
    }

    void FrameRenderer::SetSceneViewportMousePos(uint32_t x, uint32_t y)
    {
        mSceneViewportMousePos = {x, y};
    }

    void FrameRenderer::SetSelectedEntity(uint32_t entity)
    {
        mOutlineInfo.id = entity;
    }

    void FrameRenderer::Record(Scene &scene, uint32_t frameIndex, uint32_t imageIndex, const EngineSpecification &specification)
    {
        auto &frame{mFrames[frameIndex]};
        const auto &sceneView{mViewManager.GetSceneView(frameIndex)};
        const auto &simulationView{mViewManager.GetSimulationView(frameIndex)};
        const bool editor{specification.renderMode == RenderMode::Editor};
        const auto sceneCamera{editor ? scene.GetSceneCamera() : entt::null};
        const auto simulationCamera{mViewManager.IsSimulationViewActive() ? scene.GetPrimaryCamera() : entt::null};

        KAILUX_PROFILE_CPU(CpuSection::RenderRecord);
        if (simulationCamera != entt::null && mSimulationSamples != simulationView.GetInfo().samples)
        {
            const auto samples{simulationView.GetInfo().samples};
            mMainPass.CreateSimulationPipeline(mContext, mSwapchain, samples);
            mSkyboxPass.CreateSimulationPipeline(mContext, mSwapchain, samples);
            mParticleSystem.CreateSimulationPipeline(mContext, mSwapchain, samples);
            mSimulationSamples = samples;
        }

        CommandRecorder recorder(frame.GetCommandBuffer());
        KAILUX_PROFILE_GPU_FRAME(recorder.GetCommandBuffer(), frameIndex);

        mShadowRenderer.UpdateView(scene, details::kSceneViewCameraIndex, sceneCamera, sceneView.GetExtent());
        mShadowRenderer.UpdateView(scene, details::kSimulationViewCameraIndex, simulationCamera, simulationView.GetExtent());
        mFrameDataUpdater.Update(scene, frame, sceneView, simulationView, recorder);

        if (editor)
            mComputeCulling.Execute(scene, frame, recorder, sceneCamera, sceneView.GetVkExtent(), CullingPreset::SceneView);

        {
            KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::Particles);
            mParticleSystem.Simulate(recorder, frameIndex);
        }

        mShadowRenderer.Record(frame, recorder);

        if (editor)
        {
            RenderScenePass(frameIndex, recorder, sceneView);
            RecordEditorPasses(scene, frameIndex, recorder, sceneView, imageIndex);
        }
        else
            RecordRuntimePresent(scene, frameIndex, recorder, imageIndex, specification.useImgui);
    }

    void FrameRenderer::RecordMeshData(const FrameData &frame, const CommandRecorder &recorder, uint32_t cameraIndex, bool writeIds) const
    {
        const auto cmd = recorder.GetCommandBuffer();
        mMainPass.Bind(cmd, writeIds);
        mMeshRegistry.Bind(recorder.GetCommandBuffer());
        frame.GetMeshDescriptorSet().Bind(mMainPass.GetPipeline(), cmd);
        mMainPass.Push<uint32_t>(recorder.GetCommandBuffer(), cameraIndex);

        recorder.DrawIndexedIndirectCount(
            frame.GetIndirectBuffer(),
            frame.GetCullerCountBuffer(),
            details::kMaxMeshes
        );
    }

    void FrameRenderer::RecordSkybox(const FrameData &frame, const CommandRecorder &recorder, uint32_t cameraIndex, bool writeIds) const
    {
        const auto cmd = recorder.GetCommandBuffer();
        mSkyboxPass.Bind(cmd, writeIds);
        frame.GetSkyboxDescriptorSet().Bind(mSkyboxPass.GetPipeline(), cmd);
        mSkyboxPass.Push<uint32_t>(recorder.GetCommandBuffer(), cameraIndex);

        auto cubeView = mMeshRegistry.View(mMeshRegistry.GetBuiltins().cube);
        cmd.drawIndexed(
            cubeView.indexCount,
            1,
            cubeView.firstIndex,
            cubeView.vertexOffset,
            0
        );
    }

    void FrameRenderer::RecordGizmos(const Scene &scene, const FrameData &frame, const CommandRecorder &recorder) const
    {
        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::Gizmos);
        const auto cmd = recorder.GetCommandBuffer();
        mGizmoPass.Bind(cmd);
        mGizmoRegistry.Bind(cmd);
        frame.GetGizmoDescriptorSet().Bind(mGizmoPass.GetPipeline(), cmd);

        const auto draw{
            [&](GizmoHandle handle, const glm::vec3 &position, float scale, const glm::vec4 &color)
            {
                auto gizmoView = mGizmoRegistry.View(handle);

                const graphics_pass_push_constants::Gizmo pc{
                    glm::vec4(position, scale),
                    color,
                    0
                };

                mGizmoPass.Push(cmd, pc);

                KAILUX_PROFILE_GPU_DRAWS(GpuSection::Gizmos, 1);
                cmd.drawIndexed(
                    gizmoView.indexCount,
                    1,
                    gizmoView.firstIndex,
                    gizmoView.vertexOffset,
                    0
                );
            }
        };

        const auto& registry{scene.GetEntityRegistry()};
        const auto view{registry.view<GizmoComponent, WorldTransform>()};
        view.each([&](const auto& component, const auto& world)
        {
            draw(component.handle, world.GetPosition(), component.scale, component.color);
        });
    }

    void FrameRenderer::RecordImGuiData(Scene &scene, const FrameData &frame)
    {
        auto format = mSwapchain.GetFormat();
        auto inheritanceInfo = vk::CommandBufferInheritanceRenderingInfo(
            {},
            {},
            1,
            &format,
            vk::Format::eUndefined,
            vk::Format::eUndefined,
            vk::SampleCountFlagBits::e1
        );

        mImGuiBackend.BeginFrame();
        if (mOnImGuiRender)
            mOnImGuiRender(scene);
        mImGuiBackend.EndFrame();
        KAILUX_PROFILE_GPU_DRAWS(GpuSection::ImGui, profiling::imgui_draw_count());

        CommandRecorder recorder(frame.GetImGuiCommandBuffer(), inheritanceInfo);
        mImGuiBackend.RecordDrawData(recorder.GetCommandBuffer());
    }

    void FrameRenderer::RecordPicker(const FrameData &frame, const CommandRecorder &recorder) const
    {
        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::Picker);
        const auto cmd = recorder.GetCommandBuffer();
        mComputePicker.Bind(cmd);
        frame.GetPickerDescriptorSet().Bind(mComputePicker.GetPipeline(), cmd);
        mComputePicker.Push(cmd, mSceneViewportMousePos);
        mComputePicker.Execute(
            cmd,
            {1, 1, 1}
        );
    }

    void FrameRenderer::RecordOutline(const Scene &scene, const FrameData &frame, const CommandRecorder &recorder)
    {
        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::Outline);
        const auto cmd = recorder.GetCommandBuffer();
        mOutlinePass.Bind(cmd);
        frame.GetOutlineDescriptorSet().Bind(mOutlinePass.GetPipeline(), cmd);
        mOutlineInfo.color = {scene.GetGraphicsSettings().outlineColor, 0.f};
        mOutlinePass.Push(cmd, mOutlineInfo);
        cmd.draw(3, 1, 0, 0);
        KAILUX_PROFILE_GPU_DRAWS(GpuSection::Outline, 1);
    }

    void FrameRenderer::RenderSimulationView(const Scene &scene, uint32_t frameIndex, CommandRecorder &recorder)
    {
        const auto &frame{mFrames[frameIndex]};
        const auto primaryCamera{scene.GetPrimaryCamera()};
        if (primaryCamera == entt::null)
            return;

        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::SimulationView);

        const auto& simulationView{mViewManager.GetSimulationView(frameIndex)};

        const vk::Extent2D extent{
            static_cast<uint32_t>(simulationView.GetExtent().x),
            static_cast<uint32_t>(simulationView.GetExtent().y)
        };

        recorder.BufferMemoryBarriers(frame.GetIndirectReadToWriteBarriers());
        mComputeCulling.Execute(scene, frame, recorder, primaryCamera, extent, CullingPreset::SimulationView);

        render_transitions::for_simulation_pass(simulationView, recorder);

        const std::array attachments{
            ColorAttachmentInfo{
                simulationView.GetColorTexture().GetImageView(),
                simulationView.GetResolveView(),
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::AttachmentLoadOp::eClear,
                vk::AttachmentStoreOp::eStore,
                vk::ClearColorValue{std::array{0.f, 0.f, 0.f, 1.f}},
                simulationView.IsMultisampled()
                    ? vk::ResolveModeFlagBits::eAverage
                    : vk::ResolveModeFlagBits::eNone
            }
        };

        recorder.BeginRendering({
            attachments,
            extent,
            simulationView.GetDepthTexture().GetImageView(),
            vk::ImageLayout::eDepthAttachmentOptimal,
            vk::AttachmentLoadOp::eClear
        });

        recorder.SetViewport(extent);
        recorder.SetScissor(extent);

        const bool writeIds{simulationView.HasIdTexture()};
        RecordMeshData(frame, recorder, details::kSimulationViewCameraIndex, writeIds);
        RecordSkybox(frame, recorder, details::kSimulationViewCameraIndex, writeIds);
        mParticleSystem.Draw(
            recorder.GetCommandBuffer(),
            frameIndex,
            details::kSimulationViewCameraIndex,
            writeIds
        );
        KAILUX_PROFILE_GPU_DRAWS(GpuSection::SimulationView, 1);

        recorder.EndRendering();

        recorder.ApplyImageBarrier({
            simulationView.GetPresentedTexture().GetImage(),
            vk::ImageLayout::eColorAttachmentOptimal,
            vk::ImageLayout::eShaderReadOnlyOptimal,
            vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            vk::PipelineStageFlagBits2::eFragmentShader,
            vk::AccessFlagBits2::eColorAttachmentWrite,
            vk::AccessFlagBits2::eShaderRead
        });
    }

    void FrameRenderer::RecordEditorPasses(Scene &scene, uint32_t frameIndex, CommandRecorder &recorder, const RenderTarget &sceneView, uint32_t imageIndex)
    {
        const auto &frame{mFrames[frameIndex]};
        const auto sceneExtent{sceneView.GetVkExtent()};
        render_transitions::for_gizmo_pass(sceneView, recorder);
        const std::array gizmoAttachments{
            ColorAttachmentInfo(
                sceneView.GetColorTexture().GetImageView(),
                sceneView.GetResolveView(),
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::AttachmentLoadOp::eLoad,
                vk::AttachmentStoreOp::eStore,
                {},
                sceneView.IsMultisampled()
                    ? vk::ResolveModeFlagBits::eAverage
                    : vk::ResolveModeFlagBits::eNone
            ),
            ColorAttachmentInfo(
                sceneView.GetIdTexture().GetImageView(),
                {},
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::AttachmentLoadOp::eLoad,
                vk::AttachmentStoreOp::eStore,
                {}
            )
        };
        recorder.BeginRendering({
            gizmoAttachments,
            sceneExtent,
            sceneView.GetDepthTexture().GetImageView(),
            vk::ImageLayout::eDepthAttachmentOptimal,
            vk::AttachmentLoadOp::eLoad,
            {}
        });

        RecordGizmos(scene, frame, recorder);
        recorder.EndRendering();

        const auto swapchainImage{mSwapchain.GetImage(imageIndex)};
        render_transitions::for_outline_pass(sceneView, recorder, swapchainImage);
        const std::array outlineAttachment{
            ColorAttachmentInfo(
                sceneView.GetPresentedTexture().GetImageView(),
                {},
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::AttachmentLoadOp::eLoad,
                vk::AttachmentStoreOp::eStore,
                {}
            )
        };
        recorder.BeginRendering({
            outlineAttachment,
            sceneExtent,
            {},
            vk::ImageLayout::eUndefined,
            {}
        });

        RecordOutline(scene, frame, recorder);
        recorder.EndRendering();

        render_transitions::for_picker_and_post_process(sceneView, recorder);
        RecordPicker(frame, recorder);

        const std::array pickerMemBarrier{frame.GetPickerBufferMemoryBarrier()};
        recorder.BufferMemoryBarriers(pickerMemBarrier);
        const auto simulationExtent{mViewManager.GetSimulationView(frameIndex).GetExtent()};
        if (mViewManager.IsSimulationViewActive() && simulationExtent.x > 0 && simulationExtent.y > 0)
            RenderSimulationView(scene, frameIndex, recorder);

        RecordImGuiPass(scene, frame, recorder, imageIndex);
        render_transitions::for_present(recorder, swapchainImage);
    }

    void FrameRenderer::RecordRuntimePresent(Scene &scene, uint32_t frameIndex, CommandRecorder &recorder, uint32_t imageIndex, bool overlay)
    {
        const auto &frame{mFrames[frameIndex]};
        const auto& simulationView{mViewManager.GetSimulationView(frameIndex)};
        const bool hasView{
            scene.GetPrimaryCamera() != entt::null &&
            simulationView.GetExtent().x > 0 &&
            simulationView.GetExtent().y > 0
        };

        if (hasView)
            RenderSimulationView(scene, frameIndex, recorder);

        const auto swapchainImage{mSwapchain.GetImage(imageIndex)};
        {
            KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::Blit);
            render_transitions::for_blit(simulationView, recorder, swapchainImage, hasView);
            if (hasView)
            {
                const auto sourceExtent{simulationView.GetVkExtent()};
                const auto targetExtent{mSwapchain.GetExtent()};
                constexpr vk::ImageSubresourceLayers kColorLayer{vk::ImageAspectFlagBits::eColor, 0, 0, 1};
                const vk::ImageBlit2 region{
                    kColorLayer,
                    std::array{
                        vk::Offset3D{0, 0, 0},
                        vk::Offset3D{static_cast<int32_t>(sourceExtent.width), static_cast<int32_t>(sourceExtent.height), 1}
                    },
                    kColorLayer,
                    std::array{
                        vk::Offset3D{0, 0, 0},
                        vk::Offset3D{static_cast<int32_t>(targetExtent.width), static_cast<int32_t>(targetExtent.height), 1}
                    }
                };
                const bool sameSize{
                    sourceExtent.width == targetExtent.width &&
                    sourceExtent.height == targetExtent.height
                };
                const vk::BlitImageInfo2 blitInfo{
                    simulationView.GetPresentedTexture().GetImage(),
                    vk::ImageLayout::eTransferSrcOptimal,
                    swapchainImage,
                    vk::ImageLayout::eTransferDstOptimal,
                    1,
                    &region,
                    sameSize ? vk::Filter::eNearest : vk::Filter::eLinear
                };
                recorder.GetCommandBuffer().blitImage2(blitInfo);
            }
            else
            {
                constexpr vk::ClearColorValue kBlack{std::array{0.f, 0.f, 0.f, 1.f}};
                constexpr vk::ImageSubresourceRange kColorRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
                recorder.GetCommandBuffer().clearColorImage(
                    swapchainImage,
                    vk::ImageLayout::eTransferDstOptimal,
                    kBlack,
                    kColorRange
                );
            }

            render_transitions::after_blit(recorder, swapchainImage, overlay);
        }
        if (overlay)
        {
            RecordImGuiPass(scene, frame, recorder, imageIndex);
            render_transitions::for_present(recorder, swapchainImage);
        }
    }

    void FrameRenderer::RenderScenePass(uint32_t frameIndex, CommandRecorder &recorder, const RenderTarget &sceneView)
    {
        const auto &frame{mFrames[frameIndex]};
        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::ScenePass);
        const auto sceneExtent{sceneView.GetVkExtent()};

        render_transitions::for_main_pass(sceneView, recorder);

        constexpr vk::ClearColorValue clearColor(std::array{0u, 0u, 0u, 0u});
        constexpr vk::ClearColorValue idClear(std::array{~0u, ~0u, ~0u, ~0u});

        const std::array mainAndPickerAttachments{
            ColorAttachmentInfo(
                sceneView.GetColorTexture().GetImageView(),
                sceneView.GetResolveView(),
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::AttachmentLoadOp::eClear,
                vk::AttachmentStoreOp::eStore,
                clearColor,
                sceneView.IsMultisampled()
                    ? vk::ResolveModeFlagBits::eAverage
                    : vk::ResolveModeFlagBits::eNone
            ),
            ColorAttachmentInfo(
                sceneView.GetIdTexture().GetImageView(),
                sceneView.IsMultisampled()
                    ? sceneView.GetResolvedIdTexture().GetImageView()
                    : vk::ImageView{},
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::AttachmentLoadOp::eClear,
                sceneView.IsMultisampled()
                    ? vk::AttachmentStoreOp::eDontCare
                    : vk::AttachmentStoreOp::eStore,
                idClear,
                sceneView.IsMultisampled()
                    ? vk::ResolveModeFlagBits::eSampleZero
                    : vk::ResolveModeFlagBits::eNone
            )
        };
        recorder.BeginRendering({
            mainAndPickerAttachments,
            sceneExtent,
            sceneView.GetDepthTexture().GetImageView(),
            vk::ImageLayout::eDepthAttachmentOptimal,
            vk::AttachmentLoadOp::eClear,
            {}
        });

        recorder.SetViewport(sceneExtent);
        recorder.SetScissor(sceneExtent);

        const bool writeIds{sceneView.HasIdTexture()};
        RecordMeshData(frame, recorder, details::kSceneViewCameraIndex, writeIds);
        RecordSkybox(frame, recorder, details::kSceneViewCameraIndex, writeIds);
        mParticleSystem.Draw(
            recorder.GetCommandBuffer(),
            frameIndex,
            details::kSceneViewCameraIndex,
            writeIds
        );
        KAILUX_PROFILE_GPU_DRAWS(GpuSection::ScenePass, 1);

        recorder.EndRendering();
    }

    void FrameRenderer::RecordImGuiPass(Scene &scene, const FrameData &frame, CommandRecorder &recorder, uint32_t imageIndex)
    {
        KAILUX_PROFILE_GPU(recorder.GetCommandBuffer(), GpuSection::ImGui);
        const std::array imguiOverlay{
            ColorAttachmentInfo
            (mSwapchain.GetImageView(imageIndex),
             {},
             vk::ImageLayout::eColorAttachmentOptimal,
             vk::AttachmentLoadOp::eLoad,
             vk::AttachmentStoreOp::eStore,
             vk::ClearColorValue{std::array{0.f, 0.f, 0.f, 1.f}}
            )
        };
        recorder.BeginRendering({
            imguiOverlay,
            mSwapchain.GetExtent(),
            {},
            vk::ImageLayout::eUndefined,
            vk::AttachmentLoadOp::eClear,
            vk::RenderingFlagBits::eContentsSecondaryCommandBuffers
        });
        RecordImGuiData(scene, frame);
        recorder.GetCommandBuffer().executeCommands(frame.GetImGuiCommandBuffer());
        recorder.EndRendering();
    }
}
