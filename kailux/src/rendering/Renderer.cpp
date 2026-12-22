#include "Renderer.h"

#include <stdexcept>
#include <utility>
#include <vector>

#include "Camera.h"
#include "TransferManager.h"
#include "command/OneTimeCommand.h"
#include "particles/ParticleSystem.h"
#include "profiling/Profiling.h"
#include "scene/Scene.h"
#include "texture/TextureRegistry.h"
#include "window/Window.h"

namespace kailux
{
    Renderer::Renderer() : mViewManager(mContext, mSwapchain, mFrames)
    {
    }

    void Renderer::Initialize(
        Window &window,
        EngineSpecification specification,
        const MeshRegistry &meshRegistry,
        const TextureRegistry &textureRegistry,
        const GizmoRegistry &gizmoRegistry,
        ParticleSystem &particleSystem
    )
    {
        mSpecification = specification;
        if (IsEditor())
            mSpecification.useImgui = true;

        mContext = Context::create(window);
        mSwapchain = Swapchain::create(window, mContext, ViewManager::kSceneSamples);
        if (!IsEditor())
            CheckRuntimePresentSupport();

        OneTimeCommand::create_command_pools(mContext);
        mFrameRenderer.emplace(
            mContext, mSwapchain, mFrames, mViewManager, mImGuiBackend,
            meshRegistry, textureRegistry, gizmoRegistry, particleSystem
        );
        mFrameRenderer->CreateGraphicsPasses();
    }

    void Renderer::CreateFrameResources(Window &window, const TextureRegistry &textureRegistry, ParticleSystem &particleSystem)
    {
        mFrameRenderer->CreateComputePasses();
        mViewManager.CreateViews(mSpecification);
        mFrameRenderer->CreateFrameResources();
        SeedDefaultTextures(textureRegistry);

        if (UsesImGui())
            CreateImGui(window);
        if (IsEditor())
            mViewManager.AcquireViewTextureIds();

        particleSystem = ParticleSystem::create(mContext, mSwapchain, mFrames);
        KAILUX_PROFILE_GPU_INIT(mContext);
    }

    void Renderer::Shutdown(TransferManager &transferManager)
    {
        if (!mContext.GetDevice())
            return;

        WaitIdle();
        KAILUX_PROFILE_GPU_SHUTDOWN();
        transferManager.Clear();
        mFrames = {};
        mFrameRenderer.reset();
        OneTimeCommand::destroy_command_pools();
    }

    std::span<FrameData, details::kFramesInFlight> Renderer::GetFrames()
    {
        return mFrames;
    }

    void Renderer::SetOnWarningLog(OnLog &&callback)
    {
        mOnWarningLog = std::move(callback);
    }

    void Renderer::WaitIdle() const
    {
        mContext.GetDevice().waitIdle();
    }

    void Renderer::Render(Scene &scene, const Window &window)
    {
        if (!mFrameRenderer->TryUpdateShadowMaps(scene.GetGraphicsSettings()))
            mOnWarningLog("Insufficient GPU memory for the requested shadow maps. Kept the previous resolutions.");

        auto &frame{mFrames[mCurrentFrame]};
        frame.Reset(mContext);
        if (IsEditor())
            mFrameRenderer->ReadOutputBuffers(frame);

        const auto acquired{mSwapchain.Acquire()};
        if (!acquired)
        {
            RecreateSwapchainResources(window);
            return;
        }

        if (!mViewManager.Update(mCurrentFrame))
            mOnWarningLog("Insufficient GPU memory for Simulation. Try a smaller window or lower MSAA.");

        const auto renderFinishedSemaphore{mSwapchain.GetPresentSemaphore(acquired->imageIndex)};
        mFrameRenderer->Record(scene, mCurrentFrame, acquired->imageIndex, mSpecification);

        Submit(frame, acquired->imageAvailableSemaphore, renderFinishedSemaphore);

        if (UsesImGui())
            mImGuiBackend.UpdatePlatform();

        if (!mSwapchain.Present(mContext, acquired->imageIndex, renderFinishedSemaphore))
            RecreateSwapchainResources(window);

        mViewManager.RetireViews();

        mCurrentFrame = (mCurrentFrame + 1) % details::kFramesInFlight;
    }

    void Renderer::Submit(const FrameData &frame, vk::Semaphore imageAvailableSemaphore,
                        vk::Semaphore renderFinishedSemaphore) const
    {
        KAILUX_PROFILE_CPU(CpuSection::SubmitPresent);
        vk::SemaphoreSubmitInfo waitInfo{
            imageAvailableSemaphore,
            1,
            vk::PipelineStageFlagBits2::eColorAttachmentOutput
        };

        vk::SemaphoreSubmitInfo signalInfo{
            renderFinishedSemaphore,
            1,
            vk::PipelineStageFlagBits2::eAllCommands
        };

        vk::CommandBufferSubmitInfo cmdInfo{frame.GetCommandBuffer()};

        vk::SubmitInfo2 submitInfo{
            {},
            waitInfo,
            cmdInfo,
            signalInfo
        };

        mContext.GetGraphicsQueue().submit2(submitInfo, frame.GetFenceInFlight());
    }

    void Renderer::RecreateSwapchainResources(const Window &window)
    {
        mSwapchain.Recreate(window, mContext, ViewManager::kSceneSamples);
    }

    void Renderer::CheckRuntimePresentSupport() const
    {
        constexpr vk::FormatFeatureFlags kRequired{
            vk::FormatFeatureFlagBits::eBlitSrc |
            vk::FormatFeatureFlagBits::eBlitDst |
            vk::FormatFeatureFlagBits::eSampledImageFilterLinear
        };

        const auto features{
            mContext.GetPhysicalDevice().getFormatProperties(mSwapchain.GetFormat()).optimalTilingFeatures
        };
        if ((features & kRequired) != kRequired)
            throw std::runtime_error("Runtime mode: the swapchain format does not support blitting");

        const auto capabilities{
            mContext.GetPhysicalDevice().getSurfaceCapabilitiesKHR(mContext.GetSurface())
        };
        if (!(capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferDst))
            throw std::runtime_error("Runtime mode: swapchain images cannot be used as a transfer destination");
    }

    bool Renderer::IsEditor() const
    {
        return mSpecification.renderMode == RenderMode::Editor;
    }

    bool Renderer::UsesImGui() const
    {
        return mSpecification.useImgui;
    }

    void Renderer::CreateImGui(Window &window)
    {
        mImGuiBackend = ImGuiBackend::create(window, mContext, mSwapchain, ViewManager::kSceneSamples);
    }

    void Renderer::SeedDefaultTextures(const TextureRegistry &textureRegistry)
    {
        std::vector<DescriptorSetUpdateInfo> writes;
        auto liveTextures = textureRegistry.GetLiveTexures();
        writes.reserve(liveTextures.size());

        for (const auto& live : liveTextures)
        {
            const Texture& tex = live.texture;
            writes.emplace_back(
                MainPass::kMeshTextureBindStart,
                live.slot,
                DescriptorSetImageInfo(
                    tex.GetSampler(),
                    tex.GetImageView(),
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    1
                )
            );
        }

        for (const auto& frame : mFrames)
            frame.GetMeshDescriptorSet().UpdateInfo(mContext, writes);
    }

    void Renderer::ResetTextureDescriptors(const TextureRegistry &textureRegistry, std::span<const uint32_t> textureSlots)
    {
        if (textureSlots.empty())
            return;

        const auto& fallback{
            textureRegistry.GetTexture(
                textureRegistry.GetDefaultTextureHandle(TextureType::Albedo)
                )
        };

        std::vector<DescriptorSetUpdateInfo> writes;
        writes.reserve(textureSlots.size());
        for (const auto slot : textureSlots)
        {
            writes.emplace_back(
                MainPass::kMeshTextureBindStart,
                slot,
                DescriptorSetImageInfo{
                    fallback.GetSampler(),
                    fallback.GetImageView(),
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    1
                }
            );
        }

        for (const auto& frame : mFrames)
            frame.GetMeshDescriptorSet().UpdateInfo(mContext, writes);
    }

    void Renderer::SetOnImGuiRender(OnImGuiRender &&callback)
    {
        mFrameRenderer->SetOnImGuiRender(std::move(callback));
    }

    CameraData Renderer::GetCameraData(Scene& scene) const
    {
        const auto &sceneView{mViewManager.GetSceneView(mCurrentFrame)};
        return camera::build_camera_data(scene, scene.GetSceneCamera(), sceneView.GetExtent());
    }

    void Renderer::SetSceneViewExtent(glm::ivec2 extent)
    {
        mViewManager.SetSceneViewExtent(extent);
    }

    void Renderer::SetSimulationViewExtent(glm::ivec2 extent)
    {
        mViewManager.SetSimulationViewExtent(extent);
    }

    SimulationMsaa Renderer::GetSimulationMsaa() const
    {
        return mViewManager.GetSimulationMsaa();
    }

    void Renderer::SetSimulationSamples(uint32_t samples)
    {
        mViewManager.SetSimulationSamples(samples);
    }

    void Renderer::SetSimulationViewActive(bool active)
    {
        mViewManager.SetSimulationViewActive(active);
    }

    ImTextureID Renderer::GetSceneTextureId() const
    {
        return mViewManager.GetSceneView(mCurrentFrame).GetTextureId();
    }

    glm::ivec2 Renderer::GetSceneViewExtent() const
    {
        return mViewManager.GetSceneViewExtent();
    }

    ImTextureID Renderer::GetSimulationTextureId() const
    {
        return mViewManager.GetSimulationView(mCurrentFrame).GetTextureId();
    }

    void Renderer::SetSceneViewportMousePos(uint32_t x, uint32_t y)
    {
        mFrameRenderer->SetSceneViewportMousePos(x, y);
    }

    void Renderer::SetSelectedEntity(uint32_t entity)
    {
        mFrameRenderer->SetSelectedEntity(entity);
    }

    VramStats Renderer::GetVramStats() const
    {
        return mFrameRenderer->GetVramStats();
    }

    uint32_t Renderer::GetPickedEntity() const
    {
        return mFrameRenderer->GetPickedEntity();
    }

    void Renderer::SetRenderScale(float scale)
    {
        mViewManager.SetRenderScale(scale);
    }
}
